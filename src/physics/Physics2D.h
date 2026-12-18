#pragma once

#include "math/Math.h"

#include <box2d/box2d.h>

#include <cstdint>
#include <memory>

namespace ge {

class Node;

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

    // Advances the world by one fixed step, dispatches trigger/collision callbacks,
    // then syncs dynamic/kinematic bodies back to node transforms.
    void Step(float fixedDt);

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
