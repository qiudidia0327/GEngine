#pragma once

// GEngine 4.1 lightweight self-contained 3D physics (pure CPU, no third-party dependency).
//
// The singleton is driven by SceneModule::OnFixedUpdate via Physics3D::Get().Step(scene, dt).
// Bodies are lazily created/synced from Node components each step, so the module works without
// an explicit Initialize() call. Component-facing helpers (ApplyImpulse, SetLinearVelocity, ...)
// ensure a body exists on demand.

#include "math/Math.h"

#include <cstdint>
#include <memory>

namespace ge {

class Scene;
class Node;
class CharacterController3D;

// Result of a 3D physics ray query (see Physics3D::Raycast).
struct Physics3DRayHit {
    Node* node = nullptr; // first hit node, nullptr on miss
    float distance = 0.0f;
    Vec3 point{0.0f, 0.0f, 0.0f};
    Vec3 normal{0.0f, 1.0f, 0.0f};
};

class Physics3D {
public:
    static Physics3D& Get();

    // Drops all bodies, contact state and cached scene. Called by SceneModule on scene
    // switches / shutdown. Safe to call repeatedly.
    void Shutdown();
    void Clear();

    // Advances the simulation by one fixed step: sync components -> broad/narrow phase ->
    // impulse solver -> integrate -> write back to nodes -> dispatch contact events.
    void Step(Scene& scene, float fixedDt);

    void SetGravity(const Vec3& gravity);
    Vec3 Gravity() const;

    int BodyCount() const;
    uint64_t StepCount() const;

    // Ray vs all enabled Collider3D components in `scene`. Direction is normalized internally.
    //   maxDistance <= 0 means unbounded. `ignore` skips that node and its subtree.
    //   mask filters colliders by (collider.category & mask) != 0.
    bool Raycast(const Scene& scene, const Vec3& origin, const Vec3& direction, float maxDistance,
                 Physics3DRayHit* outHit, const Node* ignore = nullptr,
                 uint32_t mask = 0xFFFFFFFFu);

    // ---- component-facing API (used by RigidBody3DComponent / CharacterController3D) ----
    // Ensures a body entry exists for the node (called from component OnAttach).
    void RegisterNode(Node* node);
    void UnregisterNode(Node* node);
    // Creates the body from current components if missing (called before first Step).
    void EnsureBodyForNode(Node* node);

    Vec3 LinearVelocity(const Node* node) const;
    void SetLinearVelocity(Node* node, const Vec3& velocity);
    Vec3 AngularVelocity(const Node* node) const;
    void SetAngularVelocity(Node* node, const Vec3& angularVelocity);
    void ApplyImpulse(Node* node, const Vec3& impulse);
    void ApplyForce(Node* node, const Vec3& force);
    void ApplyTorqueImpulse(Node* node, const Vec3& torqueImpulse);
    float Mass(const Node* node) const;
    void SetMass(Node* node, float mass);

    // Character controller capsule movement with axis-separated collision sliding.
    // Returns true when the controller is grounded after the move.
    bool MoveCharacter(Node* node, const Vec3& desiredDelta, float dt);
    bool IsGrounded(const Node* node) const;

private:
    Physics3D();
    ~Physics3D();
    Physics3D(const Physics3D&) = delete;
    Physics3D& operator=(const Physics3D&) = delete;

    struct Impl;
    std::unique_ptr<Impl> m_impl;
};

} // namespace ge
