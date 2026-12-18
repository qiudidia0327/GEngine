#include "components/RigidBody2DComponent.h"

#include "physics/Physics2D.h"
#include "scene/Node.h"

#include <box2d/box2d.h>

namespace ge {

RigidBody2DComponent::RigidBody2DComponent() {
    m_type = ComponentType::RigidBody;
    m_className = "RigidBody2DComponent";
}

void RigidBody2DComponent::OnAttach() {
    if (GetNode() != nullptr) Physics2D::Get().RebuildBodyForNode(GetNode());
}

void RigidBody2DComponent::OnDetach() {
    if (GetNode() != nullptr) Physics2D::Get().DestroyBodyForNode(GetNode());
}

void RigidBody2DComponent::Rebuild() {
    if (GetNode() != nullptr) Physics2D::Get().RebuildBodyForNode(GetNode());
}

bool RigidBody2DComponent::IsBodyValid() const {
    return GetNode() != nullptr && Physics2D::Get().GetBody(GetNode()) != nullptr;
}

Vec2 RigidBody2DComponent::LinearVelocity() const {
    b2Body* body = GetNode() != nullptr ? Physics2D::Get().GetBody(GetNode()) : nullptr;
    if (body == nullptr) return Vec2{};
    const b2Vec2 v = body->GetLinearVelocity();
    return {v.x, v.y};
}

void RigidBody2DComponent::SetLinearVelocity(const Vec2& velocity) {
    b2Body* body = GetNode() != nullptr ? Physics2D::Get().GetBody(GetNode()) : nullptr;
    if (body == nullptr) return;
    body->SetLinearVelocity(b2Vec2(velocity.x, velocity.y));
}

float RigidBody2DComponent::AngularVelocity() const {
    b2Body* body = GetNode() != nullptr ? Physics2D::Get().GetBody(GetNode()) : nullptr;
    return body != nullptr ? body->GetAngularVelocity() : 0.0f;
}

void RigidBody2DComponent::SetAngularVelocity(float omega) {
    b2Body* body = GetNode() != nullptr ? Physics2D::Get().GetBody(GetNode()) : nullptr;
    if (body != nullptr) body->SetAngularVelocity(omega);
}

void RigidBody2DComponent::ApplyForce(const Vec2& force) {
    b2Body* body = GetNode() != nullptr ? Physics2D::Get().GetBody(GetNode()) : nullptr;
    if (body != nullptr) body->ApplyForceToCenter(b2Vec2(force.x, force.y), true);
}

void RigidBody2DComponent::ApplyLinearImpulse(const Vec2& impulse) {
    b2Body* body = GetNode() != nullptr ? Physics2D::Get().GetBody(GetNode()) : nullptr;
    if (body != nullptr) {
        body->ApplyLinearImpulse(b2Vec2(impulse.x, impulse.y), body->GetWorldCenter(), true);
    }
}

float RigidBody2DComponent::Mass() const {
    b2Body* body = GetNode() != nullptr ? Physics2D::Get().GetBody(GetNode()) : nullptr;
    return body != nullptr ? body->GetMass() : 0.0f;
}

} // namespace ge
