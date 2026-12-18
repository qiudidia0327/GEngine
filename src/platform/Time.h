#pragma once

#include <cstdint>
#include <string>

namespace ge {

// Monotonic clock + per-frame timing state.
class Time {
public:
    Time();

    // ---- static helpers ----
    static double NowSeconds();      // monotonic (steady_clock)
    static int64_t NowMillis();      // monotonic milliseconds
    static uint64_t NowMicros();     // monotonic microseconds
    static int64_t WallMillis();     // wall clock (unix epoch ms)
    // Local time formatted as "YYYY-MM-DD HH:MM:SS.mmm" (for logs / crash filenames).
    static std::string NowLocalTimestamp(bool withMillis = true);
    // Compact stamp for filenames: "YYYYMMDD_HHMMSS".
    static std::string NowFileStamp();
    static void SleepMillis(int ms);

    // ---- frame timing ----
    // Advance one frame using the real clock (clamped for huge hitches).
    void Tick();
    // Advance one frame by an explicit delta (deterministic headless stepping).
    void StepFixed(float dt);

    float DeltaTime() const { return m_delta; }        // scaled
    float UnscaledDelta() const { return m_unscaled; }
    double Elapsed() const { return m_elapsed; }
    uint64_t FrameCount() const { return m_frame; }
    float FPS() const { return m_fps; }
    double FrameMs() const { return m_frameMs; }

    void SetFixedDelta(float dt) { m_fixedDelta = dt; }
    float FixedDelta() const { return m_fixedDelta; }
    void SetTimeScale(float scale) { m_timeScale = scale; }
    float TimeScale() const { return m_timeScale; }

private:
    float m_delta = 0.0f;
    float m_unscaled = 0.0f;
    double m_elapsed = 0.0;
    uint64_t m_frame = 0;
    double m_lastTick = 0.0;
    double m_frameMs = 0.0;
    float m_fps = 0.0f;
    float m_fixedDelta = 1.0f / 50.0f;
    float m_timeScale = 1.0f;
};

} // namespace ge
