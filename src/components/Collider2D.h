#pragma once

#include "components/Component.h"
#include "math/Math.h"

#include <cstdint>
#include <functional>

class b2Body;
class b2Fixture;

namespace ge {

class Node;

// Base class for 2D colliders (Box2D fixtures attached to the node's body).
class Collider2D : public Component {
public:
    Collider2D();

    Vec2 offset{0.0f, 0.0f};
    bool trigger = false; // sensor: fires trigger callbacks instead of collision callbacks
    float density = 1.0f;
    float friction = 0.3f;
    float restitution = 0.0f;
    // Collision filtering (Box2D filter bits): this collider belongs to `category` and only
    // collides with colliders whose category intersects `mask`.
    uint16_t category = 0x0001;
    uint16_t mask = 0xFFFF;

    bool IsTrigger() const { return trigger; }

    // Contact callbacks, invoked after the physics step (never inside Box2D callbacks).
    std::function<void(Node* other)> onTriggerEnter;
    std::function<void(Node* other)> onTriggerStay;
    std::function<void(Node* other)> onTriggerExit;
    std::function<void(Node* other)> onCollisionEnter;
    std::function<void(Node* other)> onCollisionStay;
    std::function<void(Node* other)> onCollisionExit;

    // Creates and attaches the Box2D fixture to `body` (implemented by concrete colliders).
    virtual b2Fixture* CreateFixture(b2Body* body) = 0;

    void OnAttach() override;
    void OnDetach() override;
    // Call after modifying collider properties at runtime.
    void Rebuild();
};

// Axis-aligned box collider. `size` is the full width/height in world units.
class BoxCollider2D : public Collider2D {
public:
    BoxCollider2D();
    Vec2 size{1.0f, 1.0f};
    b2Fixture* CreateFixture(b2Body* body) override;
};

// Circle collider.
class CircleCollider2D : public Collider2D {
public:
    CircleCollider2D();
    float radius = 0.5f;
    b2Fixture* CreateFixture(b2Body* body) override;
};

} // namespace ge
