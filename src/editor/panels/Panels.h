#pragma once

#include "editor/shell/EditorContext.h"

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

// Floating windows opened from the Help/File menus.
void DrawShortcutsWindow(EditorContext& ctx);
void DrawAboutWindow(EditorContext& ctx);
void DrawProjectWizard(EditorContext& ctx);

// Stage 16 / 16.1 windows and actions (ExtraPanels.cpp).
void DrawImportWizard(EditorContext& ctx);
void DrawExportDialog(EditorContext& ctx);
void DrawOnboardingWindow(EditorContext& ctx);
void RunUpdateCheckAction(EditorContext& ctx);

} // namespace ge::editor
