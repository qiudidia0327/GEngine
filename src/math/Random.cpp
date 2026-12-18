#include "math/Random.h"

#include "platform/Time.h"

#include <cmath>

namespace ge {

namespace {
uint64_t SplitMix64(uint64_t& x) {
    uint64_t z = (x += 0x9E3779B97F4A7C15ull);
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
    return z ^ (z >> 31);
}
} // namespace

Random::Random(uint64_t seed) { Seed(seed); }

void Random::Seed(uint64_t seed) {
    uint64_t x = seed;
    m_state = 0;
    m_inc = (SplitMix64(x) << 1u) | 1u;
    NextU32();
    m_state += SplitMix64(x);
    NextU32();
}

uint32_t Random::NextU32() {
    const uint64_t oldState = m_state;
    m_state = oldState * 6364136223846793005ull + m_inc;
    const uint32_t xorshifted = static_cast<uint32_t>(((oldState >> 18u) ^ oldState) >> 27u);
    const uint32_t rot = static_cast<uint32_t>(oldState >> 59u);
    return (xorshifted >> rot) | (xorshifted << ((~rot + 1u) & 31u));
}

uint64_t Random::NextU64() {
    const uint64_t hi = static_cast<uint64_t>(NextU32());
    const uint64_t lo = static_cast<uint64_t>(NextU32());
    return (hi << 32) | lo;
}

float Random::NextFloat() {
    // 24 random bits -> [0, 1)
    return static_cast<float>(NextU32() >> 8) * (1.0f / 16777216.0f);
}

float Random::Range(float minValue, float maxValue) {
    return minValue + (maxValue - minValue) * NextFloat();
}

int Random::RangeInt(int minValue, int maxValue) {
    if (maxValue <= minValue) return minValue;
    const uint64_t span = static_cast<uint64_t>(static_cast<int64_t>(maxValue) - minValue) + 1ull;
    return minValue + static_cast<int>(NextU64() % span);
}

bool Random::Chance(float probability) { return NextFloat() < probability; }

Vec2 Random::InsideUnitCircle() {
    const float angle = NextFloat() * kTwoPi;
    const float radius = std::sqrt(NextFloat());
    return {std::cos(angle) * radius, std::sin(angle) * radius};
}

namespace rng {
Random& Global() {
    static Random instance(static_cast<uint64_t>(Time::NowMicros()) ^ 0x9E3779B97F4A7C15ull);
    return instance;
}
} // namespace rng

} // namespace ge
