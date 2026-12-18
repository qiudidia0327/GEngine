#include "components/Component.h"

namespace ge {

void Component::AttachTo(Node* node) {
    // Only records ownership. OnAttach/OnDetach are driven by the Scene lifecycle
    // (Awake) or by Node::AddComponent for nodes that are already started.
    if (m_node == node) return;
    if (m_node != nullptr) OnDetach();
    m_node = node;
}

void Component::Detach() {
    if (m_node != nullptr) {
        OnDetach();
        m_node = nullptr;
    }
}

} // namespace ge
