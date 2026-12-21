#define IMGUI_DEFINE_MATH_OPERATORS
#include "editor/tilemap_editor/TileMapEditor.h"

#include "editor/i18n/I18n.h"
#include "editor/panels/ComponentInspectorRegistry.h"
#include "editor/shell/EditorShell.h"
#include "editor/ui/Widgets.h"

#include "components/TileMapComponent.h"
#include "platform/FileSystem.h"
#include "platform/Paths.h"
#include "resource/ResourceHandle.h"
#include "resource/ResourceManager.h"
#include "resource/Resource.h"
#include "scene/Node.h"
#include "scene/Scene.h"
#include "scene/SceneModule.h"

#include "imgui.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstdio>
#include <string>
#include <vector>

namespace ge::editor {

namespace {

// tr() with a built-in fallback so the workspace is readable before the i18n fragment is merged.
const std::string& T(const char* key, const char* zh, const char* en) {
    auto& i18n = I18n::Get();
    if (i18n.HasKey(key)) return tr(key);
    static thread_local std::string fallback;
    fallback = (i18n.Language().rfind("en", 0) == 0) ? en : zh;
    return fallback;
}

ImU32 GidColor(int gid, int alpha = 255) {
    const float hue = std::fmod(static_cast<float>(gid) * 0.137f, 1.0f);
    float r = 0, g = 0, b = 0;
    ImGui::ColorConvertHSVtoRGB(hue, 0.45f, 0.85f, r, g, b);
    return IM_COL32(static_cast<int>(r * 255), static_cast<int>(g * 255),
                    static_cast<int>(b * 255), alpha);
}

bool IsMapFile(const std::string& path) {
    const std::string ext = fs::Extension(path);
    return ext == ".getilemap" || ext == ".tmx" || ext == ".tmj" || ext == ".json";
}

} // namespace

TileMapEditor::TileMapEditor() = default;

// ---------------------------------------------------------------------------
// Registration (called from EditorModules.cpp)
// ---------------------------------------------------------------------------
void RegisterTileMapWorkspace(EditorShell& shell) {
    static TileMapEditor s_editor;
    EditorContext& ctx = shell.Context();

    ctx.workspaceContent[(int)Workspace::TileMap] = [&s_editor](EditorContext& c) {
        s_editor.Draw(c);
    };

    shell.AddSaveHandler([&s_editor](EditorContext& c, bool saveAs) -> bool {
        if (c.workspace != Workspace::TileMap) return false;
        return s_editor.Save(saveAs);
    });

    RegisterComponentInspector("TileMapComponent",
        [&s_editor](EditorContext& c, Node* node, Component& component) -> bool {
            return s_editor.DrawInspector(c, node, component);
        });

    // Workspace-scoped undo/redo: when the TileMap workspace is active, route Ctrl+Z/Ctrl+Y to
    // the editor's own snapshot stack; otherwise preserve the previous handler (script editor).
    std::function<bool(bool)> previousUndo = ctx.undoHandler;
    ctx.undoHandler = [&s_editor, &ctx, previousUndo](bool redo) -> bool {
        if (ctx.workspace == Workspace::TileMap) return s_editor.UndoRedo(redo);
        if (previousUndo) return previousUndo(redo);
        return false;
    };
}

// ---------------------------------------------------------------------------
// Startup / file lists / demo
// ---------------------------------------------------------------------------
void TileMapEditor::EnsureStartup(EditorContext& ctx) {
    if (m_envChecked) return;
    m_envChecked = true;
    RefreshFileLists();

    const char* envPath = std::getenv("GE_EDITOR_OPEN_TILEMAP");
    if (envPath != nullptr && envPath[0] != '\0' && fs::IsRegularFile(envPath)) {
        OpenPath(envPath);
        return;
    }
    EnsureDemoMap();
    RefreshFileLists(); // demo map may have just been created on first launch
}

void TileMapEditor::RefreshFileLists() {
    const std::string mapsDir = fs::JoinPath(paths::ProjectRoot(), "assets/maps");
    m_mapFiles.clear();
    if (fs::IsDirectory(mapsDir)) {
        for (const std::string& p : fs::ListDirectory(mapsDir, false)) {
            if (IsMapFile(p)) m_mapFiles.push_back(p);
        }
        std::sort(m_mapFiles.begin(), m_mapFiles.end());
    }
    const std::string texDir = fs::JoinPath(paths::ProjectRoot(), "assets/textures");
    m_textureFiles.clear();
    if (fs::IsDirectory(texDir)) {
        for (const std::string& p : fs::ListDirectory(texDir, false, ".png")) {
            m_textureFiles.push_back(p);
        }
        std::sort(m_textureFiles.begin(), m_textureFiles.end());
    }
}

void TileMapEditor::EnsureDemoMap() {
    if (m_demoEnsured) return;
    m_demoEnsured = true;
    const std::string mapsDir = fs::JoinPath(paths::ProjectRoot(), "assets/maps");
    const std::string demoPath = fs::JoinPath(mapsDir, "demo.getilemap");
    if (!fs::IsRegularFile(demoPath)) {
        TileMapData d;
        d.width = 16;
        d.height = 12;
        d.tileWidth = 16;
        d.tileHeight = 16;
        TileSetDef ts;
        ts.name = "demo";
        ts.image = "assets/textures/tileset_demo.png";
        ts.tileWidth = 16;
        ts.tileHeight = 16;
        ts.columns = 4;
        ts.rows = 4;
        ts.firstGid = 1;
        ts.solidGids = {1, 2, 3, 4, 5, 6, 7, 8};
        d.tilesets.push_back(std::move(ts));
        const int ground = d.AddLayer("Ground");
        const int decor = d.AddLayer("Decor");
        for (int r = 9; r < 12; ++r) {
            for (int c = 0; c < 16; ++c) {
                d.SetTile(ground, c, r, 1 + ((c + r) % 4));
            }
        }
        for (int c = 2; c <= 6; ++c) d.SetTile(ground, c, 6, 3);
        for (int c = 9; c <= 13; ++c) d.SetTile(ground, c, 5, 4);
        const int decorCells[][2] = {{1, 8}, {4, 8}, {7, 7}, {11, 4}, {14, 8}, {3, 5}, {12, 7}};
        for (const auto& cell : decorCells) {
            d.SetTile(decor, cell[0], cell[1], 9 + (cell[0] % 8));
        }
        std::string error;
        if (!d.SaveToFile(demoPath, &error)) {
            SetStatus(T("tmap.demo_create_failed", "演示地图创建失败", "Failed to create demo map") +
                      ": " + error);
        }
    }
    OpenPath(demoPath);
}

void TileMapEditor::NewMap() {
    m_map = TileMapData();
    m_map.width = 16;
    m_map.height = 12;
    m_map.tileWidth = 16;
    m_map.tileHeight = 16;
    TileSetDef ts;
    ts.name = "tileset";
    ts.tileWidth = 16;
    ts.tileHeight = 16;
    ts.columns = 4;
    ts.rows = 4;
    ts.firstGid = 1;
    m_map.tilesets.push_back(std::move(ts));
    m_map.AddLayer("Layer 1");
    m_filePath.clear();
    m_saveAsPath = fs::JoinPath(paths::ProjectRoot(), "assets/maps/untitled.getilemap");
    m_dirty = false;
    m_loaded = true;
    m_undoStack.clear();
    m_redoStack.clear();
    m_currentLayer = 0;
    m_currentGid = 1;
    SyncTilesetBuffers();
    SetStatus(T("tmap.status_new", "已新建空白地图", "New blank map"));
}

void TileMapEditor::OpenPath(const std::string& path) {
    TileMapData loaded;
    std::string error;
    if (!loaded.LoadFromFile(path, &error)) {
        SetStatus(T("tmap.invalid_map", "无法打开地图", "Cannot open map") + ": " + error);
        return;
    }
    m_map = std::move(loaded);
    m_filePath = path;
    m_saveAsPath = path;
    m_dirty = false;
    m_loaded = true;
    m_undoStack.clear();
    m_redoStack.clear();
    m_currentLayer = m_map.LayerCount() > 0 ? 0 : -1;
    m_currentGid = m_map.tilesets.empty() ? 1 : m_map.tilesets[0].firstGid;
    m_selectedTileset = 0;
    SyncTilesetBuffers();
    SetStatus(T("tmap.status_opened", "已打开", "Opened") + ": " + fs::FileName(path));
}

bool TileMapEditor::Save(bool saveAs) {
    std::string path = m_filePath;
    if (saveAs || path.empty()) {
        path = m_saveAsPath;
        if (path.empty()) {
            path = fs::JoinPath(paths::ProjectRoot(), "assets/maps/untitled.getilemap");
        }
    }
    if (path.empty()) return false;
    std::string error;
    if (!m_map.SaveToFile(path, &error)) {
        SetStatus(T("tmap.status_save_failed", "保存失败", "Save failed") + ": " + error);
        return false;
    }
    m_filePath = path;
    m_saveAsPath = path;
    m_dirty = false;
    RefreshFileLists();
    SetStatus(T("tmap.status_saved", "已保存", "Saved") + ": " + fs::FileName(path));
    return true;
}

// ---------------------------------------------------------------------------
// Undo / redo
// ---------------------------------------------------------------------------
void TileMapEditor::PushUndo() {
    m_undoStack.push_back(m_map.ToJson().dump());
    if (m_undoStack.size() > 100) m_undoStack.erase(m_undoStack.begin());
    m_redoStack.clear();
    m_dirty = true;
}

void TileMapEditor::RestoreSnapshot(const std::string& jsonText) {
    nlohmann::json doc = nlohmann::json::parse(jsonText, nullptr, false);
    if (doc.is_discarded()) return;
    TileMapData restored;
    if (restored.FromJson(doc)) {
        m_map = std::move(restored);
        m_dirty = true;
        if (m_currentLayer >= m_map.LayerCount()) m_currentLayer = m_map.LayerCount() - 1;
        SyncTilesetBuffers();
    }
}

bool TileMapEditor::UndoRedo(bool redo) {
    if (redo) {
        if (m_redoStack.empty()) return false;
        m_undoStack.push_back(m_map.ToJson().dump());
        RestoreSnapshot(m_redoStack.back());
        m_redoStack.pop_back();
    } else {
        if (m_undoStack.empty()) return false;
        m_redoStack.push_back(m_map.ToJson().dump());
        RestoreSnapshot(m_undoStack.back());
        m_undoStack.pop_back();
    }
    return true;
}

// ---------------------------------------------------------------------------
// Main draw
// ---------------------------------------------------------------------------
void TileMapEditor::Draw(EditorContext& ctx) {
    EnsureStartup(ctx);

    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(6.0f, 6.0f));
    ImGui::BeginChild("##tmap_root", ImVec2(0, 0), false, ImGuiWindowFlags_NoScrollbar);

    DrawToolbar(ctx);

    const float availW = ImGui::GetContentRegionAvail().x;
    const float gap = ImGui::GetStyle().ItemSpacing.x;
    const float leftW = 252.0f;
    const float rightW = 302.0f;
    const float centerW = std::max(320.0f, availW - leftW - rightW - gap * 2.0f);

    ImGui::BeginChild("##tmap_left", ImVec2(leftW, 0), true);
    DrawBrowserPanel(ctx);
    ImGui::EndChild();

    ImGui::SameLine();
    ImGui::BeginChild("##tmap_canvas", ImVec2(centerW, 0), true, ImGuiWindowFlags_NoScrollbar);
    DrawCanvas(ctx);
    ImGui::EndChild();

    ImGui::SameLine();
    ImGui::BeginChild("##tmap_right", ImVec2(rightW, 0), true);
    DrawTilesetPanel(ctx);
    ImGui::Separator();
    DrawLayerPanel(ctx);
    ImGui::EndChild();

    ImGui::EndChild();
    ImGui::PopStyleVar();
}

void TileMapEditor::DrawToolbar(EditorContext& ctx) {
    (void)ctx;
    if (ui::IconTextButton("tmap_new", ui::Icon::File, T("tmap.new", "新建", "New").c_str(),
                           ImVec2(0, 0), false, false)) {
        NewMap();
    }
    ImGui::SameLine();
    if (ui::IconTextButton("tmap_save", ui::Icon::Save, T("tmap.save", "保存", "Save").c_str(),
                           ImVec2(0, 0), false, false)) {
        Save(false);
    }
    ImGui::SameLine();
    if (ui::IconTextButton("tmap_saveas", ui::Icon::Save, T("tmap.save_as", "另存", "Save As").c_str(),
                           ImVec2(0, 0), false, false)) {
        Save(true);
    }
    ImGui::SameLine();
    if (ui::IconTextButton("tmap_undo", ui::Icon::Back, T("tmap.undo", "撤销", "Undo").c_str(),
                           ImVec2(0, 0), false, false, false, "Ctrl+Z")) {
        UndoRedo(false);
    }
    ImGui::SameLine();
    if (ui::IconTextButton("tmap_redo", ui::Icon::Forward, T("tmap.redo", "重做", "Redo").c_str(),
                           ImVec2(0, 0), false, false, false, "Ctrl+Y")) {
        UndoRedo(true);
    }
    ImGui::SameLine();
    if (ui::IconTextButton("tmap_apply", ui::Icon::Check,
                           T("tmap.apply_scene", "应用到场景", "Apply to Scene").c_str(),
                           ImVec2(0, 0), false, true)) {
        ApplyToScene(ctx);
    }

    ImGui::Separator();

    struct ToolDef { const char* id; ui::Icon icon; const char* key; const char* zh; const char* en; };
    const ToolDef tools[] = {
        {"brush", ui::Icon::Cursor, "tmap.tool_brush", "笔刷", "Brush"},
        {"eraser", ui::Icon::Close, "tmap.tool_eraser", "橡皮", "Eraser"},
        {"fill", ui::Icon::Sparkle, "tmap.tool_fill", "填充", "Fill"},
        {"rect", ui::Icon::Cube, "tmap.tool_rect", "矩形", "Rect"},
        {"pick", ui::Icon::Search, "tmap.tool_pick", "吸管", "Pick"},
    };
    for (int i = 0; i < 5; ++i) {
        if (i > 0) ImGui::SameLine();
        if (ui::IconTextButton(tools[i].id, tools[i].icon,
                               T(tools[i].key, tools[i].zh, tools[i].en).c_str(),
                               ImVec2(0, 0), m_tool == i)) {
            m_tool = i;
        }
    }
    ImGui::SameLine();
    if (ui::IconTextButton("tmap_grid", ui::Icon::Settings, T("tmap.grid", "网格", "Grid").c_str(),
                           ImVec2(0, 0), m_showGrid)) {
        m_showGrid = !m_showGrid;
    }
    ImGui::SameLine();
    if (ui::IconTextButton("tmap_collision", ui::Icon::Cube,
                           T("tmap.collision_mode", "碰撞模式", "Collision").c_str(),
                           ImVec2(0, 0), m_collisionMode, false, m_collisionMode)) {
        m_collisionMode = !m_collisionMode;
    }
    ImGui::SameLine();
    if (ui::IconTextButton("tmap_zoom_out", ui::Icon::Back, "-", ImVec2(0, 0))) {
        m_zoom = std::max(0.5f, m_zoom * 0.9f);
    }
    ImGui::SameLine();
    if (ui::IconTextButton("tmap_zoom_in", ui::Icon::Forward, "+", ImVec2(0, 0))) {
        m_zoom = std::min(8.0f, m_zoom * 1.1f);
    }

    ImGui::SameLine();
    ImGui::Text("%d%%", static_cast<int>(m_zoom * 100.0f));

    // Current layer combo.
    if (m_map.LayerCount() > 0) {
        ImGui::SameLine();
        ImGui::SetNextItemWidth(150.0f);
        std::string preview = m_currentLayer >= 0 && m_currentLayer < m_map.LayerCount()
                                  ? m_map.layers[m_currentLayer].name
                                  : T("tmap.no_layer", "无图层", "No layer");
        if (ImGui::BeginCombo("##tmap_layer_combo", preview.c_str())) {
            for (int i = 0; i < m_map.LayerCount(); ++i) {
                const bool selected = (m_currentLayer == i);
                if (ImGui::Selectable(m_map.layers[i].name.c_str(), selected)) m_currentLayer = i;
                if (selected) ImGui::SetItemDefaultFocus();
            }
            ImGui::EndCombo();
        }
    }
    ImGui::Separator();
}

// ---------------------------------------------------------------------------
// Left browser panel
// ---------------------------------------------------------------------------
void TileMapEditor::DrawBrowserPanel(EditorContext& ctx) {
    (void)ctx;
    ImGui::TextColored(ImVec4(0.45f, 0.75f, 1.0f, 1.0f), "%s",
                       T("tmap.browser", "地图工程", "Map Projects").c_str());
    if (ui::IconTextButton("tmap_refresh", ui::Icon::Refresh, T("tmap.refresh", "刷新", "Refresh").c_str(),
                           ImVec2(0, 0))) {
        RefreshFileLists();
    }

    ImGui::SetNextItemWidth(-1.0f);
    ImGui::InputText("##tmap_open_path", m_openPathBuf, sizeof(m_openPathBuf));
    if (ImGui::Button(T("tmap.open", "打开", "Open").c_str(), ImVec2(-1.0f, 0.0f))) {
        if (m_openPathBuf[0] != '\0') {
            std::string p = m_openPathBuf;
            if (!fs::IsRegularFile(p)) p = fs::JoinPath(paths::ProjectRoot(), p);
            OpenPath(p);
        }
    }

    ImGui::TextUnformatted(T("tmap.maps_dir", "assets/maps 下的地图：", "Maps in assets/maps:").c_str());
    ImGui::BeginChild("##tmap_file_list", ImVec2(0, 150.0f), true);
    if (m_mapFiles.empty()) {
        ImGui::TextDisabled("%s", T("tmap.no_maps", "（暂无 .getilemap/.tmx/.tmj 文件）",
                                   "(no .getilemap/.tmx/.tmj files)").c_str());
    }
    for (const std::string& file : m_mapFiles) {
        const std::string name = fs::FileName(file);
        const bool selected = (file == m_filePath);
        if (ImGui::Selectable(name.c_str(), selected)) OpenPath(file);
    }
    ImGui::EndChild();

    if (ImGui::Button(T("tmap.new", "新建", "New").c_str(), ImVec2(-1.0f, 0.0f))) NewMap();
    ImGui::SameLine();
    if (ImGui::Button(T("tmap.save", "保存", "Save").c_str(), ImVec2(-1.0f, 0.0f))) Save(false);
    if (ImGui::Button(T("tmap.save_as", "另存为", "Save As").c_str(), ImVec2(-1.0f, 0.0f))) Save(true);

    ImGui::Separator();
    ImGui::TextColored(ImVec4(0.45f, 0.75f, 1.0f, 1.0f), "%s",
                       T("tmap.info", "地图信息", "Map Info").c_str());
    if (m_loaded) {
        ImGui::Text("%s: %d x %d", T("tmap.size", "尺寸", "Size").c_str(), m_map.width, m_map.height);
        ImGui::Text("%s: %d x %d", T("tmap.tile_size", "图块尺寸", "Tile size").c_str(),
                    m_map.tileWidth, m_map.tileHeight);
        ImGui::Text("%s: %d", T("tmap.tilesets", "图块集", "Tilesets").c_str(),
                    static_cast<int>(m_map.tilesets.size()));
        ImGui::Text("%s: %d", T("tmap.layers", "图层", "Layers").c_str(), m_map.LayerCount());
        ImGui::Text("%s: %d", T("tmap.solids", "实心格", "Solid cells").c_str(),
                    m_map.CountSolidCells());
        if (!m_filePath.empty()) {
            ImGui::TextWrapped("%s: %s", T("tmap.map_path", "文件", "File").c_str(),
                               m_filePath.c_str());
        }
        if (m_dirty) ImGui::TextColored(ImVec4(1.0f, 0.75f, 0.3f, 1.0f), "* %s",
                                         T("tmap.unsaved", "未保存修改", "Unsaved changes").c_str());
    } else {
        ImGui::TextDisabled("%s", T("tmap.empty", "尚未打开地图", "No map loaded").c_str());
    }

    ImGui::Separator();
    ImGui::TextColored(ImVec4(0.45f, 0.75f, 1.0f, 1.0f), "%s",
                       T("tmap.structure", "工程结构", "Structure").c_str());
    if (ImGui::TreeNode(T("tmap.layers", "图层", "Layers").c_str())) {
        for (int i = 0; i < m_map.LayerCount(); ++i) {
            const TileLayer& l = m_map.layers[i];
            ImGui::Text("%s %d: %s (%.0f%%)", l.visible ? "[v]" : "[ ]", i, l.name.c_str(),
                         l.opacity * 100.0f);
        }
        ImGui::TreePop();
    }
    if (ImGui::TreeNode(T("tmap.tilesets", "图块集", "Tilesets").c_str())) {
        for (int i = 0; i < static_cast<int>(m_map.tilesets.size()); ++i) {
            const TileSetDef& ts = m_map.tilesets[i];
            ImGui::Text("#%d %s gid=%d..%d %dx%d", i, ts.name.c_str(), ts.firstGid,
                        ts.firstGid + ts.TileCount() - 1, ts.tileWidth, ts.tileHeight);
            if (!ts.image.empty()) ImGui::TextWrapped("  %s", ts.image.c_str());
        }
        ImGui::TreePop();
    }
}

// ---------------------------------------------------------------------------
// Canvas
// ---------------------------------------------------------------------------
void TileMapEditor::DrawCanvas(EditorContext& ctx) {
    (void)ctx;
    if (!m_loaded || m_map.LayerCount() == 0) {
        ImGui::TextWrapped("%s", T("tmap.canvas_hint",
                                   "请在左侧新建或打开地图；演示地图会在首次启动时自动创建。",
                                   "Create or open a map on the left; the demo map is created on first launch.").c_str());
        return;
    }

    const ImVec2 cpos = ImGui::GetCursorScreenPos();
    const ImVec2 csize = ImGui::GetContentRegionAvail();
    ImGui::InvisibleButton("##tmap_canvas_hit", csize);
    const bool hovered = ImGui::IsItemHovered();
    ImGuiIO& io = ImGui::GetIO();

    const float tx = static_cast<float>(m_map.tileWidth) * m_zoom;
    const float ty = static_cast<float>(m_map.tileHeight) * m_zoom;
    const ImVec2 origin(cpos.x + 24.0f + m_pan.x, cpos.y + 24.0f + m_pan.y);

    // ---- view interaction ----
    if (hovered) {
        if (io.MouseWheel != 0.0f) {
            m_zoom = std::clamp(m_zoom * (io.MouseWheel > 0.0f ? 1.12f : 0.89f), 0.5f, 8.0f);
        }
        const bool spaceDown = ImGui::IsKeyDown(ImGuiKey_Space);
        if (ImGui::IsMouseClicked(ImGuiMouseButton_Middle) ||
            (spaceDown && ImGui::IsMouseClicked(ImGuiMouseButton_Left))) {
            m_spacePan = true;
            m_lastMouse = io.MousePos;
        }
    }
    if (m_spacePan) {
        if (ImGui::IsMouseDown(ImGuiMouseButton_Middle) || ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
            m_pan.x += io.MousePos.x - m_lastMouse.x;
            m_pan.y += io.MousePos.y - m_lastMouse.y;
            m_lastMouse = io.MousePos;
        } else {
            m_spacePan = false;
        }
    }

    auto screenToTile = [&](const ImVec2& p, int& col, int& row) {
        col = static_cast<int>(std::floor((p.x - origin.x) / tx));
        row = static_cast<int>(std::floor((p.y - origin.y) / ty));
    };

    if (hovered && !m_spacePan) {
        screenToTile(io.MousePos, m_hoverCol, m_hoverRow);
        const bool inside = m_hoverCol >= 0 && m_hoverRow >= 0 &&
                            m_hoverCol < m_map.width && m_hoverRow < m_map.height;
        if (inside) {
            if (ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
                if (m_collisionMode) {
                    PushUndo();
                    m_map.SetCollision(m_currentLayer, m_hoverCol, m_hoverRow, 1);
                    m_dirty = true;
                } else if (m_tool == 2) {
                    PushUndo();
                    m_map.FloodFill(m_currentLayer, m_hoverCol, m_hoverRow, m_currentGid);
                    m_dirty = true;
                } else if (m_tool == 4) {
                    const int gid = m_map.GetTile(m_currentLayer, m_hoverCol, m_hoverRow);
                    if (gid > 0) m_currentGid = gid;
                } else if (m_tool == 3) {
                    m_rectDragging = true;
                    m_rectX0 = m_rectX1 = m_hoverCol;
                    m_rectY0 = m_rectY1 = m_hoverRow;
                } else {
                    BeginStroke();
                    PaintCell(m_hoverCol, m_hoverRow, 0);
                }
            }
            if (ImGui::IsMouseClicked(ImGuiMouseButton_Right)) {
                if (m_collisionMode) {
                    PushUndo();
                    m_map.SetCollision(m_currentLayer, m_hoverCol, m_hoverRow, 0);
                    m_dirty = true;
                } else {
                    BeginStroke();
                    PaintCell(m_hoverCol, m_hoverRow, 1);
                }
            }
            if (m_strokeActive && ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
                PaintCell(m_hoverCol, m_hoverRow, 0);
            }
            if (m_strokeActive && ImGui::IsMouseDown(ImGuiMouseButton_Right)) {
                PaintCell(m_hoverCol, m_hoverRow, 1);
            }
            if (m_rectDragging) {
                m_rectX1 = m_hoverCol;
                m_rectY1 = m_hoverRow;
            }
        }
    }
    if (m_strokeActive && !ImGui::IsMouseDown(ImGuiMouseButton_Left) &&
        !ImGui::IsMouseDown(ImGuiMouseButton_Right)) {
        FinishStroke();
    }
    if (m_rectDragging && !ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
        const int x0 = std::min(m_rectX0, m_rectX1), x1 = std::max(m_rectX0, m_rectX1);
        const int y0 = std::min(m_rectY0, m_rectY1), y1 = std::max(m_rectY0, m_rectY1);
        PushUndo();
        m_map.FillRect(m_currentLayer, x0, y0, x1, y1, m_currentGid);
        m_dirty = true;
        m_rectDragging = false;
    }

    // ---- rendering ----
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(cpos, cpos + csize, IM_COL32(22, 24, 28, 255));

    const int c0 = std::max(0, static_cast<int>(std::floor((cpos.x - origin.x) / tx)) - 1);
    const int r0 = std::max(0, static_cast<int>(std::floor((cpos.y - origin.y) / ty)) - 1);
    const int c1 = std::min(m_map.width - 1,
                            static_cast<int>(std::ceil((cpos.x + csize.x - origin.x) / tx)) + 1);
    const int r1 = std::min(m_map.height - 1,
                            static_cast<int>(std::ceil((cpos.y + csize.y - origin.y) / ty)) + 1);

    // Tiles, bottom layer first.
    for (int li = 0; li < m_map.LayerCount(); ++li) {
        const TileLayer& layer = m_map.layers[li];
        if (!layer.visible) continue;
        const float dim = (li == m_currentLayer) ? 1.0f : 0.45f;
        for (int r = r0; r <= r1; ++r) {
            for (int c = c0; c <= c1; ++c) {
                const int gid = m_map.GetTile(li, c, r);
                if (gid <= 0) continue;
                const ImVec2 a(origin.x + c * tx, origin.y + r * ty);
                const ImVec2 b(a.x + tx, a.y + ty);
                const ImU32 col = GidColor(gid, static_cast<int>(220 * dim * layer.opacity));
                dl->AddRectFilled(a, b, col);
                dl->AddRect(a, b, IM_COL32(0, 0, 0, 120), 0.0f, 1.0f);
                if (tx >= 22.0f && ty >= 18.0f) {
                    char label[16];
                    std::snprintf(label, sizeof(label), "%d", gid);
                    dl->AddText(ImVec2(a.x + 3.0f, a.y + 3.0f), IM_COL32(255, 255, 255, 230), label);
                }
            }
        }
    }

    // Collision overlay.
    if (m_collisionMode) {
        for (int r = r0; r <= r1; ++r) {
            for (int c = c0; c <= c1; ++c) {
                if (!m_map.IsCellSolidUnion(c, r)) continue;
                const ImVec2 a(origin.x + c * tx, origin.y + r * ty);
                dl->AddRectFilled(a, a + ImVec2(tx, ty), IM_COL32(230, 60, 60, 90));
                dl->AddRect(a, a + ImVec2(tx, ty), IM_COL32(255, 90, 90, 220), 0.0f, 1.5f);
            }
        }
    }

    // Grid.
    if (m_showGrid) {
        for (int c = c0; c <= c1 + 1; ++c) {
            const float x = origin.x + c * tx;
            dl->AddLine(ImVec2(x, origin.y + r0 * ty), ImVec2(x, origin.y + (r1 + 1) * ty),
                        IM_COL32(255, 255, 255, 38));
        }
        for (int r = r0; r <= r1 + 1; ++r) {
            const float y = origin.y + r * ty;
            dl->AddLine(ImVec2(origin.x + c0 * tx, y), ImVec2(origin.x + (c1 + 1) * tx, y),
                        IM_COL32(255, 255, 255, 38));
        }
    }

    // Rect drag preview.
    if (m_rectDragging) {
        const int x0 = std::min(m_rectX0, m_rectX1), x1 = std::max(m_rectX0, m_rectX1);
        const int y0 = std::min(m_rectY0, m_rectY1), y1 = std::max(m_rectY0, m_rectY1);
        const ImVec2 a(origin.x + x0 * tx, origin.y + y0 * ty);
        const ImVec2 b(origin.x + (x1 + 1) * tx, origin.y + (y1 + 1) * ty);
        dl->AddRectFilled(a, b, IM_COL32(80, 160, 255, 50));
        dl->AddRect(a, b, IM_COL32(120, 190, 255, 230), 0.0f, 1.5f);
    }

    // Hover highlight.
    if (hovered && m_hoverCol >= 0 && m_hoverRow >= 0 &&
        m_hoverCol < m_map.width && m_hoverRow < m_map.height) {
        const ImVec2 a(origin.x + m_hoverCol * tx, origin.y + m_hoverRow * ty);
        dl->AddRect(a, a + ImVec2(tx, ty), IM_COL32(255, 255, 255, 230), 0.0f, 2.0f);
    }

    // Status overlay.
    char status[256];
    std::snprintf(status, sizeof(status), "%s  col=%d row=%d  zoom=%d%%",
                 m_status.c_str(), m_hoverCol, m_hoverRow, static_cast<int>(m_zoom * 100.0f));
    const ImVec2 textSize = ImGui::CalcTextSize(status);
    dl->AddRectFilled(cpos + ImVec2(6, csize.y - textSize.y - 10),
                      cpos + ImVec2(csize.x - 6, csize.y - 4), IM_COL32(0, 0, 0, 170), 4.0f);
    dl->AddText(cpos + ImVec2(12, csize.y - textSize.y - 7), IM_COL32(220, 230, 240, 255), status);
    const char* hint = T("tmap.pan_hint", "滚轮缩放 / 中键平移", "Wheel zoom / middle-drag pan").c_str();
    const ImVec2 hintSize = ImGui::CalcTextSize(hint);
    dl->AddText(cpos + ImVec2(12, csize.y - hintSize.y - 24), IM_COL32(150, 170, 190, 220), hint);
}

// ---------------------------------------------------------------------------
// Right panels: tileset + layers
// ---------------------------------------------------------------------------
int TileMapEditor::CurrentTilesetIndex() const {
    if (m_map.tilesets.empty()) return -1;
    return std::clamp(m_selectedTileset, 0, static_cast<int>(m_map.tilesets.size()) - 1);
}

void TileMapEditor::SyncTilesetBuffers() {
    const int ti = CurrentTilesetIndex();
    if (ti < 0) {
        m_imagePathBuf[0] = '\0';
        m_tsTileW = m_map.tileWidth;
        m_tsTileH = m_map.tileHeight;
        m_tsMargin = m_tsSpacing = 0;
        return;
    }
    const TileSetDef& ts = m_map.tilesets[ti];
    std::snprintf(m_imagePathBuf, sizeof(m_imagePathBuf), "%s", ts.image.c_str());
    m_tsTileW = ts.tileWidth;
    m_tsTileH = ts.tileHeight;
    m_tsMargin = ts.margin;
    m_tsSpacing = ts.spacing;
}

void TileMapEditor::UpdateTilesetFromImage() {
    const int ti = CurrentTilesetIndex();
    if (ti < 0) return;
    TileSetDef& ts = m_map.tilesets[ti];
    ts.image = m_imagePathBuf;
    if (!ts.image.empty()) {
        ResourceHandle<TextureData> tex =
            ResourceManager::Get().LoadOrNull<TextureData>(ts.image);
        if (const TextureData* data = tex.Get()) {
            ts.imageWidth = data->width;
            ts.imageHeight = data->height;
            if (ts.columns <= 0 && ts.tileWidth > 0) {
                ts.columns = std::max(1, (data->width - ts.margin * 2 + ts.spacing) /
                                             (ts.tileWidth + ts.spacing));
            }
            if (ts.rows <= 0 && ts.tileHeight > 0) {
                ts.rows = std::max(1, (data->height - ts.margin * 2 + ts.spacing) /
                                             (ts.tileHeight + ts.spacing));
            }
        }
    }
    m_dirty = true;
}

void TileMapEditor::DrawTilesetPanel(EditorContext& ctx) {
    (void)ctx;
    ImGui::TextColored(ImVec4(0.45f, 0.75f, 1.0f, 1.0f), "%s",
                       T("tmap.tileset_panel", "图块面板", "Tileset").c_str());

    if (m_map.tilesets.empty()) {
        if (ImGui::Button(T("tmap.add_tileset", "添加图块集", "Add Tileset").c_str(), ImVec2(-1.0f, 0.0f))) {
            TileSetDef ts;
            ts.tileWidth = m_map.tileWidth;
            ts.tileHeight = m_map.tileHeight;
            ts.columns = 4;
            ts.rows = 4;
            ts.firstGid = 1;
            m_map.tilesets.push_back(std::move(ts));
            m_selectedTileset = 0;
            SyncTilesetBuffers();
        }
        return;
    }

    // Tileset selector.
    if (ImGui::BeginCombo("##tmap_ts_select",
                          m_map.tilesets[CurrentTilesetIndex()].name.c_str())) {
        for (int i = 0; i < static_cast<int>(m_map.tilesets.size()); ++i) {
            if (ImGui::Selectable(m_map.tilesets[i].name.c_str(), m_selectedTileset == i)) {
                m_selectedTileset = i;
                SyncTilesetBuffers();
            }
        }
        ImGui::EndCombo();
    }

    ImGui::SetNextItemWidth(-1.0f);
    if (ImGui::InputText("##tmap_image_path", m_imagePathBuf, sizeof(m_imagePathBuf))) {
        UpdateTilesetFromImage();
    }
    if (!m_textureFiles.empty()) {
        if (ImGui::BeginCombo("##tmap_image_browse", T("tmap.browse", "选择贴图…", "Browse…").c_str())) {
            for (const std::string& file : m_textureFiles) {
                const std::string rel = fs::Relative(file, paths::ProjectRoot());
                const std::string label = fs::FileName(file);
                if (ImGui::Selectable(label.c_str(), m_imagePathBuf == rel)) {
                    std::snprintf(m_imagePathBuf, sizeof(m_imagePathBuf), "%s", rel.c_str());
                    UpdateTilesetFromImage();
                }
            }
            ImGui::EndCombo();
        }
    }

    ImGui::SetNextItemWidth(70.0f);
    ImGui::InputInt(T("tmap.tile_w", "宽", "W").c_str(), &m_tsTileW);
    ImGui::SameLine();
    ImGui::SetNextItemWidth(70.0f);
    ImGui::InputInt(T("tmap.tile_h", "高", "H").c_str(), &m_tsTileH);
    ImGui::SetNextItemWidth(70.0f);
    ImGui::InputInt(T("tmap.margin", "边距", "Margin").c_str(), &m_tsMargin);
    ImGui::SameLine();
    ImGui::SetNextItemWidth(70.0f);
    ImGui::InputInt(T("tmap.spacing", "间距", "Spacing").c_str(), &m_tsSpacing);
    if (ImGui::Button(T("tmap.apply_slice", "应用切片参数", "Apply Slice").c_str(), ImVec2(-1.0f, 0.0f))) {
        const int ti = CurrentTilesetIndex();
        if (ti >= 0) {
            TileSetDef& ts = m_map.tilesets[ti];
            ts.tileWidth = std::max(1, m_tsTileW);
            ts.tileHeight = std::max(1, m_tsTileH);
            ts.margin = std::max(0, m_tsMargin);
            ts.spacing = std::max(0, m_tsSpacing);
            ts.columns = 0;
            ts.rows = 0;
            UpdateTilesetFromImage();
            m_dirty = true;
        }
    }

    // Slice grid with gid numbers.
    const int ti = CurrentTilesetIndex();
    TileSetDef& ts = m_map.tilesets[ti];
    if (ts.columns > 0 && ts.rows > 0) {
        ImGui::Text("%s: %d x %d", T("tmap.slice", "切片", "Slice").c_str(), ts.columns, ts.rows);
        ImGui::BeginChild("##tmap_slice_grid", ImVec2(0, 170.0f), true);
        const int buttonSize = 30;
        for (int id = 0; id < ts.columns * ts.rows; ++id) {
            const int gid = ts.firstGid + id;
            if (id % ts.columns != 0) ImGui::SameLine();
            const bool selected = (m_currentGid == gid);
            char label[16];
            std::snprintf(label, sizeof(label), "%d", gid);
            if (ImGui::Button(label, ImVec2(buttonSize, buttonSize))) {
                m_currentGid = gid;
                m_collisionMode = false;
            }
            if (selected) {
                ImGui::GetWindowDrawList()->AddRect(
                    ImGui::GetItemRectMin(), ImGui::GetItemRectMax(),
                    IM_COL32(90, 170, 255, 255), 0.0f, 2.0f);
            }
        }
        ImGui::EndChild();
    } else {
        ImGui::TextDisabled("%s", T("tmap.slice_hint", "填写贴图路径与图块尺寸后自动切片。",
                                   "Set image path and tile size to slice the atlas.").c_str());
    }
    ImGui::Text("%s: %d", T("tmap.selected_gid", "当前图块 GID", "Selected GID").c_str(),
                m_currentGid);
}

void TileMapEditor::DrawLayerPanel(EditorContext& ctx) {
    (void)ctx;
    ImGui::TextColored(ImVec4(0.45f, 0.75f, 1.0f, 1.0f), "%s",
                       T("tmap.layers_panel", "图层", "Layers").c_str());

    ImGui::BeginChild("##tmap_layer_list", ImVec2(0, 120.0f), true);
    for (int i = 0; i < m_map.LayerCount(); ++i) {
        TileLayer& layer = m_map.layers[i];
        ImGui::PushID(i);
        bool visible = layer.visible;
        if (ImGui::Checkbox("##vis", &visible)) {
            layer.visible = visible;
            m_dirty = true;
        }
        ImGui::SameLine();
        const bool selected = (m_currentLayer == i);
        if (ImGui::Selectable(layer.name.c_str(), selected)) m_currentLayer = i;
        ImGui::PopID();
    }
    ImGui::EndChild();

    if (ImGui::Button(T("tmap.add_layer", "添加", "Add").c_str(), ImVec2(70, 0))) {
        const int idx = m_map.AddLayer("Layer " + std::to_string(m_map.LayerCount() + 1));
        m_currentLayer = idx;
        m_dirty = true;
    }
    ImGui::SameLine();
    if (ImGui::Button(T("tmap.remove_layer", "删除", "Remove").c_str(), ImVec2(70, 0))) {
        if (m_currentLayer >= 0) {
            m_map.RemoveLayer(m_currentLayer);
            m_currentLayer = std::min(m_currentLayer, m_map.LayerCount() - 1);
            m_dirty = true;
        }
    }
    ImGui::SameLine();
    if (ImGui::Button("^", ImVec2(30, 0)) && m_currentLayer > 0) {
        std::swap(m_map.layers[m_currentLayer], m_map.layers[m_currentLayer - 1]);
        --m_currentLayer;
        m_dirty = true;
    }
    ImGui::SameLine();
    if (ImGui::Button("v", ImVec2(30, 0)) && m_currentLayer >= 0 &&
        m_currentLayer + 1 < m_map.LayerCount()) {
        std::swap(m_map.layers[m_currentLayer], m_map.layers[m_currentLayer + 1]);
        ++m_currentLayer;
        m_dirty = true;
    }

    if (m_currentLayer >= 0 && m_currentLayer < m_map.LayerCount()) {
        TileLayer& layer = m_map.layers[m_currentLayer];
        char nameBuf[128];
        std::snprintf(nameBuf, sizeof(nameBuf), "%s", layer.name.c_str());
        ImGui::SetNextItemWidth(-1.0f);
        if (ImGui::InputText(T("tmap.rename", "名称", "Name").c_str(), nameBuf, sizeof(nameBuf))) {
            layer.name = nameBuf;
            m_dirty = true;
        }
        float opacity = layer.opacity;
        if (ImGui::SliderFloat(T("tmap.opacity", "不透明度", "Opacity").c_str(), &opacity, 0.0f, 1.0f)) {
            layer.opacity = opacity;
            m_dirty = true;
        }
    }

    ImGui::Separator();
    if (ui::ToggleSwitch("tmap_collision_switch", T("tmap.collision_mode", "碰撞标记模式",
                                                     "Collision paint mode").c_str(),
                         &m_collisionMode)) {
        // toggled
    }
    ImGui::TextWrapped("%s", T("tmap.collision_hint",
                               "左键标记实心（红色叠加），右键清除覆盖；实心格会合并为静态碰撞体。",
                               "Left-click marks solid (red overlay), right-click clears override; "
                               "solid cells merge into static fixtures.").c_str());
    ImGui::Text("%s: %d", T("tmap.solids", "实心格", "Solid cells").c_str(),
                m_map.CountSolidCells());
    if (ui::ToggleSwitch("tmap_apply_collision_switch", T("tmap.apply_collision", "应用时启用碰撞",
                                                           "Enable collision on apply").c_str(),
                         &m_applyCollision)) {
        // toggled
    }
}

// ---------------------------------------------------------------------------
// Stroke helpers
// ---------------------------------------------------------------------------
void TileMapEditor::BeginStroke() {
    if (m_strokeActive) return;
    PushUndo();
    m_strokeActive = true;
}

void TileMapEditor::PaintCell(int col, int row, int button) {
    if (m_currentLayer < 0 || m_currentLayer >= m_map.LayerCount()) return;
    if (col < 0 || row < 0 || col >= m_map.width || row >= m_map.height) return;
    const int gid = (button == 1) ? 0 : m_currentGid;
    if (m_map.GetTile(m_currentLayer, col, row) != gid) {
        m_map.SetTile(m_currentLayer, col, row, gid);
        m_dirty = true;
    }
}

void TileMapEditor::FinishStroke() { m_strokeActive = false; }

void TileMapEditor::SetStatus(const std::string& text) { m_status = text; }

// ---------------------------------------------------------------------------
// Apply to scene + inspector
// ---------------------------------------------------------------------------
void TileMapEditor::ApplyToScene(EditorContext& ctx, Node* forcedNode) {
    if (ctx.sceneModule == nullptr) {
        SetStatus(T("tmap.status_no_scene", "场景模块不可用", "Scene module unavailable"));
        return;
    }
    Scene& scene = ctx.sceneModule->GetScene();
    Node* target = forcedNode;
    if (target == nullptr) target = ctx.selectedNode;

    TileMapComponent* tm = target != nullptr ? target->GetComponent<TileMapComponent>() : nullptr;
    if (tm == nullptr) {
        if (target == nullptr) {
            Node* root = scene.Root();
            if (root == nullptr) {
                SetStatus(T("tmap.status_no_scene", "场景根节点不存在", "Scene root missing"));
                return;
            }
            target = scene.CreateNode("TileMap", root);
            ctx.selectedNode = target;
        }
        tm = target->AddComponent(std::make_unique<TileMapComponent>());
    }
    if (tm == nullptr) return;

    if (m_filePath.empty()) {
        const std::string name = m_saveAsPath.empty() ? "tilemap.getilemap"
                                                       : fs::FileName(m_saveAsPath);
        const std::string path = fs::JoinPath(paths::ProjectRoot(),
                                              fs::JoinPath("assets/maps", name));
        std::string error;
        if (!m_map.SaveToFile(path, &error)) {
            SetStatus(T("tmap.status_save_failed", "保存失败", "Save failed") + ": " + error);
            return;
        }
        m_filePath = path;
        m_saveAsPath = path;
        RefreshFileLists();
    }

    std::string rel = fs::Relative(m_filePath, paths::ProjectRoot());
    if (rel.empty() || rel[0] == '.') rel = m_filePath;
    tm->mapPath = rel;
    tm->map = m_map;
    tm->collisionEnabled = m_applyCollision;
    tm->EnsureMapLoaded(true);
    tm->RebuildCollision();
    SetStatus(T("tmap.status_applied", "已应用到场景节点", "Applied to scene node") + ": " +
              (target != nullptr ? target->Name() : std::string("TileMap")));
}

bool TileMapEditor::DrawInspector(EditorContext& ctx, Node* node, Component& component) {
    auto* tm = dynamic_cast<TileMapComponent*>(&component);
    if (tm == nullptr) return false;

    ImGui::TextColored(ImVec4(0.45f, 0.75f, 1.0f, 1.0f), "%s",
                       T("tmap.inspector_title", "瓦片地图组件", "Tile Map Component").c_str());
    ImGui::Text("%s: %s", T("tmap.map_path", "地图文件", "Map path").c_str(),
                tm->mapPath.empty() ? "(embedded)" : tm->mapPath.c_str());
    if (tm->map.LayerCount() > 0) {
        ImGui::Text("%s: %d | %s: %d", T("tmap.layers", "图层", "Layers").c_str(),
                    tm->map.LayerCount(), T("tmap.solids", "实心格", "Solids").c_str(),
                    tm->map.CountSolidCells());
    }
    bool collision = tm->collisionEnabled;
    if (ImGui::Checkbox(T("tmap.apply_collision", "启用瓦片碰撞", "Enable tile collision").c_str(),
                       &collision)) {
        tm->collisionEnabled = collision;
        tm->RebuildCollision();
    }
    if (ImGui::Button(T("tmap.reload", "重新加载地图", "Reload map").c_str())) {
        tm->EnsureMapLoaded(true);
        tm->RebuildCollision();
    }
    if (ImGui::Button(T("tmap.apply_scene", "应用编辑器地图到该节点",
                        "Apply editor map to this node").c_str())) {
        ApplyToScene(ctx, node);
    }
    return true;
}

} // namespace ge::editor
