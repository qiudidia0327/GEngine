#pragma once

#include "components/Component.h"
#include "math/Math.h"

namespace ge {

// Capsule character controller driven by Physics3D. Attach a CapsuleCollider3D to the same
// node for world collision queries. Move() queues a displacement consumed on the next
// Physics3D::Step; Lua/C++ may also call Physics3D::Get().MoveCharacter() immediately.
class CharacterController3D : public Component {
public:
    CharacterController3D();

    float speed = 5.0f;
    float jumpSpeed = 6.0f;
    float gravity = 18.0f;
    float radius = 0.3f;
    float height = 1.0f;
    float stepOffset = 0.3f;

    // Current controller velocity (m/s), maintained by Physics3D.
    Vec3 velocity{0.0f, 0.0f, 0.0f};
    bool grounded = false;

    // Queued displacement for the next fixed step.
    Vec3 pendingDelta{0.0f, 0.0f, 0.0f};
    bool hasPendingMove = false;

    // Requests a movement (consumed by the next Physics3D step).
    void Move(const Vec3& desiredDelta);
    bool IsGrounded() const;
    // Sets upward velocity when grounded (jump).
    void Jump();

    void OnAttach() override;
    void OnDetach() override;
};

} // namespace ge
