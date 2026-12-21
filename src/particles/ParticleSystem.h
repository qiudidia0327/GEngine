#pragma once

#include "math/Math.h"
#include "render/WorldDrawList.h"

#include <cstddef>
#include <cstdint>
#include <vector>

namespace ge {

enum class ParticleShape {
    Point,
    Rect,
    Ring,
};

// One-shot burst parameters. Coordinates are world space. Velocity can either be
// supplied explicitly (vx/vy) or generated from angle/spread/speed.
struct ParticleBurstOptions {
    int count = 1;
    float speed = 4.0f;
    float speedJitter = 1.0f;
    float angle = 0.0f;
    float spread = 6.28318530718f;

    bool hasVelocity = false;
    float vx = 0.0f;
    float vy = 0.0f;

    float life = 0.4f;
    float lifeJitter = 0.1f;
    float size = 0.1f;
    float endSize = -1.0f; // <0 means same size.

    Vec4 color{1.0f, 1.0f, 1.0f, 1.0f};
    Vec4 endColor{0.0f, 0.0f, 0.0f, -1.0f}; // w<0 means RGB stays, alpha fades to 0.

    float gravity = 0.0f;
    float damping = 0.0f; // exponential velocity decay coefficient, per second.
    float angularVelocity = 0.0f;
    bool additive = true;

    ParticleShape shape = ParticleShape::Point;
    float width = 0.0f;
    float height = 0.0f;
    float radius = 0.0f;
};

// Continuous emitter. Rate is particles/second. Emitters are updated and drawn
// through ParticleSystem; call RemoveEmitter when the effect should stop.
struct ParticleEmitterConfig : ParticleBurstOptions {
    float x = 0.0f;
    float y = 0.0f;
    float rate = 10.0f;
};

class ParticleSystem {
public:
    static ParticleSystem& Get();

    void SetMaxParticles(std::size_t max);
    std::size_t MaxParticles() const { return m_pool.size(); }
    std::size_t ActiveCount() const { return m_active; }

    void Clear();
    int Burst(float x, float y, const ParticleBurstOptions& options);
    int AddEmitter(const ParticleEmitterConfig& config);
    bool RemoveEmitter(int emitterId);
    void ClearEmitters();

    // dt is seconds. Non-finite and non-positive values are ignored; very large
    // dt is clamped to avoid tunneling and spiral-of-death emitter bursts.
    void Update(float dt);

    // Queues active particles into the current WorldDrawList. ox/oy apply the
    // same camera-shake offset used by immediate-mode world draws.
    void Draw(WorldDrawList& list, float ox = 0.0f, float oy = 0.0f) const;

    void SetSeed(std::uint32_t seed);

private:
    struct Particle {
        bool active = false;
        float x = 0.0f;
        float y = 0.0f;
        float vx = 0.0f;
        float vy = 0.0f;
        float age = 0.0f;
        float life = 1.0f;
        float size0 = 0.1f;
        float size1 = 0.1f;
        Vec4 color0{1, 1, 1, 1};
        Vec4 color1{1, 1, 1, 0};
        float rotation = 0.0f;
        float angularVelocity = 0.0f;
        float gravity = 0.0f;
        float damping = 0.0f;
        bool additive = true;
    };

    struct Emitter {
        int id = 0;
        ParticleEmitterConfig config;
        float accumulator = 0.0f;
    };

    ParticleSystem();

    float Random01();
    float Range(float min, float max);
    void EnsurePool(std::size_t size);
    std::size_t AcquireSlot();
    void ReleaseSlot(std::size_t index);
    void SpawnOne(float x, float y, const ParticleBurstOptions& options);
    void EmitFromConfig(const ParticleEmitterConfig& config);

    std::vector<Particle> m_pool;
    std::vector<std::size_t> m_free;
    std::vector<Emitter> m_emitters;
    std::size_t m_cursor = 0;
    std::size_t m_active = 0;
    int m_nextEmitterId = 1;
    std::uint32_t m_rng = 0x12345678u;
};

} // namespace ge
