#pragma once

#include "components/Component.h"
#include "math/Math.h"

#include <cstdint>
#include <functional>

namespace ge {

class Node;

// Base class for 3D colliders (Box / Sphere / Capsule) driven by Physics3D.
// Collider-only nodes get an implicit static body; attach a RigidBody3DComponent for dynamics.
class Collider3DComponent : public Component {
public:
    Collider3DComponent();

    Vec3 offset{0.0f, 0.0f, 0.0f};
    bool trigger = false; // sensor: fires trigger callbacks instead of collision response
    float friction = 0.4f;
    float restitution = 0.0f;
    // Collision filtering: this collider belongs to `category` and only interacts with
    // colliders whose category intersects `mask`.
    uint32_t category = 0x00000001u;
    uint32_t mask = 0xFFFFFFFFu;

    bool IsTrigger() const { return trigger; }

    // Contact callbacks, dispatched after the physics step (never inside the solver).
    std::function<void(Node* other)> onTriggerEnter;
    std::function<void(Node* other)> onTriggerStay;
    std::function<void(Node* other)> onTriggerExit;
    std::function<void(Node* other)> onCollisionEnter;
    std::function<void(Node* other)> onCollisionStay;
    std::function<void(Node* other)> onCollisionExit;

    void OnAttach() override;
    void OnDetach() override;
};

// Axis-aligned (local) box collider. halfExtents is the half size on each axis.
class BoxCollider3D : public Collider3DComponent {
public:
    BoxCollider3D();
    Vec3 halfExtents{0.5f, 0.5f, 0.5f};
};

// Sphere collider.
class SphereCollider3D : public Collider3DComponent {
public:
    SphereCollider3D();
    float radius = 0.5f;
};

// Capsule collider along the local Y axis. `height` is the cylinder length; the total
// height is height + 2 * radius.
class CapsuleCollider3D : public Collider3DComponent {
public:
    CapsuleCollider3D();
    float radius = 0.5f;
    float height = 1.0f;
};

} // namespace ge
