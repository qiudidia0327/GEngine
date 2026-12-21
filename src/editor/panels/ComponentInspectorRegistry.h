#pragma once

// GEngine 4.0 module inspector hook.
// Feature modules register custom inspector editors for their own components (by class name)
// from their RegisterXxxWorkspace(EditorShell&) entry point, without touching Panels.cpp:
//
//   RegisterComponentInspector("AnimatorComponent",
//       [](EditorContext& ctx, Node* node, Component& c) -> bool { ...; return true; });
//
// A registered inspector takes precedence over the built-in per-type inspector block in
// Panels.cpp. Return true when the component was handled. The handler runs inside the
// inspector child region (ImGui widgets can be emitted directly) and may record undoable
// edits through ctx.sceneEditor->ApplyComponentJson(node, &component, before, after, desc).

#include "components/Component.h"
#include "editor/shell/EditorContext.h"

#include <functional>
#include <string>
#include <utility>
#include <vector>

namespace ge {
class Node;
} // namespace ge

namespace ge::editor {

using ComponentInspectorFn = std::function<bool(EditorContext&, Node*, Component&)>;

inline std::vector<std::pair<std::string, ComponentInspectorFn>>& ComponentInspectorRegistry() {
    static std::vector<std::pair<std::string, ComponentInspectorFn>> registry;
    return registry;
}

inline void RegisterComponentInspector(const std::string& className, ComponentInspectorFn fn) {
    ComponentInspectorRegistry().emplace_back(className, std::move(fn));
}

inline bool DrawRegisteredComponentInspector(EditorContext& ctx, Node* node, Component& component) {
    for (auto& entry : ComponentInspectorRegistry()) {
        if (entry.first == component.ClassName() && entry.second) {
            if (entry.second(ctx, node, component)) return true;
        }
    }
    return false;
}

} // namespace ge::editor