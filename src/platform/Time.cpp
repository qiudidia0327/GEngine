#include "platform/Time.h"

#include <chrono>
#include <cstdio>
#include <ctime>
#include <thread>

namespace ge {

Time::Time() : m_lastTick(NowSeconds()) {}

double Time::NowSeconds() {
    using namespace std::chrono;
    return static_cast<double>(duration_cast<nanoseconds>(steady_clock::now().time_since_epoch()).count()) / 1e9;
}

int64_t Time::NowMillis() {
    using namespace std::chrono;
    return duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count();
}

uint64_t Time::NowMicros() {
    using namespace std::chrono;
    return static_cast<uint64_t>(duration_cast<microseconds>(steady_clock::now().time_since_epoch()).count());
}

int64_t Time::WallMillis() {
    using namespace std::chrono;
    return duration_cast<milliseconds>(system_clock::now().time_since_epoch()).count();
}

std::string Time::NowLocalTimestamp(bool withMillis) {
    using namespace std::chrono;
    const auto now = system_clock::now();
    const auto ms = duration_cast<milliseconds>(now.time_since_epoch()) % 1000;
    const std::time_t tt = system_clock::to_time_t(now);
    std::tm tmLocal{};
#if defined(_WIN32)
    localtime_s(&tmLocal, &tt);
#else
    localtime_r(&tt, &tmLocal);
#endif
    char buf[64];
    if (withMillis) {
        std::snprintf(buf, sizeof(buf), "%04d-%02d-%02d %02d:%02d:%02d.%03d",
                      tmLocal.tm_year + 1900, tmLocal.tm_mon + 1, tmLocal.tm_mday,
                      tmLocal.tm_hour, tmLocal.tm_min, tmLocal.tm_sec,
                      static_cast<int>(ms.count()));
    } else {
        std::snprintf(buf, sizeof(buf), "%04d-%02d-%02d %02d:%02d:%02d",
                      tmLocal.tm_year + 1900, tmLocal.tm_mon + 1, tmLocal.tm_mday,
                      tmLocal.tm_hour, tmLocal.tm_min, tmLocal.tm_sec);
    }
    return buf;
}

std::string Time::NowFileStamp() {
    using namespace std::chrono;
    const auto now = system_clock::now();
    const std::time_t tt = system_clock::to_time_t(now);
    std::tm tmLocal{};
#if defined(_WIN32)
    localtime_s(&tmLocal, &tt);
#else
    localtime_r(&tt, &tmLocal);
#endif
    char buf[32];
    std::snprintf(buf, sizeof(buf), "%04d%02d%02d_%02d%02d%02d",
                  tmLocal.tm_year + 1900, tmLocal.tm_mon + 1, tmLocal.tm_mday,
                  tmLocal.tm_hour, tmLocal.tm_min, tmLocal.tm_sec);
    return buf;
}

void Time::SleepMillis(int ms) {
    if (ms <= 0) return;
    std::this_thread::sleep_for(std::chrono::milliseconds(ms));
}

void Time::Tick() {
    const double now = NowSeconds();
    double raw = now - m_lastTick;
    m_lastTick = now;
    // Clamp giant hitches (breakpoints, window drag) to 0.25s.
    if (raw < 0.0) raw = 0.0;
    if (raw > 0.25) raw = 0.25;
    m_unscaled = static_cast<float>(raw);
    m_delta = m_unscaled * m_timeScale;
    m_elapsed += raw;
    ++m_frame;
    m_frameMs = raw * 1000.0;
    if (raw > 1e-6) {
        const float inst = static_cast<float>(1.0 / raw);
        m_fps = (m_fps <= 0.0f) ? inst : (m_fps * 0.9f + inst * 0.1f);
    }
}

void Time::StepFixed(float dt) {
    if (dt < 0.0f) dt = 0.0f;
    m_unscaled = dt;
    m_delta = dt * m_timeScale;
    m_elapsed += dt;
    ++m_frame;
    m_frameMs = dt * 1000.0;
    m_fps = (dt > 1e-6f) ? (1.0f / dt) : 0.0f;
    m_lastTick = NowSeconds();
}

} // namespace ge
