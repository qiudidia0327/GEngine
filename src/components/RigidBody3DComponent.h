#pragma once

#include "components/Component.h"
#include "math/Math.h"

namespace ge {

enum class BodyType3D : int {
    Static = 0,
    Dynamic = 1,
    Kinematic = 2,
};

// 3D rigid body component driven by the self-contained Physics3D engine.
// Bodies are created/synced by Physics3D::Step from the node's components.
class RigidBody3DComponent : public Component {
public:
    RigidBody3DComponent();

    BodyType3D bodyType = BodyType3D::Dynamic;
    float mass = 1.0f;
    float gravityScale = 1.0f;
    float linearDamping = 0.0f;
    float angularDamping = 0.0f;
    bool fixedRotation = false;
    bool useGravity = true;

    void OnAttach() override;
    void OnDetach() override;

    Vec3 LinearVelocity() const;
    void SetLinearVelocity(const Vec3& velocity);
    Vec3 AngularVelocity() const;
    void SetAngularVelocity(const Vec3& angularVelocity);
    void ApplyImpulse(const Vec3& impulse);
    void ApplyForce(const Vec3& force);
    void ApplyTorqueImpulse(const Vec3& torqueImpulse);
    float Mass() const;
    void SetMass(float mass);
};

} // namespace ge
