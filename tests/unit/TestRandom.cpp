#include "GE_Test.h"

#include "math/Random.h"

using namespace ge;

GE_TEST(random, deterministic_same_seed) {
    Random a(12345);
    Random b(12345);
    for (int i = 0; i < 100; ++i) {
        GE_CHECK_EQ(a.NextU32(), b.NextU32());
    }
    Random c(54321);
    GE_CHECK(a.NextU32() != c.NextU32());
}

GE_TEST(random, ranges_and_bounds) {
    Random r(777);
    for (int i = 0; i < 1000; ++i) {
        const float f = r.NextFloat();
        GE_CHECK(f >= 0.0f && f < 1.0f);
        const float rr = r.Range(-5.0f, 5.0f);
        GE_CHECK(rr >= -5.0f && rr <= 5.0f);
        const int ri = r.RangeInt(3, 10);
        GE_CHECK(ri >= 3 && ri <= 10);
    }
    const Vec2 c = r.InsideUnitCircle();
    GE_CHECK(c.Length() <= 1.0001f);
    GE_CHECK_EQ(r.RangeInt(42, 42), 42);
}

GE_TEST(random, distribution_sanity) {
    Random r(2024);
    int hits[6] = {0, 0, 0, 0, 0, 0};
    const int N = 6000;
    for (int i = 0; i < N; ++i) {
        const int v = r.RangeInt(0, 5);
        GE_CHECK(v >= 0 && v <= 5);
        ++hits[v];
    }
    // Each bucket should get ~1000 (allow wide 800..1200 for PCG).
    for (int i = 0; i < 6; ++i) {
        GE_CHECK(hits[i] > 800 && hits[i] < 1200);
    }
    int trueCount = 0;
    for (int i = 0; i < 1000; ++i) {
        if (r.Chance(0.5f)) ++trueCount;
    }
    GE_CHECK(trueCount > 420 && trueCount < 580);
}
