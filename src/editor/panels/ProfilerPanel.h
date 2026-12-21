#pragma once

// GEngine 4.0 Profiler editor panel (ge_editor).
// Declares the entry point consumed by EditorShell.cpp:
//   #if __has_include("editor/panels/ProfilerPanel.h")
//   ... DrawProfilerPanel(m_ctx);  (inside namespace ge::editor)
// The implementation lives in ProfilerPanel.cpp and is appended to ge_editor via
// cmake/modules/module_profiler.cmake.

#include "editor/shell/EditorContext.h"

namespace ge::editor {

// Draws the docked "性能 / 线程追踪" (panel.profiler) window: live sampling controls,
// hotspot table, per-thread waterfall and recent frame histogram.
void DrawProfilerPanel(EditorContext& ctx);

} // namespace ge::editor
