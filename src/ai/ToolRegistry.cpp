#include "ai/ToolRegistry.h"

#include "ai/AiDiff.h"
#include "ai/AiSafety.h"
#include "blueprint/BlueprintNodeRegistry.h"
#include "components/ComponentRegistry.h"
#include "log/Logger.h"
#include "platform/FileSystem.h"
#include "platform/Paths.h"
#include "scene/Node.h"
#include "scene/Scene.h"
#include "scene/SceneSerializer.h"
#include "scripting/LuaApiRegistry.h"

#include <algorithm>
#include <cctype>
#include <cstring>
#include <map>
#include <set>
#include <sstream>

namespace ge::ai {

namespace {

std::string ToLowerCopy(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return s;
}

bool IsAbsolutePathString(const std::string& p) {
    if (p.size() >= 2 && p[1] == ':') return true; // drive letter
    return !p.empty() && (p[0] == '/' || p[0] == '\\');
}

ToolExecutionResult Fail(ErrorCode error, const std::string& message) {
    ToolExecutionResult result;
    result.ok = false;
    result.error = error;
    result.errorMessage = message;
    result.output = {{"error", message}, {"code", ToInt(error)}};
    result.text = "Error: " + message;
    GE_WARN("ai", error, message);
    return result;
}

ToolExecutionResult Blocked(ErrorCode error, const std::string& message) {
    ToolExecutionResult result = Fail(error, message);
    result.blocked = true;
    return result;
}

ToolExecutionResult OkJson(const nlohmann::json& output, const std::string& text = "") {
    ToolExecutionResult result;
    result.ok = true;
    result.error = ErrorCode::Ok;
    result.output = output;
    result.text = text.empty() ? output.dump() : text;
    return result;
}

bool RequireObject(const nlohmann::json& args, ToolExecutionResult& outError) {
    if (args.is_object() || args.is_null()) return true;
    outError = Fail(ErrorCode::InvalidArgument, "tool arguments must be a JSON object");
    return false;
}

bool RequireString(const nlohmann::json& args, const char* key, std::string& out,
                   ToolExecutionResult& outError) {
    if (!args.contains(key) || !args[key].is_string() || args[key].get<std::string>().empty()) {
        outError = Fail(ErrorCode::InvalidArgument,
                        std::string("missing or invalid string argument '") + key + "'");
        return false;
    }
    out = args[key].get<std::string>();
    return true;
}

bool OptionalVec3(const nlohmann::json& value, Vec3& out, ToolExecutionResult& outError,
                  const char* label) {
    if (!value.is_array() || value.size() != 3 || !value[0].is_number() || !value[1].is_number() ||
        !value[2].is_number()) {
        outError = Fail(ErrorCode::InvalidArgument,
                        std::string("'") + label + "' must be an array of 3 numbers");
        return false;
    }
    out = Vec3{value[0].get<float>(), value[1].get<float>(), value[2].get<float>()};
    return true;
}

// Builds a compact scene tree summary node.
nlohmann::json TreeSummary(const Node& node, int depth, int maxDepth, int& budget) {
    nlohmann::json j = nlohmann::json::object();
    j["name"] = node.Name();
    j["uid"] = node.Id().ToString();
    j["kind"] = node.Kind();
    j["active"] = node.IsActiveSelf();
    const Vec3 p = node.Position();
    j["position"] = {p.x, p.y, p.z};
    if (!node.ScriptPath().empty()) j["script"] = node.ScriptPath();
    if (!node.PrefabPath().empty()) j["prefab"] = node.PrefabPath();
    j["components"] = nlohmann::json::array();
    for (const auto& comp : node.Components()) {
        if (comp) j["components"].push_back(comp->ClassName());
    }
    if (depth < maxDepth && budget > 0) {
        nlohmann::json children = nlohmann::json::array();
        for (const auto& child : node.Children()) {
            if (budget <= 0) break;
            --budget;
            children.push_back(TreeSummary(*child, depth + 1, maxDepth, budget));
        }
        j["children"] = std::move(children);
    }
    return j;
}

Node* ResolveNodeParam(const nlohmann::json& args, Scene& scene, std::string& outError) {
    if (args.contains("uid") && args["uid"].is_string() && !args["uid"].get<std::string>().empty()) {
        Node* node = scene.FindNodeByUid(Uid(args["uid"].get<std::string>()));
        if (node == nullptr) outError = "node uid not found: " + args["uid"].get<std::string>();
        return node;
    }
    if (args.contains("name") && args["name"].is_string() && !args["name"].get<std::string>().empty()) {
        const std::string name = args["name"].get<std::string>();
        Node* node = scene.FindNodeByPath(name);
        if (node == nullptr) node = scene.FindNodeByName(name);
        if (node == nullptr) outError = "node not found: " + name;
        return node;
    }
    if (args.contains("path") && args["path"].is_string() && !args["path"].get<std::string>().empty()) {
        const std::string path = args["path"].get<std::string>();
        Node* node = scene.FindNodeByPath(path);
        if (node == nullptr) node = scene.FindNodeByName(path);
        if (node == nullptr) outError = "node path not found: " + path;
        return node;
    }
    outError = "missing node identifier ('uid' or 'path'/'name')";
    return nullptr;
}

std::string ProduceProposalId(ToolCallContext& ctx) {
    ++ctx.proposalCounter;
    return "proposal-" + std::to_string(ctx.proposalCounter);
}

} // namespace

ResolvedToolPath ResolveToolPath(const std::string& path, const std::string& projectRoot) {
    ResolvedToolPath out;
    if (path.empty()) {
        out.error = ErrorCode::InvalidArgument;
        out.message = "empty path";
        return out;
    }
    const std::string root = fs::Normalize(fs::Absolute(projectRoot.empty() ? paths::ProjectRoot()
                                                                              : projectRoot));
    const std::string abs = fs::Normalize(fs::Absolute(
        IsAbsolutePathString(path) ? path : fs::JoinPath(root, path)));
    const std::string absLower = ToLowerCopy(abs);
    const std::string rootLower = ToLowerCopy(root);
    if (absLower != rootLower &&
        !(absLower.size() > rootLower.size() && absLower.compare(0, rootLower.size(), rootLower) == 0 &&
          absLower[rootLower.size()] == '/')) {
        out.blocked = true;
        out.error = ErrorCode::AiSensitiveBlocked;
        out.message = "path escapes the project root: " + path;
        return out;
    }
    const std::string rel = absLower == rootLower ? std::string() : abs.substr(root.size() + 1);
    if (IsSensitivePath(rel) || IsSensitivePath(path)) {
        out.blocked = true;
        out.error = ErrorCode::AiSensitiveBlocked;
        out.message = "sensitive path is blocked: " + path;
        return out;
    }
    out.ok = true;
    out.absolutePath = abs;
    out.relativePath = rel;
    return out;
}

ToolRegistry::ToolRegistry() = default;

void ToolRegistry::Register(ToolEntry entry) {
    for (auto& existing : m_entries) {
        if (existing.name == entry.name) {
            existing = std::move(entry);
            return;
        }
    }
    m_entries.push_back(std::move(entry));
}

const ToolRegistry::ToolEntry* ToolRegistry::Find(const std::string& name) const {
    for (const auto& entry : m_entries) {
        if (entry.name == name) return &entry;
    }
    return nullptr;
}

std::vector<const ToolRegistry::ToolEntry*> ToolRegistry::All() const {
    std::vector<const ToolEntry*> out;
    out.reserve(m_entries.size());
    for (const auto& entry : m_entries) out.push_back(&entry);
    return out;
}

nlohmann::json ToolRegistry::ToOpenAiTools() const {
    nlohmann::json tools = nlohmann::json::array();
    for (const auto& entry : m_entries) {
        nlohmann::json fn = nlohmann::json::object();
        fn["name"] = entry.name;
        fn["description"] = entry.description;
        fn["parameters"] = entry.inputSchema.is_object() ? entry.inputSchema
                                                          : nlohmann::json{{"type", "object"}};
        tools.push_back({{"type", "function"}, {"function", std::move(fn)}});
    }
    return tools;
}

nlohmann::json ToolRegistry::ToMcpTools() const {
    nlohmann::json tools = nlohmann::json::array();
    for (const auto& entry : m_entries) {
        tools.push_back({{"name", entry.name},
                         {"description", entry.description},
                         {"inputSchema", entry.inputSchema.is_object()
                                             ? entry.inputSchema
                                             : nlohmann::json{{"type", "object"}}},
                         {"risk", ToolRiskName(entry.risk)},
                         {"write", entry.write},
                         {"requires_confirmation", entry.requiresConfirmation}});
    }
    return tools;
}

ToolExecutionResult ToolRegistry::Call(const std::string& name, const nlohmann::json& args,
                                       ToolCallContext& ctx) const {
    const ToolEntry* entry = Find(name);
    if (entry == nullptr) return Fail(ErrorCode::AiToolFailed, "unknown tool: " + name);
    if (!entry->handler) return Fail(ErrorCode::AiToolFailed, "tool has no handler: " + name);
    const nlohmann::json safeArgs = args.is_null() ? nlohmann::json::object() : args;
    if (!safeArgs.is_object()) {
        return Fail(ErrorCode::InvalidArgument, "tool arguments must be a JSON object");
    }
    return entry->handler(safeArgs, ctx);
}

void ToolRegistry::RegisterBuiltins() {
    // ---- read: scene.get_tree ----
    Register({"scene.get_tree",
              "Get a summarized scene tree (names, uids, kinds, active flags, positions, "
              "components, children).",
              {{"type", "object"},
               {"properties",
                {{"max_depth", {{"type", "integer"}, {"description", "Maximum depth (1-8)"}}},
                 {"max_nodes", {{"type", "integer"}, {"description", "Max nodes (1-200)"}}}}}},
              AiToolRisk::ReadOnly,
              false,
              false,
              [](const nlohmann::json& args, ToolCallContext& ctx) -> ToolExecutionResult {
                  if (ctx.scene == nullptr) return Fail(ErrorCode::AiToolFailed, "no scene loaded");
                  const int maxDepth = std::clamp(args.value("max_depth", 4), 1, 8);
                  int budget = std::clamp(args.value("max_nodes", 80), 1, 200);
                  nlohmann::json tree = TreeSummary(*ctx.scene->Root(), 0, maxDepth, budget);
                  nlohmann::json out = {{"scene", ctx.scene->Name()},
                                        {"node_count", ctx.scene->NodeCount()},
                                        {"tree", std::move(tree)}};
                  return OkJson(out);
              }});

    // ---- read: scene.get_node ----
    Register({"scene.get_node",
              "Get a node's full serialized data (transform, components, script, children). "
              "Accepts uid or name/path.",
              {{"type", "object"},
               {"properties",
                {{"uid", {{"type", "string"}}}, {"path", {{"type", "string"}}}, {"name", {{"type", "string"}}}}}},
              AiToolRisk::ReadOnly,
              false,
              false,
              [](const nlohmann::json& args, ToolCallContext& ctx) -> ToolExecutionResult {
                  if (ctx.scene == nullptr) return Fail(ErrorCode::AiToolFailed, "no scene loaded");
                  std::string error;
                  Node* node = ResolveNodeParam(args, *ctx.scene, error);
                  if (node == nullptr) return Fail(ErrorCode::AiToolFailed, error);
                  nlohmann::json out = SceneSerializer::NodeToJson(*node);
                  out["uid"] = node->Id().ToString();
                  return OkJson(out);
              }});

    // ---- read: scene.get_selected ----
    Register({"scene.get_selected",
              "Get the node(s) currently selected in the scene editor.",
              {{"type", "object"}, {"properties", nlohmann::json::object()}},
              AiToolRisk::ReadOnly,
              false,
              false,
              [](const nlohmann::json&, ToolCallContext& ctx) -> ToolExecutionResult {
                  nlohmann::json out = {{"uids", nlohmann::json::array()}, {"summary", ""}};
                  if (ctx.facade != nullptr) {
                      for (const auto& uid : ctx.facade->SelectedNodeUids()) out["uids"].push_back(uid);
                      out["summary"] = ctx.facade->DescribeSelection();
                  }
                  return OkJson(out);
              }});

    // ---- read: script.read ----
    Register({"script.read",
              "Read a project text file (.gelua script, .gebp blueprint, etc.). Sensitive files "
              "are blocked.",
              {{"type", "object"},
               {"properties", {{"path", {{"type", "string"}, {"description", "Project-relative path"}}}}},
               {"required", nlohmann::json::array({"path"})}},
              AiToolRisk::ReadOnly,
              false,
              false,
              [](const nlohmann::json& args, ToolCallContext& ctx) -> ToolExecutionResult {
                  ToolExecutionResult err;
                  if (!RequireObject(args, err)) return err;
                  std::string path;
                  if (!RequireString(args, "path", path, err)) return err;
                  const ResolvedToolPath resolved = ResolveToolPath(path, ctx.projectRoot);
                  if (!resolved.ok) {
                      return resolved.blocked
                                 ? Blocked(ErrorCode::AiSensitiveBlocked, resolved.message)
                                 : Fail(resolved.error, resolved.message);
                  }
                  std::string content;
                  if (!fs::ReadTextFile(resolved.absolutePath, content)) {
                      return Fail(ErrorCode::ResourceNotFound, "file not found: " + resolved.relativePath);
                  }
                  return OkJson({{"path", resolved.relativePath}, {"content", content}});
              }});

    // ---- read: blueprint.read ----
    Register({"blueprint.read",
              "Read a blueprint (.gebp) JSON file and summarize its nodes/links.",
              {{"type", "object"},
               {"properties", {{"path", {{"type", "string"}}}}},
               {"required", nlohmann::json::array({"path"})}},
              AiToolRisk::ReadOnly,
              false,
              false,
              [](const nlohmann::json& args, ToolCallContext& ctx) -> ToolExecutionResult {
                  ToolExecutionResult err;
                  if (!RequireObject(args, err)) return err;
                  std::string path;
                  if (!RequireString(args, "path", path, err)) return err;
                  const ResolvedToolPath resolved = ResolveToolPath(path, ctx.projectRoot);
                  if (!resolved.ok) {
                      return resolved.blocked
                                 ? Blocked(ErrorCode::AiSensitiveBlocked, resolved.message)
                                 : Fail(resolved.error, resolved.message);
                  }
                  std::string content;
                  if (!fs::ReadTextFile(resolved.absolutePath, content)) {
                      return Fail(ErrorCode::ResourceNotFound, "file not found: " + resolved.relativePath);
                  }
                  nlohmann::json out = {{"path", resolved.relativePath}, {"content", content}};
                  const nlohmann::json doc = nlohmann::json::parse(content, nullptr, false);
                  if (!doc.is_discarded() && doc.is_object()) {
                      out["name"] = doc.value("name", "");
                      out["node_count"] = doc.contains("nodes") && doc["nodes"].is_array()
                                              ? doc["nodes"].size()
                                              : 0;
                      out["link_count"] = doc.contains("links") && doc["links"].is_array()
                                              ? doc["links"].size()
                                              : 0;
                  }
                  return OkJson(out);
              }});

    // ---- read: logs.recent_errors ----
    Register({"logs.recent_errors",
              "Get the most recent error/warning log lines from the engine log ring buffer.",
              {{"type", "object"},
               {"properties", {{"limit", {{"type", "integer"}, {"description", "Max lines (1-100)"}}}}}},
              AiToolRisk::ReadOnly,
              false,
              false,
              [](const nlohmann::json& args, ToolCallContext&) -> ToolExecutionResult {
                  const int limit = std::clamp(args.value("limit", 20), 1, 100);
                  constexpr int kMaxBytes = 200 * 512;
                  std::vector<char> buffer(static_cast<size_t>(kMaxBytes) + 1, '\0');
                  const size_t written =
                      log::CopyRecentLines(buffer.data(), static_cast<size_t>(kMaxBytes), 200);
                  std::string text(buffer.data(), written);
                  std::vector<std::string> lines;
                  std::istringstream is(text);
                  std::string line;
                  while (std::getline(is, line)) {
                      if (line.empty()) continue;
                      if (line.find("][E]") != std::string::npos ||
                          line.find("][W]") != std::string::npos ||
                          line.find("][ERROR]") != std::string::npos ||
                          line.find("][WARN]") != std::string::npos) {
                          lines.push_back(line);
                      }
                  }
                  if (static_cast<int>(lines.size()) > limit) {
                      lines.erase(lines.begin(), lines.end() - limit);
                  }
                  nlohmann::json out = {{"count", lines.size()}, {"lines", lines}};
                  return OkJson(out);
              }});

    // ---- read: docs.lua_api.search ----
    Register({"docs.lua_api.search",
              "Search the engine Lua API registry (name/signature/description).",
              {{"type", "object"},
               {"properties",
                {{"query", {{"type", "string"}}}, {"limit", {{"type", "integer"}}}}}},
              AiToolRisk::ReadOnly,
              false,
              false,
              [](const nlohmann::json& args, ToolCallContext&) -> ToolExecutionResult {
                  const std::string query = args.value("query", "");
                  const int limit = std::clamp(args.value("limit", 20), 1, 100);
                  const auto found = LuaApiRegistry::Get().Search(query);
                  nlohmann::json items = nlohmann::json::array();
                  int count = 0;
                  for (const LuaApiFunction* fn : found) {
                      if (fn == nullptr) continue;
                      if (count >= limit) break;
                      items.push_back({{"name", fn->name},
                                       {"signature", fn->signature},
                                       {"description", fn->description},
                                       {"category", fn->category},
                                       {"api_version", fn->apiVersion},
                                       {"deprecated", fn->deprecated}});
                      ++count;
                  }
                  return OkJson({{"api_version", LuaApiRegistry::Get().ApiVersion()},
                                 {"count", count},
                                 {"items", std::move(items)}});
              }});

    // ---- read: docs.blueprint_nodes.search ----
    Register({"docs.blueprint_nodes.search",
              "Search the blueprint node registry (type/title/description).",
              {{"type", "object"},
               {"properties", {{"query", {{"type", "string"}}}, {"limit", {{"type", "integer"}}}}}},
              AiToolRisk::ReadOnly,
              false,
              false,
              [](const nlohmann::json& args, ToolCallContext&) -> ToolExecutionResult {
                  const std::string query = ToLowerCopy(args.value("query", ""));
                  const int limit = std::clamp(args.value("limit", 30), 1, 100);
                  nlohmann::json items = nlohmann::json::array();
                  for (const auto& def : BlueprintNodeRegistry::Get().All()) {
                      if (static_cast<int>(items.size()) >= limit) break;
                      if (!query.empty()) {
                          const std::string haystack =
                              ToLowerCopy(def.type + " " + def.title + " " + def.description + " " +
                                          def.category);
                          if (haystack.find(query) == std::string::npos) continue;
                      }
                      items.push_back({{"type", def.type},
                                       {"title", def.title},
                                       {"category", def.category},
                                       {"description", def.description},
                                       {"deprecated", def.deprecated}});
                  }
                  return OkJson({{"count", items.size()}, {"items", std::move(items)}});
              }});

    // ---- read: assets.list ----
    Register({"assets.list",
              "List project asset files (relative paths). Sensitive files are excluded.",
              {{"type", "object"},
               {"properties",
                {{"dir", {{"type", "string"}, {"description", "Directory (default assets)"}}},
                 {"ext", {{"type", "string"}, {"description", "Optional extension filter, e.g. .gelua"}}}}}},
              AiToolRisk::ReadOnly,
              false,
              false,
              [](const nlohmann::json& args, ToolCallContext& ctx) -> ToolExecutionResult {
                  const std::string dir = args.value("dir", "assets");
                  const std::string ext = args.value("ext", "");
                  const ResolvedToolPath resolved = ResolveToolPath(dir, ctx.projectRoot);
                  if (!resolved.ok) {
                      return resolved.blocked
                                 ? Blocked(ErrorCode::AiSensitiveBlocked, resolved.message)
                                 : Fail(resolved.error, resolved.message);
                  }
                  if (!fs::IsDirectory(resolved.absolutePath)) {
                      return Fail(ErrorCode::ResourceNotFound, "directory not found: " + dir);
                  }
                  const std::string root = fs::Normalize(
                      fs::Absolute(ctx.projectRoot.empty() ? paths::ProjectRoot() : ctx.projectRoot));
                  const std::vector<std::string> files = fs::ListDirectory(resolved.absolutePath, true);
                  nlohmann::json items = nlohmann::json::array();
                  for (const auto& file : files) {
                      if (static_cast<int>(items.size()) >= 200) break;
                      if (!ext.empty() && fs::Extension(file) != ext) continue;
                      std::string rel = fs::Normalize(file);
                      if (rel.size() > root.size() + 1) rel = rel.substr(root.size() + 1);
                      if (IsSensitivePath(rel)) continue;
                      items.push_back(rel);
                  }
                  return OkJson({{"dir", resolved.relativePath}, {"count", items.size()}, {"files", items}});
              }});

    // ---- read: project.info ----
    Register({"project.info", "Get project/scene summary information.",
              {{"type", "object"}, {"properties", nlohmann::json::object()}}, AiToolRisk::ReadOnly,
              false, false,
              [](const nlohmann::json&, ToolCallContext& ctx) -> ToolExecutionResult {
                  nlohmann::json out = {
                      {"project_root", ctx.projectRoot.empty() ? paths::ProjectRoot() : ctx.projectRoot},
                      {"scene_name", ctx.scene != nullptr ? ctx.scene->Name() : std::string()},
                      {"node_count", ctx.scene != nullptr ? ctx.scene->NodeCount() : 0},
                      {"lua_api_version", LuaApiRegistry::Get().ApiVersion()},
                      {"lua_api_count", LuaApiRegistry::Get().All().size()},
                      {"blueprint_node_count", BlueprintNodeRegistry::Get().All().size()}};
                  return OkJson(out);
              }});

    // ---- write: script.write (returns diff proposal, never writes directly) ----
    Register({"script.write",
              "Propose writing a full .gelua script file. Returns a diff proposal that the user "
              "must confirm before it is applied via UndoStack.",
              {{"type", "object"},
               {"properties",
                {{"path", {{"type", "string"}, {"description", "Project-relative .gelua path"}}},
                 {"content", {{"type", "string"}, {"description", "Full new file content"}}}}},
               {"required", nlohmann::json::array({"path", "content"})}},
              AiToolRisk::HighRisk, // overwriting existing files is always confirmed
              true,
              true,
              [](const nlohmann::json& args, ToolCallContext& ctx) -> ToolExecutionResult {
                  ToolExecutionResult err;
                  if (!RequireObject(args, err)) return err;
                  std::string path;
                  if (!RequireString(args, "path", path, err)) return err;
                  if (!args.contains("content") || !args["content"].is_string()) {
                      return Fail(ErrorCode::InvalidArgument, "missing or invalid string argument 'content'");
                  }
                  const std::string content = args["content"].get<std::string>();
                  const ResolvedToolPath resolved = ResolveToolPath(path, ctx.projectRoot);
                  if (!resolved.ok) {
                      return resolved.blocked
                                 ? Blocked(ErrorCode::AiSensitiveBlocked, resolved.message)
                                 : Fail(resolved.error, resolved.message);
                  }
                  const std::string ext = ToLowerCopy(fs::Extension(resolved.relativePath));
                  if (ext != ".gelua" && ext != ".lua") {
                      return Fail(ErrorCode::InvalidArgument,
                                  "script.write expects a .gelua path: " + resolved.relativePath);
                  }
                  std::string oldContent;
                  const bool existed = fs::IsRegularFile(resolved.absolutePath);
                  if (existed) fs::ReadTextFile(resolved.absolutePath, oldContent);
                  if (existed && oldContent == content) {
                      return OkJson({{"path", resolved.relativePath}, {"unchanged", true}},
                                    "No changes needed.");
                  }
                  DiffStats stats;
                  const std::string diff =
                      UnifiedDiff(oldContent, content, existed ? ("a/" + resolved.relativePath) : "/dev/null",
                                  "b/" + resolved.relativePath, &stats);
                  AiProposal proposal;
                  proposal.id = ProduceProposalId(ctx);
                  proposal.tool = "script.write";
                  proposal.target = resolved.relativePath;
                  proposal.summary = (existed ? "Overwrite " : "Create ") + resolved.relativePath + " (+" +
                                     std::to_string(stats.added) + " -" + std::to_string(stats.removed) + ")";
                  proposal.diff = diff;
                  proposal.payload = {{"path", resolved.relativePath},
                                      {"content", content},
                                      {"old_content", oldContent},
                                      {"existed", existed}};
                  proposal.highRisk = existed; // overwriting an existing file is always confirmed
                  proposal.status = "pending";

                  ToolExecutionResult result;
                  result.ok = true;
                  result.error = ErrorCode::Ok;
                  result.producedProposal = true;
                  result.proposal = std::move(proposal);
                  result.output = {{"proposal_id", result.proposal.id},
                                   {"status", "pending_confirmation"},
                                   {"path", resolved.relativePath},
                                   {"added", stats.added},
                                   {"removed", stats.removed}};
                  result.text = "Proposal " + result.proposal.id + " created (" + result.proposal.summary +
                                "). Status: pending user confirmation.";
                  return result;
              }});

    // ---- write: scene.create_node (low-risk proposal) ----
    Register({"scene.create_node",
              "Propose creating a scene node (optionally with position/script). Returns a proposal; "
              "the node is created only after confirmation.",
              {{"type", "object"},
               {"properties",
                {{"name", {{"type", "string"}}},
                 {"parent_uid", {{"type", "string"}}},
                 {"parent_path", {{"type", "string"}}},
                 {"position", {{"type", "array"}, {"items", {{"type", "number"}}}}},
                 {"script_path", {{"type", "string"}}}}}},
              AiToolRisk::LowRisk,
              true,
              true,
              [](const nlohmann::json& args, ToolCallContext& ctx) -> ToolExecutionResult {
                  if (ctx.scene == nullptr) return Fail(ErrorCode::AiToolFailed, "no scene loaded");
                  ToolExecutionResult err;
                  const std::string name = args.value("name", "Node");
                  if (name.empty()) return Fail(ErrorCode::InvalidArgument, "node name must not be empty");
                  Node* parent = ctx.scene->Root();
                  if (args.contains("parent_uid") && args["parent_uid"].is_string() &&
                      !args["parent_uid"].get<std::string>().empty()) {
                      parent = ctx.scene->FindNodeByUid(Uid(args["parent_uid"].get<std::string>()));
                      if (parent == nullptr) {
                          return Fail(ErrorCode::AiToolFailed,
                                      "parent uid not found: " + args["parent_uid"].get<std::string>());
                      }
                  } else if (args.contains("parent_path") && args["parent_path"].is_string() &&
                             !args["parent_path"].get<std::string>().empty()) {
                      const std::string pp = args["parent_path"].get<std::string>();
                      parent = ctx.scene->FindNodeByPath(pp);
                      if (parent == nullptr) parent = ctx.scene->FindNodeByName(pp);
                      if (parent == nullptr) {
                          return Fail(ErrorCode::AiToolFailed, "parent path not found: " + pp);
                      }
                  }
                  nlohmann::json payload = {{"name", name}, {"parent_uid", parent->Id().ToString()}};
                  nlohmann::json preview = {{"name", name}, {"parent", parent->Name()}};
                  if (args.contains("position")) {
                      Vec3 position;
                      if (!OptionalVec3(args["position"], position, err, "position")) return err;
                      payload["position"] = {position.x, position.y, position.z};
                      preview["position"] = payload["position"];
                  }
                  if (args.contains("script_path") && args["script_path"].is_string() &&
                      !args["script_path"].get<std::string>().empty()) {
                      const std::string script = args["script_path"].get<std::string>();
                      if (IsSensitivePath(script)) {
                          return Blocked(ErrorCode::AiSensitiveBlocked, "sensitive script path is blocked");
                      }
                      payload["script_path"] = script;
                      preview["script_path"] = script;
                  }
                  AiProposal proposal;
                  proposal.id = ProduceProposalId(ctx);
                  proposal.tool = "scene.create_node";
                  proposal.target = name;
                  proposal.summary = "Create node '" + name + "' under '" + parent->Name() + "'";
                  proposal.diff = "+++ scene.create_node\n" + preview.dump(2) + "\n";
                  proposal.payload = std::move(payload);
                  proposal.highRisk = false;
                  proposal.status = "pending";

                  ToolExecutionResult result;
                  result.ok = true;
                  result.producedProposal = true;
                  result.proposal = std::move(proposal);
                  result.output = {{"proposal_id", result.proposal.id},
                                   {"status", "pending_confirmation"},
                                   {"summary", result.proposal.summary}};
                  result.text = "Proposal " + result.proposal.id + " created (" + result.proposal.summary +
                                "). Status: pending user confirmation.";
                  return result;
              }});

    // ---- write: scene.set_property (low-risk proposal) ----
    Register({"scene.set_property",
              "Propose changing a node property: name | position | rotation | scale | active | "
              "script_path. Returns a proposal; applied only after confirmation.",
              {{"type", "object"},
               {"properties",
                {{"uid", {{"type", "string"}}},
                 {"property", {{"type", "string"}}},
                 {"value", nlohmann::json::object()}}},
               {"required", nlohmann::json::array({"uid", "property", "value"})}},
              AiToolRisk::LowRisk,
              true,
              true,
              [](const nlohmann::json& args, ToolCallContext& ctx) -> ToolExecutionResult {
                  if (ctx.scene == nullptr) return Fail(ErrorCode::AiToolFailed, "no scene loaded");
                  ToolExecutionResult err;
                  std::string uidStr;
                  std::string property;
                  if (!RequireString(args, "uid", uidStr, err)) return err;
                  if (!RequireString(args, "property", property, err)) return err;
                  if (!args.contains("value")) {
                      return Fail(ErrorCode::InvalidArgument, "missing argument 'value'");
                  }
                  Node* node = ctx.scene->FindNodeByUid(Uid(uidStr));
                  if (node == nullptr) return Fail(ErrorCode::AiToolFailed, "node uid not found: " + uidStr);
                  const nlohmann::json& value = args["value"];

                  nlohmann::json oldValue;
                  if (property == "name") {
                      if (!value.is_string() || value.get<std::string>().empty()) {
                          return Fail(ErrorCode::InvalidArgument, "'name' value must be a non-empty string");
                      }
                      oldValue = node->Name();
                  } else if (property == "position" || property == "rotation" || property == "scale") {
                      Vec3 vec;
                      if (!OptionalVec3(value, vec, err, property.c_str())) return err;
                      const Transform& t = node->LocalTransform();
                      if (property == "position") oldValue = {t.position.x, t.position.y, t.position.z};
                      else if (property == "rotation") oldValue = {t.rotationEuler.x, t.rotationEuler.y,
                                                                   t.rotationEuler.z};
                      else oldValue = {t.scale.x, t.scale.y, t.scale.z};
                  } else if (property == "active") {
                      if (!value.is_boolean()) {
                          return Fail(ErrorCode::InvalidArgument, "'active' value must be a boolean");
                      }
                      oldValue = node->IsActiveSelf();
                  } else if (property == "script_path") {
                      if (!value.is_string()) {
                          return Fail(ErrorCode::InvalidArgument, "'script_path' value must be a string");
                      }
                      if (IsSensitivePath(value.get<std::string>())) {
                          return Blocked(ErrorCode::AiSensitiveBlocked, "sensitive script path is blocked");
                      }
                      oldValue = node->ScriptPath();
                  } else {
                      return Fail(ErrorCode::InvalidArgument,
                                  "unsupported property '" + property +
                                      "' (use name|position|rotation|scale|active|script_path)");
                  }

                  AiProposal proposal;
                  proposal.id = ProduceProposalId(ctx);
                  proposal.tool = "scene.set_property";
                  proposal.target = node->Id().ToString();
                  proposal.summary =
                      "Set " + node->Name() + "." + property + " to " + value.dump();
                  proposal.diff = "--- current\n+++ proposed\n- " + property + ": " + oldValue.dump() +
                                  "\n+ " + property + ": " + value.dump() + "\n";
                  proposal.payload = {{"uid", uidStr}, {"property", property}, {"value", value}};
                  proposal.highRisk = false;
                  proposal.status = "pending";

                  ToolExecutionResult result;
                  result.ok = true;
                  result.producedProposal = true;
                  result.proposal = std::move(proposal);
                  result.output = {{"proposal_id", result.proposal.id},
                                   {"status", "pending_confirmation"},
                                   {"summary", result.proposal.summary}};
                  result.text = "Proposal " + result.proposal.id + " created (" + result.proposal.summary +
                                "). Status: pending user confirmation.";
                  return result;
              }});

    // ---- write: scene.add_component (low-risk proposal) ----
    Register({"scene.add_component",
              "Propose adding a component to a node (e.g. SpriteComponent, BoxCollider2D). "
              "Returns a proposal; applied only after confirmation.",
              {{"type", "object"},
               {"properties",
                {{"uid", {{"type", "string"}}},
                 {"component", {{"type", "string"}}},
                 {"properties", {{"type", "object"}}}}},
               {"required", nlohmann::json::array({"uid", "component"})}},
              AiToolRisk::LowRisk,
              true,
              true,
              [](const nlohmann::json& args, ToolCallContext& ctx) -> ToolExecutionResult {
                  if (ctx.scene == nullptr) return Fail(ErrorCode::AiToolFailed, "no scene loaded");
                  ToolExecutionResult err;
                  std::string uidStr;
                  std::string component;
                  if (!RequireString(args, "uid", uidStr, err)) return err;
                  if (!RequireString(args, "component", component, err)) return err;
                  Node* node = ctx.scene->FindNodeByUid(Uid(uidStr));
                  if (node == nullptr) return Fail(ErrorCode::AiToolFailed, "node uid not found: " + uidStr);
                  if (!ComponentRegistry::Get().Has(component)) {
                      return Fail(ErrorCode::InvalidArgument, "unknown component type: " + component);
                  }
                  nlohmann::json props = nlohmann::json::object();
                  if (args.contains("properties")) {
                      if (!args["properties"].is_object()) {
                          return Fail(ErrorCode::InvalidArgument, "'properties' must be an object");
                      }
                      props = args["properties"];
                  }
                  AiProposal proposal;
                  proposal.id = ProduceProposalId(ctx);
                  proposal.tool = "scene.add_component";
                  proposal.target = uidStr;
                  proposal.summary = "Add " + component + " to '" + node->Name() + "'";
                  proposal.diff = "+++ scene.add_component\n" +
                                  nlohmann::json({{"node", node->Name()},
                                                  {"component", component},
                                                  {"properties", props}})
                                      .dump(2) +
                                  "\n";
                  proposal.payload = {{"uid", uidStr}, {"component", component}, {"properties", props}};
                  proposal.highRisk = false;
                  proposal.status = "pending";

                  ToolExecutionResult result;
                  result.ok = true;
                  result.producedProposal = true;
                  result.proposal = std::move(proposal);
                  result.output = {{"proposal_id", result.proposal.id},
                                   {"status", "pending_confirmation"},
                                   {"summary", result.proposal.summary}};
                  result.text = "Proposal " + result.proposal.id + " created (" + result.proposal.summary +
                                "). Status: pending user confirmation.";
                  return result;
              }});

    // ---- write: scene.delete_node (high-risk proposal: deletion is always confirmed) ----
    Register({"scene.delete_node",
              "Propose deleting a scene node (with its children). High risk: always requires "
              "explicit user confirmation. The scene root cannot be deleted.",
              {{"type", "object"},
               {"properties", {{"uid", {{"type", "string"}}}}},
               {"required", nlohmann::json::array({"uid"})}},
              AiToolRisk::HighRisk,
              true,
              true,
              [](const nlohmann::json& args, ToolCallContext& ctx) -> ToolExecutionResult {
                  if (ctx.scene == nullptr) return Fail(ErrorCode::AiToolFailed, "no scene loaded");
                  ToolExecutionResult err;
                  std::string uidStr;
                  if (!RequireString(args, "uid", uidStr, err)) return err;
                  Node* node = ctx.scene->FindNodeByUid(Uid(uidStr));
                  if (node == nullptr) return Fail(ErrorCode::AiToolFailed, "node uid not found: " + uidStr);
                  if (node == ctx.scene->Root() || node->Parent() == nullptr) {
                      return Fail(ErrorCode::InvalidArgument, "the scene root node cannot be deleted");
                  }

                  AiProposal proposal;
                  proposal.id = ProduceProposalId(ctx);
                  proposal.tool = "scene.delete_node";
                  proposal.target = uidStr;
                  const std::string parentName =
                      node->Parent() != nullptr ? node->Parent()->Name() : std::string("?");
                  proposal.summary = "Delete node '" + node->Name() + "' under '" + parentName +
                                     "' (and its children)";
                  proposal.diff = "--- scene.delete_node\n- node: " + node->Name() + " [" + uidStr +
                                  "]\n- children: " + std::to_string(node->Children().size()) + "\n";
                  proposal.payload = {{"uid", uidStr}, {"name", node->Name()}};
                  proposal.highRisk = true;
                  proposal.status = "pending";

                  ToolExecutionResult result;
                  result.ok = true;
                  result.producedProposal = true;
                  result.proposal = std::move(proposal);
                  result.output = {{"proposal_id", result.proposal.id},
                                   {"status", "pending_confirmation"},
                                   {"high_risk", true},
                                   {"summary", result.proposal.summary}};
                  result.text = "Proposal " + result.proposal.id + " created (" +
                                result.proposal.summary + "). High risk: requires user confirmation.";
                  return result;
              }});

    // ---- write: scene.remove_component (low-risk proposal) ----
    Register({"scene.remove_component",
              "Propose removing one component (by type name) from a node. Returns a proposal; "
              "applied only after confirmation.",
              {{"type", "object"},
               {"properties",
                {{"uid", {{"type", "string"}}}, {"component", {{"type", "string"}}}}},
               {"required", nlohmann::json::array({"uid", "component"})}},
              AiToolRisk::LowRisk,
              true,
              true,
              [](const nlohmann::json& args, ToolCallContext& ctx) -> ToolExecutionResult {
                  if (ctx.scene == nullptr) return Fail(ErrorCode::AiToolFailed, "no scene loaded");
                  ToolExecutionResult err;
                  std::string uidStr;
                  std::string component;
                  if (!RequireString(args, "uid", uidStr, err)) return err;
                  if (!RequireString(args, "component", component, err)) return err;
                  Node* node = ctx.scene->FindNodeByUid(Uid(uidStr));
                  if (node == nullptr) return Fail(ErrorCode::AiToolFailed, "node uid not found: " + uidStr);
                  bool hasComponent = false;
                  for (const auto& comp : node->Components()) {
                      if (comp != nullptr && comp->ClassName() == component) {
                          hasComponent = true;
                          break;
                      }
                  }
                  if (!hasComponent) {
                      return Fail(ErrorCode::InvalidArgument,
                                  "node '" + node->Name() + "' has no " + component + " component");
                  }

                  AiProposal proposal;
                  proposal.id = ProduceProposalId(ctx);
                  proposal.tool = "scene.remove_component";
                  proposal.target = uidStr;
                  proposal.summary = "Remove " + component + " from '" + node->Name() + "'";
                  proposal.diff = "--- scene.remove_component\n- node: " + node->Name() + " [" + uidStr +
                                  "]\n- component: " + component + "\n";
                  proposal.payload = {{"uid", uidStr}, {"component", component}};
                  proposal.highRisk = false;
                  proposal.status = "pending";

                  ToolExecutionResult result;
                  result.ok = true;
                  result.producedProposal = true;
                  result.proposal = std::move(proposal);
                  result.output = {{"proposal_id", result.proposal.id},
                                   {"status", "pending_confirmation"},
                                   {"summary", result.proposal.summary}};
                  result.text = "Proposal " + result.proposal.id + " created (" +
                                result.proposal.summary + "). Status: pending user confirmation.";
                  return result;
              }});

    // ---- execute: editor.play / editor.stop ----
    auto registerEditorAction = [this](const std::string& name, const std::string& description,
                                       const std::string& action) {
        Register({name, description, {{"type", "object"}, {"properties", nlohmann::json::object()}},
                  AiToolRisk::LowRisk, true, true,
                  [action](const nlohmann::json&, ToolCallContext& ctx) -> ToolExecutionResult {
                      if (ctx.facade == nullptr) {
                          return Fail(ErrorCode::AiToolFailed, "editor facade is not available");
                      }
                      std::string message;
                      if (!ctx.facade->ExecuteEditorAction(action, &message)) {
                          return Fail(ErrorCode::AiToolFailed, "editor action failed: " + message);
                      }
                      return OkJson({{"action", action}, {"message", message}});
                  }});
    };
    registerEditorAction("editor.play", "Start Play mode (runs the scene).", "play");
    registerEditorAction("editor.stop", "Stop Play mode and reset the scene.", "stop");

    // ---- execute: tests.run_headless ----
    Register({"tests.run_headless",
              "Run the project's headless test suite through the isolated runner (blocking).",
              {{"type", "object"}, {"properties", nlohmann::json::object()}},
              AiToolRisk::LowRisk, true, true,
              [](const nlohmann::json&, ToolCallContext& ctx) -> ToolExecutionResult {
                  if (ctx.facade == nullptr) {
                      return Fail(ErrorCode::AiToolFailed, "editor facade is not available");
                  }
                  std::string output;
                  if (!ctx.facade->RunHeadlessTests(&output)) {
                      return Fail(ErrorCode::AiToolFailed, "headless tests failed: " + output);
                  }
                  return OkJson({{"output", output}});
              }});
}

} // namespace ge::ai
