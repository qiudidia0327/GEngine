#pragma once

// GEngine 4.1 TileMap workspace (Workspace::TileMap = 9).
//
// RegisterTileMapWorkspace is called from EditorModules.cpp via __has_include. It installs the
// workspace content, the Ctrl+S save handler, the TileMapComponent inspector override and a
// workspace-scoped undo/redo dispatcher. The editor itself is a function-local static instance
// owned by the registration function.

#include "editor/shell/EditorContext.h"
#include "tilemap/TileMapProject.h"

#include "imgui.h"

#include <string>
#include <vector>

namespace ge {
class Node;
class Component;
} // namespace ge

namespace ge::editor {

class EditorShell;

// Called by EditorModules.cpp when editor/tilemap_editor/TileMapEditor.h is present.
void RegisterTileMapWorkspace(EditorShell& shell);

class TileMapEditor {
public:
    TileMapEditor();

    // Workspace content entry point (installed into ctx.workspaceContent[Workspace::TileMap]).
    void Draw(EditorContext& ctx);

    // Ctrl+S / Save As handler. Returns true when the workspace handled the save.
    bool Save(bool saveAs);

    // Ctrl+Z / Ctrl+Y dispatcher target.
    bool UndoRedo(bool redo);

    // Opens a .getilemap/.tmx/.tmj file into the editor.
    void OpenPath(const std::string& path);

    // TileMapComponent inspector override (registered via RegisterComponentInspector).
    bool DrawInspector(EditorContext& ctx, Node* node, Component& component);

private:
    // ---- document state ----
    TileMapData m_map;
    std::string m_filePath;
    std::string m_saveAsPath;
    bool m_dirty = false;
    bool m_loaded = false;

    // ---- undo/redo (JSON snapshots of the whole map document) ----
    std::vector<std::string> m_undoStack;
    std::vector<std::string> m_redoStack;
    void PushUndo();
    void RestoreSnapshot(const std::string& jsonText);

    // ---- editor tool state ----
    int m_currentLayer = 0;
    int m_currentGid = 1;
    int m_tool = 0; // 0 brush, 1 eraser, 2 fill, 3 rect, 4 pick
    bool m_collisionMode = false;
    bool m_showGrid = true;
    bool m_applyCollision = true;
    float m_zoom = 2.0f;
    ImVec2 m_pan{20.0f, 20.0f};

    // ---- canvas interaction ----
    bool m_strokeActive = false;
    int m_strokeButton = 0;
    bool m_rectDragging = false;
    int m_rectX0 = 0, m_rectY0 = 0, m_rectX1 = 0, m_rectY1 = 0;
    int m_hoverCol = -1, m_hoverRow = -1;
    bool m_spacePan = false;
    ImVec2 m_lastMouse{0.0f, 0.0f};

    // ---- panels / browser ----
    std::vector<std::string> m_mapFiles;
    std::vector<std::string> m_textureFiles;
    char m_imagePathBuf[256] = {};
    int m_tsTileW = 16, m_tsTileH = 16, m_tsMargin = 0, m_tsSpacing = 0;
    int m_selectedTileset = 0;
    char m_layerNameBuf[128] = {};
    char m_openPathBuf[256] = {};
    std::string m_status;
    bool m_envChecked = false;
    bool m_demoEnsured = false;

    // ---- drawing / actions ----
    void EnsureStartup(EditorContext& ctx);
    void RefreshFileLists();
    void NewMap();
    void EnsureDemoMap();
    void ApplyToScene(EditorContext& ctx, Node* forcedNode = nullptr);
    void DrawToolbar(EditorContext& ctx);
    void DrawBrowserPanel(EditorContext& ctx);
    void DrawCanvas(EditorContext& ctx);
    void DrawTilesetPanel(EditorContext& ctx);
    void DrawLayerPanel(EditorContext& ctx);
    void DrawStatusBar();

    void BeginStroke();
    void PaintCell(int col, int row, int button);
    void FinishStroke();
    void ApplyToolAt(int col, int row);
    void UpdateTilesetFromImage();
    void SyncTilesetBuffers();
    int CurrentTilesetIndex() const;
    void SetStatus(const std::string& text);
};

} // namespace ge::editor
