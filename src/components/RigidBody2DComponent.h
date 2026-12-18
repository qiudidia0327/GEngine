#pragma once

#include "components/Component.h"
#include "math/Math.h"

namespace ge {

enum class BodyType2D : int {
    Static = 0,
    Dynamic = 1,
    Kinematic = 2,
};

// Box2D rigid body component. Body/fixtures are created from Node components by Physics2D.
class RigidBody2DComponent : public Component {
public:
    RigidBody2DComponent();

    BodyType2D bodyType = BodyType2D::Dynamic;
    float gravityScale = 1.0f;
    float linearDamping = 0.0f;
    float angularDamping = 0.0f;
    bool fixedRotation = false;
    bool bullet = false;

    void OnAttach() override;
    void OnDetach() override;
    // Rebuilds the Box2D body after modifying bodyType or damping properties.
    void Rebuild();

    bool IsBodyValid() const;

    Vec2 LinearVelocity() const;
    void SetLinearVelocity(const Vec2& velocity);
    float AngularVelocity() const;
    void SetAngularVelocity(float omega);
    void ApplyForce(const Vec2& force);
    void ApplyLinearImpulse(const Vec2& impulse);
    float Mass() const;
};

} // namespace ge
