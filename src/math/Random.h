#pragma once

#include "math/Math.h"

#include <cstdint>

namespace ge {

// Deterministic PCG32-based random generator.
class Random {
public:
    explicit Random(uint64_t seed = 0xC0FFEE1234567890ull);
    void Seed(uint64_t seed);

    uint32_t NextU32();
    uint64_t NextU64();
    // Uniform float in [0, 1).
    float NextFloat();
    // Uniform float in [min, max).
    float Range(float minValue, float maxValue);
    // Uniform int in [minValue, maxValue] (inclusive).
    int RangeInt(int minValue, int maxValue);
    bool Chance(float probability);
    Vec2 InsideUnitCircle();

    uint64_t State() const { return m_state; }

private:
    uint64_t m_state = 0;
    uint64_t m_inc = 1;
};

// Global convenience RNG (auto-seeded from clock).
namespace rng {
Random& Global();
} // namespace rng

} // namespace ge
