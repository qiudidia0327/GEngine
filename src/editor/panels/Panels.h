#pragma once

#include "editor/shell/EditorContext.h"
#include "math/Math.h"

namespace ge::editor {

// Dock panels of the Godot-style editor shell (all UI code lives in src/editor/).
void DrawSceneTreePanel(EditorContext& ctx);
void DrawFileSystemPanel(EditorContext& ctx);
void DrawFileManagerPanel(EditorContext& ctx);
void DrawInspectorPanel(EditorContext& ctx);
void DrawOutputPanel(EditorContext& ctx);
void DrawDebuggerPanel(EditorContext& ctx);
void DrawResourcePanel(EditorContext& ctx);
void DrawSearchPanel(EditorContext& ctx);
void DrawScene3DViewport(EditorContext& ctx);

// Starts inline renaming of the selected scene-tree node (bound to F2 / context menu).
void BeginSceneTreeRename(EditorContext& ctx);
// Instantiates a dropped .geprefab / .gescene asset under `parent` (nullptr = scene root).
// When placeAtWorld is true the new node is moved to worldPos (2D viewport drop).
Node* InstantiateDroppedAsset(EditorContext& ctx, const std::string& rel, Node* parent,
                             bool placeAtWorld, const Vec2& worldPos);
// Editor settings window (UI scale, light theme, shortcut rebinding) and crash recovery dialog.
void DrawEditorSettingsWindow(EditorContext& ctx);
void DrawRecoveryDialog(EditorContext& ctx);

// Floating windows opened from the Help/File menus.
void DrawShortcutsWindow(EditorContext& ctx);
void DrawAboutWindow(EditorContext& ctx);
void DrawProjectWizard(EditorContext& ctx);

// Stage 16 / 16.1 windows and actions (ExtraPanels.cpp).
void DrawImportWizard(EditorContext& ctx);
void DrawExportDialog(EditorContext& ctx);
void DrawOnboardingWindow(EditorContext& ctx);
void RunUpdateCheckAction(EditorContext& ctx);
void DrawUpdateDialog(EditorContext& ctx);

} // namespace ge::editor
