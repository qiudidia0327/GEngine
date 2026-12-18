#include "GE_Test.h"

#include "platform/Time.h"

using namespace ge;

GE_TEST(time, static_clocks_advance) {
    const int64_t t0 = Time::NowMillis();
    const double s0 = Time::NowSeconds();
    Time::SleepMillis(12);
    const int64_t t1 = Time::NowMillis();
    const double s1 = Time::NowSeconds();
    GE_CHECK(t1 - t0 >= 5);
    GE_CHECK(s1 - s0 >= 0.005);
    GE_CHECK(Time::WallMillis() > 1500000000000LL); // after 2017
    const std::string ts = Time::NowLocalTimestamp(true);
    GE_CHECK_EQ(static_cast<int>(ts.size()), 23); // YYYY-MM-DD HH:MM:SS.mmm
    const std::string stamp = Time::NowFileStamp();
    GE_CHECK_EQ(static_cast<int>(stamp.size()), 15); // YYYYMMDD_HHMMSS
}

GE_TEST(time, step_fixed_and_scale) {
    Time t;
    t.SetFixedDelta(0.02f);
    t.SetTimeScale(1.0f);
    t.StepFixed(1.0f / 60.0f);
    GE_CHECK_NEAR(t.DeltaTime(), 1.0f / 60.0f, 1e-5f);
    GE_CHECK_NEAR(t.UnscaledDelta(), 1.0f / 60.0f, 1e-5f);
    GE_CHECK_EQ(static_cast<int>(t.FrameCount()), 1);
    GE_CHECK_NEAR(t.FPS(), 60.0f, 0.01f);

    t.SetTimeScale(0.5f);
    t.StepFixed(0.1f);
    GE_CHECK_NEAR(t.DeltaTime(), 0.05f, 1e-5f);
    GE_CHECK_NEAR(t.UnscaledDelta(), 0.1f, 1e-5f);
    GE_CHECK_NEAR(t.Elapsed(), 1.0f / 60.0f + 0.1f, 1e-4f);
    GE_CHECK_EQ(static_cast<int>(t.FrameCount()), 2);
    GE_CHECK_NEAR(t.FixedDelta(), 0.02f, 1e-6f);
}

GE_TEST(time, real_tick) {
    Time t;
    Time::SleepMillis(30);
    t.Tick();
    GE_CHECK(t.DeltaTime() > 0.008f);
    GE_CHECK(t.DeltaTime() <= 0.25f);
    GE_CHECK_EQ(static_cast<int>(t.FrameCount()), 1);
    GE_CHECK(t.Elapsed() > 0.0);
}
