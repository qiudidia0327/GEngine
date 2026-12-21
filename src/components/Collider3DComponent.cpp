#include "components/Collider3DComponent.h"

#include "physics/Physics3D.h"
#include "scene/Node.h"

namespace ge {

Collider3DComponent::Collider3DComponent() {
    m_type = ComponentType::Unknown;
    m_className = "Collider3DComponent";
}

void Collider3DComponent::OnAttach() {
    if (GetNode() != nullptr) Physics3D::Get().RegisterNode(GetNode());
}

void Collider3DComponent::OnDetach() {
    if (GetNode() != nullptr) Physics3D::Get().UnregisterNode(GetNode());
}

BoxCollider3D::BoxCollider3D() { m_className = "BoxCollider3D"; }

SphereCollider3D::SphereCollider3D() { m_className = "SphereCollider3D"; }

CapsuleCollider3D::CapsuleCollider3D() { m_className = "CapsuleCollider3D"; }

} // namespace ge
