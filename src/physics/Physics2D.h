#pragma once

#include "math/Math.h"

#include <box2d/box2d.h>

#include <cstdint>
#include <memory>
#include <vector>

namespace ge {

class Node;

// Axis-aligned static box in a node's local space (used by tile map collision merging).
struct StaticBoxRect {
    Vec2 center{0.0f, 0.0f};
    Vec2 halfSize{0.5f, 0.5f};
};

// Box2D 2.4 world wrapper: body creation from Node components, fixed step, contact callbacks,
// and transform write-back to nodes.
class Physics2D {
public:
    static Physics2D& Get();

    void Initialize(const Vec2& gravity = Vec2{0.0f, -9.81f});
    void Shutdown();
    bool IsInitialized() const;

    b2World* World() const;
    void SetGravity(const Vec2& gravity);
    Vec2 Gravity() const;

    // Rebuilds the Box2D body of a node from its RigidBody2DComponent + Collider2D components.
    // If the node has colliders but no rigid body component, an implicit static body is created.
    // Returns nullptr when nothing should be simulated (e.g. physics not initialized).
    b2Body* RebuildBodyForNode(Node* node);
    void DestroyBodyForNode(Node* node);
    b2Body* GetBody(const Node* node) const;

    // Ensures a body exists for the node (static when it has no RigidBody2DComponent) without
    // destroying an existing body. Used by tile map collision.
    b2Body* EnsureBodyForNode(Node* node);
    // Replaces the node's marker-owned static box fixtures (marker is typically the
    // TileMapComponent*). Fixtures are attached to the node's existing body (static or the
    // RigidBody2D body).
    void SetNodeStaticBoxes(Node* node, void* marker, const std::vector<StaticBoxRect>& boxes,
                            uint16_t categoryBits = 0x0001);
    // Destroys only fixtures whose userData pointer equals `marker` (keeps collider fixtures).
    void RemoveNodeFixtures(Node* node, void* marker);

    // Advances the world by one fixed step, dispatches trigger/collision callbacks,
    // then syncs dynamic/kinematic bodies back to node transforms.
    void Step(float fixedDt);

    // Casts a ray from `from` to `to` against all fixtures whose category intersects
    // `categoryMask` (default: everything). Returns the nearest hit node (skipping `ignore`),
    // optionally reporting the world-space hit point and surface normal.
    Node* Raycast(const Vec2& from, const Vec2& to, Node* ignore = nullptr,
                  Vec2* outHitPoint = nullptr, Vec2* outNormal = nullptr,
                  uint16_t categoryMask = 0xFFFF) const;

    uint64_t StepCount() const;
    int BodyCount() const;
    void Clear();

private:
    Physics2D();
    ~Physics2D();
    Physics2D(const Physics2D&) = delete;
    Physics2D& operator=(const Physics2D&) = delete;

    struct Impl;
    std::unique_ptr<Impl> m_impl;
};

// Fixed-timestep accumulator independent of frame rate (physics / deterministic logic).
class FixedTimestep {
public:
    explicit FixedTimestep(float fixedDt = 1.0f / 50.0f) : m_fixedDt(fixedDt) {}

    void SetFixedDt(float dt) { m_fixedDt = dt; }
    float FixedDt() const { return m_fixedDt; }
    float Accumulator() const { return m_accumulator; }

    // Advances the accumulator; returns the number of fixed steps that should run now.
    // `maxSteps` guards against spiral of death.
    template <typename Fn>
    int Advance(float frameDt, Fn&& stepFn, int maxSteps = 8) {
        m_accumulator += frameDt;
        int steps = 0;
        while (m_accumulator >= m_fixedDt && steps < maxSteps) {
            stepFn(m_fixedDt);
            m_accumulator -= m_fixedDt;
            ++steps;
        }
        if (m_accumulator > m_fixedDt * static_cast<float>(maxSteps)) m_accumulator = 0.0f;
        return steps;
    }

private:
    float m_fixedDt;
    float m_accumulator = 0.0f;
};

} // namespace ge
