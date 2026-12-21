#include "components/Collider2D.h"

#include "physics/Physics2D.h"
#include "scene/Node.h"

#include <box2d/box2d.h>

namespace ge {

Collider2D::Collider2D() {
    m_type = ComponentType::BoxCollider;
    m_className = "Collider2D";
}

void Collider2D::OnAttach() {
    if (GetNode() != nullptr) Physics2D::Get().RebuildBodyForNode(GetNode());
}

void Collider2D::OnDetach() {
    if (GetNode() != nullptr) Physics2D::Get().DestroyBodyForNode(GetNode());
}

void Collider2D::Rebuild() {
    if (GetNode() != nullptr) Physics2D::Get().RebuildBodyForNode(GetNode());
}

BoxCollider2D::BoxCollider2D() {
    m_type = ComponentType::BoxCollider;
    m_className = "BoxCollider2D";
}

b2Fixture* BoxCollider2D::CreateFixture(b2Body* body) {
    if (body == nullptr) return nullptr;
    b2PolygonShape shape;
    const float hx = size.x * 0.5f != 0.0f ? size.x * 0.5f : 0.5f;
    const float hy = size.y * 0.5f != 0.0f ? size.y * 0.5f : 0.5f;
    shape.SetAsBox(hx, hy, b2Vec2(offset.x, offset.y), 0.0f);
    b2FixtureDef def;
    def.shape = &shape;
    def.density = density;
    def.friction = friction;
    def.restitution = restitution;
    def.isSensor = trigger;
    def.filter.categoryBits = category;
    def.filter.maskBits = mask;
    def.userData.pointer = reinterpret_cast<uintptr_t>(static_cast<Collider2D*>(this));
    return body->CreateFixture(&def);
}

CircleCollider2D::CircleCollider2D() {
    m_type = ComponentType::CircleCollider;
    m_className = "CircleCollider2D";
}

b2Fixture* CircleCollider2D::CreateFixture(b2Body* body) {
    if (body == nullptr) return nullptr;
    b2CircleShape shape;
    shape.m_p.Set(offset.x, offset.y);
    shape.m_radius = radius > 0.0f ? radius : 0.5f;
    b2FixtureDef def;
    def.shape = &shape;
    def.density = density;
    def.friction = friction;
    def.restitution = restitution;
    def.isSensor = trigger;
    def.filter.categoryBits = category;
    def.filter.maskBits = mask;
    def.userData.pointer = reinterpret_cast<uintptr_t>(static_cast<Collider2D*>(this));
    return body->CreateFixture(&def);
}

} // namespace ge
