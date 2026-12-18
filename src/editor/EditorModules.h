#pragma once

namespace ge {
class Application;
}

namespace ge::editor {

// Registers the workspace editors module (blueprint editor, code editor, scene editor, AI
// panel hooks) on an Application. Register after EditorShell.
void RegisterEditorModules(Application& app);

} // namespace ge::editor
