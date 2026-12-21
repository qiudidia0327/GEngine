#include "ai/ContextBuilder.h"

#include "ai/AiSafety.h"
#include "ai/EditorFacade.h"
#include "ai/ToolRegistry.h"
#include "log/Logger.h"
#include "platform/FileSystem.h"
#include "platform/Paths.h"
#include "scripting/LuaApiRegistry.h"
#include "scene/Node.h"
#include "scene/Scene.h"

#include <sstream>
#include <vector>

namespace ge::ai {

namespace {

std::string TruncateUtf8(const std::string& s, size_t maxBytes) {
    if (s.size() <= maxBytes) return s;
    size_t cut = maxBytes;
    // Back off to a UTF-8 code point boundary.
    while (cut > 0 && (static_cast<unsigned char>(s[cut]) & 0xC0) == 0x80) --cut;
    return s.substr(0, cut) + "\n...(truncated)";
}

void AppendNodeSummary(const Node& node, int depth, size_t& remaining, std::ostringstream& os) {
    if (remaining == 0) return;
    --remaining;
    os << std::string(static_cast<size_t>(depth) * 2, ' ') << "- " << node.Name();
    if (!node.IsActiveSelf()) os << " (inactive)";
    os << " [" << node.Id().ToString() << "]";
    if (!node.Kind().empty() && node.Kind() != "Node") os << " kind=" << node.Kind();
    const Vec3 p = node.Position();
    os << " pos=(" << p.x << "," << p.y << "," << p.z << ")";
    if (!node.ScriptPath().empty()) os << " script=" << node.ScriptPath();
    if (!node.PrefabPath().empty()) os << " prefab=" << node.PrefabPath();
    if (!node.Components().empty()) {
        os << " components=[";
        bool first = true;
        for (const auto& comp : node.Components()) {
            if (!comp) continue;
            if (!first) os << ",";
            os << comp->ClassName();
            first = false;
        }
        os << "]";
    }
    os << "\n";
    if (depth >= 3) return;
    for (const auto& child : node.Children()) {
        if (remaining == 0) break;
        AppendNodeSummary(*child, depth + 1, remaining, os);
    }
}

} // namespace

std::string ContextBuilder::SystemPrompt() {
    return "You are the built-in AI assistant of GEngine, a lightweight node-based 2D game engine "
           "(Lua 5.4 scripting + visual blueprints).\n"
           "Rules:\n"
           "- Use the provided tools to inspect the project before proposing changes.\n"
           "- Write tools (script.write, scene.create_node, scene.set_property, "
           "scene.add_component, scene.delete_node, scene.remove_component) only create "
           "proposals. The user must confirm them in the editor; "
           "applied changes go through the undo stack. Deletions (scene.delete_node) are "
           "high-risk and are never auto-applied. Never claim a change is applied unless the "
           "tool result says so.\n"
           "- Use docs.lua_api.search to confirm Lua API signatures before writing scripts; keep "
           "scripts compatible with Lua 5.4 and the ge.* API.\n"
           "- Sensitive files (.git/, logs/, ai_config.local.json, *.key, *.dmp) are off limits.\n"
           "- Be concise, answer in the user's language, and put code in fenced blocks.";
}

std::vector<std::string> ContextBuilder::CollectRecentErrors(size_t maxLines) {
    std::vector<std::string> lines;
    if (maxLines == 0) return lines;
    constexpr int kMaxBytes = 200 * 512;
    std::vector<char> buffer(static_cast<size_t>(kMaxBytes) + 1, '\0');
    const size_t written = log::CopyRecentLines(buffer.data(), static_cast<size_t>(kMaxBytes), 200);
    std::string text(buffer.data(), written);
    std::istringstream is(text);
    std::string line;
    while (std::getline(is, line)) {
        if (line.empty()) continue;
        if (line.find("][E]") != std::string::npos || line.find("][W]") != std::string::npos ||
            line.find("][ERROR]") != std::string::npos ||
            line.find("][WARN]") != std::string::npos) {
            lines.push_back(line);
        }
    }
    if (lines.size() > maxLines) lines.erase(lines.begin(), lines.end() - static_cast<std::ptrdiff_t>(maxLines));
    return lines;
}

std::string ContextBuilder::SummarizeScene(const Scene& scene, size_t maxNodes) {
    std::ostringstream os;
    os << "Scene '" << scene.Name() << "' (" << scene.NodeCount() << " nodes)\n";
    size_t remaining = maxNodes;
    if (scene.Root() != nullptr) AppendNodeSummary(*scene.Root(), 0, remaining, os);
    if (remaining == 0) os << "...(more nodes omitted)\n";
    return os.str();
}

std::string ContextBuilder::BuildContext(const ContextInputs& inputs, const ContextOptions& options) {
    if (!options.sendContext) return std::string();

    std::ostringstream os;
    size_t used = 0;
    const size_t maxChars = options.maxChars > 200 ? options.maxChars : 200;

    auto appendSection = [&](const std::string& title, const std::string& body) {
        if (body.empty() || used >= maxChars) return;
        std::string section = "## " + title + "\n" + body + "\n";
        const size_t remaining = maxChars - used;
        if (section.size() > remaining) section = TruncateUtf8(section, remaining);
        os << section;
        used += section.size();
    };

    if (options.includeScene && inputs.scene != nullptr) {
        appendSection("Current Scene",
                      SummarizeScene(*inputs.scene, options.maxSceneNodes));
    }

    if (options.includeSelection && inputs.facade != nullptr) {
        std::string selection = inputs.facade->DescribeSelection();
        if (!selection.empty()) appendSection("Current Selection", selection);
    }

    if (options.includeScript) {
        std::string scriptPath = inputs.activeScriptPath;
        if (scriptPath.empty() && inputs.facade != nullptr) {
            scriptPath = inputs.facade->ActiveScriptPath();
        }
        if (!scriptPath.empty()) {
            const ResolvedToolPath resolved =
                ResolveToolPath(scriptPath, paths::ProjectRoot());
            if (resolved.ok) {
                std::string content;
                if (fs::ReadTextFile(resolved.absolutePath, content)) {
                    appendSection("Active Script (" + resolved.relativePath + ")",
                                  "```lua\n" + TruncateUtf8(content, options.maxScriptChars) + "\n```");
                }
            }
        }
    }

    if (options.includeErrors) {
        std::vector<std::string> errors = inputs.recentErrors;
        if (errors.empty()) errors = CollectRecentErrors(options.maxErrors);
        if (errors.size() > options.maxErrors) {
            errors.erase(errors.begin(),
                         errors.end() - static_cast<std::ptrdiff_t>(options.maxErrors));
        }
        if (!errors.empty()) {
            std::ostringstream body;
            for (const auto& line : errors) body << line << "\n";
            appendSection("Recent Errors / Warnings", body.str());
        }
    }

    if (options.includeLuaApi) {
        const LuaApiRegistry& registry = LuaApiRegistry::Get();
        const auto& all = registry.All();
        if (!all.empty()) {
            std::ostringstream body;
            body << "api_version " << registry.ApiVersion() << "\n";
            size_t count = 0;
            for (const auto& fn : all) {
                if (count >= options.maxLuaApis) {
                    body << "...(" << (all.size() - count) << " more; use docs.lua_api.search)\n";
                    break;
                }
                body << "- " << fn.signature;
                if (!fn.description.empty()) body << " : " << fn.description;
                if (fn.deprecated) body << " [deprecated]";
                body << "\n";
                ++count;
            }
            appendSection("Lua API", body.str());
        }
    }

    std::string context = os.str();
    if (context.size() > maxChars) context = TruncateUtf8(context, maxChars);
    return context;
}

std::string ContextBuilder::SystemMessage(const ContextInputs& inputs, const ContextOptions& options) {
    std::string message;
    if (options.includeSystemPrompt) message = SystemPrompt();
    const std::string context = BuildContext(inputs, options);
    if (!context.empty()) {
        if (!message.empty()) message += "\n\n";
        message += "# Context (clipped summary)\n" + context;
    }
    return message;
}

} // namespace ge::ai
