#include "particles/ParticleSystem.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>

namespace ge {

namespace {

float Clamp01(float v) {
    return std::max(0.0f, std::min(1.0f, v));
}

bool Finite(float v) {
    return std::isfinite(v);
}

} // namespace

ParticleSystem& ParticleSystem::Get() {
    static ParticleSystem instance;
    return instance;
}

ParticleSystem::ParticleSystem() {
    std::size_t maxParticles = 8192;
    if (const char* env = std::getenv("GE_PARTICLES_MAX")) {
        const long parsed = std::strtol(env, nullptr, 10);
        if (parsed > 0) {
            maxParticles = static_cast<std::size_t>(parsed);
        }
    }
    EnsurePool(maxParticles);
}

void ParticleSystem::SetSeed(std::uint32_t seed) {
    m_rng = seed == 0 ? 1u : seed;
}

float ParticleSystem::Random01() {
    // xorshift32: deterministic, allocation-free and fast enough for bursts.
    std::uint32_t x = m_rng;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    m_rng = x == 0 ? 1u : x;
    return static_cast<float>(x) / 4294967295.0f;
}

float ParticleSystem::Range(float min, float max) {
    if (max < min) std::swap(min, max);
    return min + (max - min) * Random01();
}

void ParticleSystem::EnsurePool(std::size_t size) {
    if (size == 0) size = 1;
    if (size == m_pool.size()) return;

    const std::size_t oldActive = m_active;
    m_pool.resize(size);
    m_free.clear();
    m_active = 0;
    for (std::size_t i = 0; i < size; ++i) {
        if (m_pool[i].active) {
            ++m_active;
        } else {
            m_free.push_back(i);
        }
    }
    // Shrinking can discard active particles; the count is rebuilt from the pool.
    (void)oldActive;
    m_cursor = 0;
}

void ParticleSystem::SetMaxParticles(std::size_t max) {
    EnsurePool(max);
}

void ParticleSystem::Clear() {
    for (std::size_t i = 0; i < m_pool.size(); ++i) {
        if (m_pool[i].active) {
            m_pool[i].active = false;
            m_free.push_back(i);
        }
    }
    m_active = 0;
    m_emitters.clear();
}

std::size_t ParticleSystem::AcquireSlot() {
    if (!m_free.empty()) {
        const std::size_t index = m_free.back();
        m_free.pop_back();
        return index;
    }
    // Pool is full: recycle the oldest round-robin slot instead of growing or
    // dropping the whole burst.
    const std::size_t index = m_cursor;
    m_cursor = (m_cursor + 1) % m_pool.size();
    return index;
}

void ParticleSystem::ReleaseSlot(std::size_t index) {
    if (index >= m_pool.size() || !m_pool[index].active) return;
    m_pool[index].active = false;
    --m_active;
    m_free.push_back(index);
}

void ParticleSystem::SpawnOne(float x, float y, const ParticleBurstOptions& options) {
    const std::size_t index = AcquireSlot();
    Particle& p = m_pool[index];
    const bool wasActive = p.active;

    p.active = true;
    p.age = 0.0f;
    p.life = std::max(0.001f, options.life + Range(-options.lifeJitter, options.lifeJitter));
    p.size0 = std::max(0.0f, options.size);
    p.size1 = options.endSize < 0.0f ? p.size0 : std::max(0.0f, options.endSize);
    p.color0 = {Clamp01(options.color.x), Clamp01(options.color.y), Clamp01(options.color.z),
                 Clamp01(options.color.w)};
    if (options.endColor.w < 0.0f) {
        p.color1 = {p.color0.x, p.color0.y, p.color0.z, 0.0f};
    } else {
        p.color1 = {Clamp01(options.endColor.x), Clamp01(options.endColor.y),
                    Clamp01(options.endColor.z), Clamp01(options.endColor.w)};
    }
    p.rotation = 0.0f;
    p.angularVelocity = options.angularVelocity;
    p.gravity = options.gravity;
    p.damping = std::max(0.0f, options.damping);
    p.additive = options.additive;

    float px = x;
    float py = y;
    float vx = options.vx;
    float vy = options.vy;

    if (options.shape == ParticleShape::Rect) {
        px += Range(-options.width * 0.5f, options.width * 0.5f);
        py += Range(-options.height * 0.5f, options.height * 0.5f);
    } else if (options.shape == ParticleShape::Ring && options.radius > 0.0f) {
        const float a = Range(0.0f, 6.28318530718f);
        const float r = options.radius * Range(0.82f, 1.0f);
        px += std::cos(a) * r;
        py += std::sin(a) * r;
        if (!options.hasVelocity) {
            vx = std::cos(a) * options.speed;
            vy = std::sin(a) * options.speed;
        }
    }

    if (!options.hasVelocity) {
        const float a = options.angle + Range(-options.spread * 0.5f, options.spread * 0.5f);
        const float speed = std::max(0.0f, options.speed +
                                                   Range(-options.speedJitter, options.speedJitter));
        vx = std::cos(a) * speed;
        vy = std::sin(a) * speed;
    }

    p.x = Finite(px) ? px : x;
    p.y = Finite(py) ? py : y;
    p.vx = Finite(vx) ? vx : 0.0f;
    p.vy = Finite(vy) ? vy : 0.0f;

    if (!wasActive) ++m_active;
}

int ParticleSystem::Burst(float x, float y, const ParticleBurstOptions& options) {
    if (!Finite(x) || !Finite(y) || options.count <= 0) return 0;
    const int count = std::min(options.count, 100000);
    for (int i = 0; i < count; ++i) {
        SpawnOne(x, y, options);
    }
    return count;
}

int ParticleSystem::AddEmitter(const ParticleEmitterConfig& config) {
    Emitter emitter;
    emitter.id = m_nextEmitterId++;
    emitter.config = config;
    m_emitters.push_back(emitter);
    return emitter.id;
}

bool ParticleSystem::RemoveEmitter(int emitterId) {
    for (auto it = m_emitters.begin(); it != m_emitters.end(); ++it) {
        if (it->id == emitterId) {
            m_emitters.erase(it);
            return true;
        }
    }
    return false;
}

void ParticleSystem::ClearEmitters() {
    m_emitters.clear();
}

void ParticleSystem::EmitFromConfig(const ParticleEmitterConfig& config) {
    ParticleBurstOptions options;
    options.count = 1;
    options.speed = config.speed;
    options.speedJitter = config.speedJitter;
    options.angle = config.angle;
    options.spread = config.spread;
    options.life = config.life;
    options.lifeJitter = config.lifeJitter;
    options.hasVelocity = config.hasVelocity;
    options.vx = config.vx;
    options.vy = config.vy;
    options.size = config.size;
    options.endSize = config.endSize;
    options.color = config.color;
    options.endColor = config.endColor;
    options.gravity = config.gravity;
    options.damping = config.damping;
    options.angularVelocity = config.angularVelocity;
    options.additive = config.additive;
    options.shape = config.shape;
    options.width = config.width;
    options.height = config.height;
    options.radius = config.radius;
    SpawnOne(config.x, config.y, options);
}

void ParticleSystem::Update(float dt) {
    if (!Finite(dt) || dt <= 0.0f) return;
    dt = std::min(dt, 0.1f);

    for (Emitter& emitter : m_emitters) {
        if (emitter.config.rate <= 0.0f) continue;
        emitter.accumulator += dt * emitter.config.rate;
        int count = static_cast<int>(std::floor(emitter.accumulator));
        if (count <= 0) continue;
        emitter.accumulator -= static_cast<float>(count);
        // Prevent a stalled frame from generating an unbounded number of particles.
        count = std::min(count, 2048);
        for (int i = 0; i < count; ++i) {
            EmitFromConfig(emitter.config);
        }
    }

    for (std::size_t i = 0; i < m_pool.size(); ++i) {
        Particle& p = m_pool[i];
        if (!p.active) continue;

        p.age += dt;
        if (p.age >= p.life) {
            ReleaseSlot(i);
            continue;
        }

        p.vy += p.gravity * dt;
        const float damp = std::exp(-p.damping * dt);
        p.vx *= damp;
        p.vy *= damp;
        p.x += p.vx * dt;
        p.y += p.vy * dt;
        p.rotation += p.angularVelocity * dt;

        if (!Finite(p.x) || !Finite(p.y) || !Finite(p.vx) || !Finite(p.vy)) {
            ReleaseSlot(i);
        }
    }
}

void ParticleSystem::Draw(WorldDrawList& list, float ox, float oy) const {
    for (const Particle& p : m_pool) {
        if (!p.active || p.life <= 0.0f) continue;
        const float t = std::max(0.0f, std::min(1.0f, p.age / p.life));
        const float size = p.size0 + (p.size1 - p.size0) * t;
        if (size <= 0.0001f) continue;
        const float alpha = p.color0.w + (p.color1.w - p.color0.w) * t;
        if (alpha <= 0.001f) continue;
        const Vec4 color{p.color0.x + (p.color1.x - p.color0.x) * t,
                         p.color0.y + (p.color1.y - p.color0.y) * t,
                         p.color0.z + (p.color1.z - p.color0.z) * t, alpha};
        list.DrawParticle(p.x + ox, p.y + oy, size, size, p.rotation, color, p.additive);
    }
}

} // namespace ge
