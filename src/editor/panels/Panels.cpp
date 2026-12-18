#include "editor/panels/Panels.h"

#include "core/Version.h"
#include "editor/i18n/I18n.h"
#include "editor/code_editor/CodeEditorBuffer.h"
#include "editor/theme/GodotTheme.h"
#include "platform/FileSystem.h"
#include "platform/Paths.h"
#include "resource/ResourceManager.h"
#include "scene/Node.h"
#include "scene/Scene.h"
#include "scene/SceneModule.h"

#include "imgui.h"

#include <algorithm>
#include <cstring>
#include <string>
#include <vector>

namespace ge::editor {

namespace {
using namespace ge::editor::theme;

void DrawNodeTreeRecursive(EditorContext& ctx, Node* node, bool isRoot) {
    ImGui::PushID(node);
    ImGuiTreeNodeFlags flags = ImGuiTreeNodeFlags_OpenOnArrow | ImGuiTreeNodeFlags_SpanAvailWidth |
                               ImGuiTreeNodeFlags_DefaultOpen;
    if (ctx.selectedNode == node) flags |= ImGuiTreeNodeFlags_Selected;
    if (node->ChildCount() == 0) flags |= ImGuiTreeNodeFlags_Leaf | ImGuiTreeNodeFlags_NoTreePushOnOpen;

    const bool opened = ImGui::TreeNodeEx(node->Name().c_str(), flags, "%s%s",
                                          node->IsActiveSelf() ? "" : "(inactive) ", node->Name().c_str());
    if (ImGui::IsItemClicked() && !ImGui::IsItemToggledOpen()) {
        ctx.selectedNode = node;
    }
    if (isRoot) {
        // Keep the root expanded even if the user clicks around.
    }
    if (!(flags & ImGuiTreeNodeFlags_NoTreePushOnOpen) && opened) {
        for (const auto& child : node->Children()) {
            if (child) DrawNodeTreeRecursive(ctx, child.get(), false);
        }
        ImGui::TreePop();
    }
    ImGui::PopID();
}
} // namespace

void DrawSceneTreePanel(EditorContext& ctx) {
    if (!ImGui::Begin(tr("panel.scene_tree").c_str())) {
        ImGui::End();
        return;
    }
    const bool locked = (ctx.playState != PlayState::Stopped);
    if (locked) {
        ImGui::TextDisabled("%s", tr("state.playing").c_str());
        ImGui::Separator();
        ImGui::BeginDisabled(true); // Play mode locks scene editing
    }
    if (ctx.sceneModule != nullptr) {
        Scene& scene = ctx.sceneModule->GetScene();
        if (scene.Root() != nullptr) {
            DrawNodeTreeRecursive(ctx, scene.Root(), true);
        }
    }
    if (locked) ImGui::EndDisabled();
    ImGui::End();
}

void DrawFileSystemPanel(EditorContext& ctx) {
    if (!ImGui::Begin(tr("panel.file_system").c_str())) {
        ImGui::End();
        return;
    }
    static const char* kExtensions[] = {".gelua", ".gescene", ".gebp", ".geshader", ".geprefab",
                                        ".png",   ".jpg",     ".obj",  ".ogg",      ".wav"};
    const std::string root = paths::ProjectRoot();
    std::vector<std::string> files;
    for (const auto& f : fs::ListDirectory(root, true)) {
        const std::string rel = fs::Relative(f, root);
        if (rel.rfind("build", 0) == 0 || rel.rfind(".git", 0) == 0 ||
            rel.rfind(".toolchain", 0) == 0 || rel.rfind("logs/", 0) == 0) {
            continue;
        }
        const std::string ext = fs::Extension(rel);
        for (const char* allowed : kExtensions) {
            if (ext == allowed) {
                files.push_back(rel);
                break;
            }
        }
    }
    for (const auto& rel : files) {
        const bool selected = (ctx.selectedAssetPath == rel);
        if (ImGui::Selectable(rel.c_str(), selected, ImGuiSelectableFlags_AllowDoubleClick)) {
            ctx.selectedAssetPath = rel;
            // Double click on a Lua script opens it in the built-in code editor.
            if (ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left) &&
                fs::Extension(rel) == ".gelua" && ctx.openScriptFile) {
                ctx.openScriptFile(rel);
            }
        }
    }
    if (files.empty()) ImGui::TextDisabled("(%s)", tr("panel.file_system").c_str());
    ImGui::End();
}

void DrawInspectorPanel(EditorContext& ctx) {
    if (!ImGui::Begin(tr("panel.inspector").c_str())) {
        ImGui::End();
        return;
    }
    Node* node = ctx.selectedNode;
    if (node == nullptr) {
        ImGui::TextDisabled("%s", tr("inspector.empty").c_str());
        ImGui::End();
        return;
    }
    ImGui::Text("%s: %s", tr("inspector.name").c_str(), node->Name().c_str());
    ImGui::TextDisabled("UID: %s", node->Id().ToString().c_str());
    const Vec3 p = node->Position();
    const Vec3 r = node->RotationEuler();
    const Vec3 s = node->Scale();
    ImGui::Text("%s: (%.3f, %.3f, %.3f)", tr("inspector.position").c_str(), p.x, p.y, p.z);
    ImGui::Text("%s: (%.1f, %.1f, %.1f)", tr("inspector.rotation").c_str(), r.x, r.y, r.z);
    ImGui::Text("%s: (%.3f, %.3f, %.3f)", tr("inspector.scale").c_str(), s.x, s.y, s.z);
    ImGui::Text("%s: %s", tr("inspector.active").c_str(), node->IsActiveSelf() ? "true" : "false");
    if (!node->ScriptPath().empty()) {
        ImGui::Text("Script: %s", node->ScriptPath().c_str());
    }
    ImGui::Separator();
    ImGui::Text("%s (%d)", tr("inspector.components").c_str(),
                static_cast<int>(node->Components().size()));
    for (const auto& comp : node->Components()) {
        if (comp) ImGui::BulletText("%s", comp->ClassName().c_str());
    }
    ImGui::End();
}

void DrawOutputPanel(EditorContext& ctx) {
    if (!ImGui::Begin(tr("panel.output").c_str())) {
        ImGui::End();
        return;
    }
    static char filter[128] = "";
    if (ImGui::Button(tr("output.clear").c_str())) ctx.ClearLogs();
    ImGui::SameLine();
    ImGui::SetNextItemWidth(220.0f);
    ImGui::InputTextWithHint("##filter", tr("output.filter").c_str(), filter, sizeof(filter));
    ImGui::Separator();

    std::vector<LogRecord> snapshot;
    {
        std::lock_guard<std::mutex> lock(ctx.logMutex);
        snapshot = ctx.logs;
    }
    const std::string filterStr(filter);
    ImGui::BeginChild("##output_scroll", ImVec2(0, 0), false, ImGuiWindowFlags_HorizontalScrollbar);
    for (const auto& rec : snapshot) {
        if (!filterStr.empty() && rec.raw.find(filterStr) == std::string::npos) continue;
        ImVec4 color = GodotTheme::TextColor();
        if (rec.level >= log::Level::Error) color = GodotTheme::ErrorColor();
        else if (rec.level == log::Level::Warn) color = GodotTheme::WarnColor();
        else if (rec.level == log::Level::Debug || rec.level == log::Level::Trace) {
            color = GodotTheme::TextDimColor();
        }
        ImGui::PushStyleColor(ImGuiCol_Text, color);
        ScriptErrorLocation loc;
        const bool jumpable = ctx.jumpToScriptLocation && ParseScriptErrorLocation(rec.raw, loc);
        if (jumpable) {
            const bool clicked =
                ImGui::Selectable(rec.raw.c_str(), false, ImGuiSelectableFlags_AllowDoubleClick);
            if (ImGui::IsItemHovered()) {
                ImGui::SetTooltip("%s (%s:%d)", tr("output.jump_hint").c_str(), loc.path.c_str(),
                                  loc.line);
            }
            if (clicked && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) {
                ctx.jumpToScriptLocation(loc.path, loc.line, loc.message);
            }
        } else {
            ImGui::TextUnformatted(rec.raw.c_str());
        }
        ImGui::PopStyleColor();
    }
    if (ImGui::GetScrollY() >= ImGui::GetScrollMaxY() - 20.0f) {
        ImGui::SetScrollHereY(1.0f);
    }
    ImGui::EndChild();
    ImGui::End();
}

void DrawDebuggerPanel(EditorContext& ctx) {
    if (!ImGui::Begin(tr("panel.debugger").c_str())) {
        ImGui::End();
        return;
    }
    std::vector<LogRecord> snapshot;
    {
        std::lock_guard<std::mutex> lock(ctx.logMutex);
        snapshot = ctx.logs;
    }
    int shown = 0;
    for (const auto& rec : snapshot) {
        if (rec.level < log::Level::Warn) continue;
        ImGui::PushStyleColor(ImGuiCol_Text, rec.level >= log::Level::Error
                                                 ? GodotTheme::ErrorColor()
                                                 : GodotTheme::WarnColor());
        ImGui::Text("[%s][%s][%d] %s", rec.level >= log::Level::Error ? "ERROR" : "WARN",
                    rec.module.c_str(), rec.code, rec.message.c_str());
        ImGui::PopStyleColor();
        ++shown;
    }
    if (shown == 0) ImGui::TextDisabled("No warnings or errors.");
    ImGui::End();
}

void DrawResourcePanel(EditorContext& ctx) {
    (void)ctx;
    if (!ImGui::Begin(tr("panel.resources").c_str())) {
        ImGui::End();
        return;
    }
    const ResourceManager& rm = ResourceManager::Get();
    ImGui::Text("Cached: %d  Loaded: %d", static_cast<int>(rm.CachedCount()),
                static_cast<int>(rm.LoadedCount()));
    ImGui::Text("Hits: %llu  Misses: %llu  Bytes: %llu",
                static_cast<unsigned long long>(rm.CacheHits()),
                static_cast<unsigned long long>(rm.CacheMisses()),
                static_cast<unsigned long long>(rm.TotalBytesLoaded()));
    ImGui::End();
}

void DrawSearchPanel(EditorContext& ctx) {
    (void)ctx;
    if (!ImGui::Begin(tr("panel.search").c_str())) {
        ImGui::End();
        return;
    }
    static char query[128] = "";
    ImGui::SetNextItemWidth(-1.0f);
    ImGui::InputTextWithHint("##search", tr("output.filter").c_str(), query, sizeof(query));
    ImGui::TextDisabled("%s", query);
    ImGui::End();
}

void DrawShortcutsWindow(EditorContext& ctx) {
    if (!ctx.showShortcutsWindow) return;
    ImGui::SetNextWindowSize(ImVec2(560, 520), ImGuiCond_FirstUseEver);
    if (ImGui::Begin(tr("shortcuts.title").c_str(), &ctx.showShortcutsWindow)) {
        const std::vector<std::string> conflicts = ctx.shortcuts.FindConflicts();
        if (ImGui::BeginTable("##shortcuts", 3,
                              ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY)) {
            ImGui::TableSetupColumn(tr("shortcuts.title").c_str());
            ImGui::TableSetupColumn(tr("shortcuts.context").c_str());
            ImGui::TableSetupColumn("Key");
            ImGui::TableHeadersRow();
            for (const auto& sc : ctx.shortcuts.All()) {
                ImGui::TableNextRow();
                ImGui::TableSetColumnIndex(0);
                const bool conflict =
                    std::find(conflicts.begin(), conflicts.end(), sc.def.id) != conflicts.end();
                if (conflict) ImGui::PushStyleColor(ImGuiCol_Text, GodotTheme::ErrorColor());
                ImGui::TextUnformatted(sc.def.name.c_str());
                if (conflict) {
                    ImGui::PopStyleColor();
                    ImGui::SameLine();
                    ImGui::TextColored(GodotTheme::ErrorColor(), "(%s)", tr("shortcuts.conflict").c_str());
                }
                ImGui::TableSetColumnIndex(1);
                ImGui::TextUnformatted(sc.def.panel.c_str());
                ImGui::TableSetColumnIndex(2);
                ImGui::TextUnformatted(sc.binding.ToString().c_str());
            }
            ImGui::EndTable();
        }
    }
    ImGui::End();
}

void DrawAboutWindow(EditorContext& ctx) {
    if (!ctx.showAboutWindow) return;
    ImGui::SetNextWindowSize(ImVec2(380, 150), ImGuiCond_FirstUseEver);
    if (ImGui::Begin(tr("about.title").c_str(), &ctx.showAboutWindow)) {
        ImGui::TextUnformatted(tr("about.version").c_str());
        ImGui::TextUnformatted(kEngineTagline);
    }
    ImGui::End();
}

} // namespace ge::editor
