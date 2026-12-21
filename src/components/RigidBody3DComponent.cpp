#include "components/RigidBody3DComponent.h"

#include "physics/Physics3D.h"
#include "scene/Node.h"

namespace ge {

RigidBody3DComponent::RigidBody3DComponent() {
    m_type = ComponentType::Unknown;
    m_className = "RigidBody3DComponent";
}

void RigidBody3DComponent::OnAttach() {
    if (GetNode() != nullptr) Physics3D::Get().RegisterNode(GetNode());
}

void RigidBody3DComponent::OnDetach() {
    if (GetNode() != nullptr) Physics3D::Get().UnregisterNode(GetNode());
}

Vec3 RigidBody3DComponent::LinearVelocity() const {
    return GetNode() != nullptr ? Physics3D::Get().LinearVelocity(GetNode()) : Vec3{0, 0, 0};
}

void RigidBody3DComponent::SetLinearVelocity(const Vec3& velocity) {
    if (GetNode() != nullptr) Physics3D::Get().SetLinearVelocity(GetNode(), velocity);
}

Vec3 RigidBody3DComponent::AngularVelocity() const {
    return GetNode() != nullptr ? Physics3D::Get().AngularVelocity(GetNode()) : Vec3{0, 0, 0};
}

void RigidBody3DComponent::SetAngularVelocity(const Vec3& angularVelocity) {
    if (GetNode() != nullptr) Physics3D::Get().SetAngularVelocity(GetNode(), angularVelocity);
}

void RigidBody3DComponent::ApplyImpulse(const Vec3& impulse) {
    if (GetNode() != nullptr) Physics3D::Get().ApplyImpulse(GetNode(), impulse);
}

void RigidBody3DComponent::ApplyForce(const Vec3& force) {
    if (GetNode() != nullptr) Physics3D::Get().ApplyForce(GetNode(), force);
}

void RigidBody3DComponent::ApplyTorqueImpulse(const Vec3& torqueImpulse) {
    if (GetNode() != nullptr) Physics3D::Get().ApplyTorqueImpulse(GetNode(), torqueImpulse);
}

float RigidBody3DComponent::Mass() const {
    return GetNode() != nullptr ? Physics3D::Get().Mass(GetNode()) : 0.0f;
}

void RigidBody3DComponent::SetMass(float mass) {
    if (GetNode() != nullptr) Physics3D::Get().SetMass(GetNode(), mass);
}

} // namespace ge
