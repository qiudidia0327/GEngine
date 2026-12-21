#pragma once

#include "imgui.h"

namespace ge::editor {

struct EditorContext;

// Full lighting panel content (global settings, presets, scene light list, add/save/reload).
// Safe to embed inside any ImGui window.
void DrawLightingPanel(EditorContext& ctx);

// Viewport overlay: a "光照" toggle button plus a default-open floating panel anchored to the
// 3D viewport. Called from Scene3DViewport.cpp inside the viewport child.
void DrawLightingOverlay(EditorContext& ctx, const ImVec2& origin, const ImVec2& avail);

// Registers the LightComponent inspector override (all V2 fields). Called lazily by the panel.
void RegisterLightingInspector();

} // namespace ge::editor
