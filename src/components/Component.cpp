#include "components/Component.h"

namespace ge {

void Component::AttachTo(Node* node) {
    if (m_node == node) return;
    if (m_node != nullptr) OnDetach();
    m_node = node;
    if (m_node != nullptr) OnAttach();
}

void Component::Detach() {
    if (m_node != nullptr) {
        OnDetach();
        m_node = nullptr;
    }
}

} // namespace ge
