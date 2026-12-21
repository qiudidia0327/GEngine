#pragma once

// GEngine 4.0 3D physics module editor hooks.
// Called by EditorModules.cpp at the end of editor initialization.

namespace ge {
class EditorShell;
} // namespace ge

namespace ge::editor {

void RegisterPhysics3DEditorHooks(EditorShell& shell);

} // namespace ge::editor
