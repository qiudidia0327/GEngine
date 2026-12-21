#include "components/CharacterController3D.h"

#include "physics/Physics3D.h"
#include "scene/Node.h"

namespace ge {

CharacterController3D::CharacterController3D() {
    m_type = ComponentType::Unknown;
    m_className = "CharacterController3D";
}

void CharacterController3D::OnAttach() {
    if (GetNode() != nullptr) Physics3D::Get().RegisterNode(GetNode());
}

void CharacterController3D::OnDetach() {
    if (GetNode() != nullptr) Physics3D::Get().UnregisterNode(GetNode());
}

void CharacterController3D::Move(const Vec3& desiredDelta) {
    pendingDelta = desiredDelta;
    hasPendingMove = true;
}

bool CharacterController3D::IsGrounded() const {
    return grounded;
}

void CharacterController3D::Jump() {
    if (grounded) velocity.y = jumpSpeed;
}

} // namespace ge
