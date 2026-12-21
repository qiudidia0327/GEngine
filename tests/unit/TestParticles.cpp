#include "particles/ParticleSystem.h"
#include "render/WorldDrawList.h"
#include "GE_Test.h"

#include <cmath>

using namespace ge;

namespace {

ParticleBurstOptions MakeOptions(float life = 1.0f, float size = 4.0f) {
    ParticleBurstOptions o;
    o.count = 1;
    o.life = life;
    o.lifeJitter = 0.0f;
    o.size = size;
    o.endSize = size;
    o.color = {1.0f, 0.5f, 0.25f, 1.0f};
    o.endColor = {1.0f, 0.5f, 0.25f, 0.0f};
    o.speed = 0.0f;
    o.gravity = 0.0f;
    o.damping = 0.0f;
    return o;
}

} // namespace

GE_TEST(ParticleSystem, BurstAndLife) {
    ParticleSystem& ps = ParticleSystem::Get();
    ps.SetMaxParticles(64);
    ps.Clear();

    ParticleBurstOptions o = MakeOptions(0.5f);
    o.count = 10;
    GE_CHECK_EQ(ps.Burst(10.0f, 20.0f, o), 10);
    GE_CHECK_EQ(static_cast<int>(ps.ActiveCount()), 10);

    for (int i = 0; i < 3; ++i) ps.Update(0.1f);
    GE_CHECK_EQ(static_cast<int>(ps.ActiveCount()), 10);
    for (int i = 0; i < 2; ++i) ps.Update(0.1f);
    GE_CHECK_EQ(static_cast<int>(ps.ActiveCount()), 0);
}

GE_TEST(ParticleSystem, PoolRecyclesAndOverwrites) {
    ParticleSystem& ps = ParticleSystem::Get();
    ps.SetMaxParticles(4);
    ps.Clear();

    ParticleBurstOptions o = MakeOptions(10.0f);
    o.count = 8;
    GE_CHECK_EQ(ps.Burst(0.0f, 0.0f, o), 8);
    GE_CHECK_EQ(static_cast<int>(ps.ActiveCount()), 4);

    // Expiring one slot must make it available for reuse. Large frames are clamped
    // to 0.1 s, so advance through the lifetime in fixed steps.
    for (int i = 0; i < 102; ++i) ps.Update(0.1f);
    GE_CHECK_EQ(static_cast<int>(ps.ActiveCount()), 0);
    GE_CHECK_EQ(ps.Burst(1.0f, 2.0f, o), 8);
    GE_CHECK_EQ(static_cast<int>(ps.ActiveCount()), 4);
}

GE_TEST(ParticleSystem, GravityAndDamping) {
    ParticleSystem& ps = ParticleSystem::Get();
    ps.SetMaxParticles(16);
    ps.Clear();

    ParticleBurstOptions o = MakeOptions(2.0f);
    o.vx = 2.0f;
    o.vy = 0.0f;
    o.hasVelocity = true;
    o.gravity = 10.0f;
    o.damping = 1.0f;
    ps.Burst(0.0f, 0.0f, o);

    ps.Update(0.1f);
    // Gravity is applied before exponential damping. Position uses the damped
    // velocity after the gravity impulse.
    const float damp = std::exp(-0.1f);
    const float expectedX = 2.0f * damp * 0.1f;
    const float expectedY = 10.0f * 0.1f * damp * 0.1f;
    WorldDrawList::Get().Clear();
    ps.Draw(WorldDrawList::Get(), 0.0f, 0.0f);
    const auto& cmds = WorldDrawList::Get().Sprites();
    GE_CHECK_EQ(cmds.size(), 1u);
    GE_CHECK_NEAR(cmds[0].x, expectedX, 0.001f);
    GE_CHECK_NEAR(cmds[0].y, expectedY, 0.001f);
    WorldDrawList::Get().Clear();
}

GE_TEST(ParticleSystem, EmitterRate) {
    ParticleSystem& ps = ParticleSystem::Get();
    ps.SetMaxParticles(64);
    ps.Clear();

    ParticleEmitterConfig e;
    e.x = 5.0f;
    e.y = 6.0f;
    e.rate = 10.0f;
    e.life = 1.0f;
    e.size = 2.0f;
    const int id = ps.AddEmitter(e);
    GE_CHECK_GT(id, 0);

    ps.Update(0.1f);
    GE_CHECK_EQ(static_cast<int>(ps.ActiveCount()), 1);
    ps.Update(0.1f);
    GE_CHECK_EQ(static_cast<int>(ps.ActiveCount()), 2);
    GE_CHECK_TRUE(ps.RemoveEmitter(id));
    ps.Update(0.1f);
    GE_CHECK_EQ(static_cast<int>(ps.ActiveCount()), 2);
}

GE_TEST(ParticleSystem, DrawInterpolatesColorAndSize) {
    ParticleSystem& ps = ParticleSystem::Get();
    ps.SetMaxParticles(16);
    ps.Clear();
    WorldDrawList::Get().Clear();

    ParticleBurstOptions o = MakeOptions(1.0f, 10.0f);
    o.additive = false;
    o.endSize = 2.0f;
    o.color = {1.0f, 0.0f, 0.0f, 1.0f};
    o.endColor = {0.0f, 1.0f, 0.0f, 0.0f};
    ps.Burst(3.0f, 4.0f, o);
    for (int i = 0; i < 5; ++i) ps.Update(0.1f);
    ps.Draw(WorldDrawList::Get(), 0.0f, 0.0f);

    const auto& cmds = WorldDrawList::Get().Sprites();
    GE_CHECK_EQ(cmds.size(), 1u);
    GE_CHECK_NEAR(cmds[0].w, 6.0f, 0.001f);
    GE_CHECK_NEAR(cmds[0].color.x, 0.5f, 0.001f);
    GE_CHECK_NEAR(cmds[0].color.y, 0.5f, 0.001f);
    GE_CHECK_NEAR(cmds[0].color.w, 0.5f, 0.001f);
    GE_CHECK_FALSE(cmds[0].additive);

    WorldDrawList::Get().Clear();
}

GE_TEST(ParticleSystem, AdditiveFlagAndInvalidInput) {
    ParticleSystem& ps = ParticleSystem::Get();
    ps.SetMaxParticles(16);
    ps.Clear();

    ParticleBurstOptions o = MakeOptions();
    o.additive = true;
    GE_CHECK_EQ(ps.Burst(std::nanf(""), 0.0f, o), 0);
    GE_CHECK_EQ(ps.Burst(0.0f, std::nanf(""), o), 0);
    GE_CHECK_EQ(static_cast<int>(ps.ActiveCount()), 0);

    GE_CHECK_EQ(ps.Burst(1.0f, 2.0f, o), 1);
    ps.Update(std::nanf(""));
    GE_CHECK_EQ(static_cast<int>(ps.ActiveCount()), 1);

    WorldDrawList::Get().Clear();
    ps.Draw(WorldDrawList::Get(), 0.0f, 0.0f);
    GE_CHECK_TRUE(WorldDrawList::Get().Sprites().front().additive);
    WorldDrawList::Get().Clear();
}
