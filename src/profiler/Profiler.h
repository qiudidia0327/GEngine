#pragma once

// GEngine 4.2.0 lightweight thread-aware profiler (ge_core).
//
// Design goals:
//  * Disabled fast path: GE_PROFILE_SCOPE expands to a ScopedTimer whose constructor only
//    performs one relaxed atomic load + branch (no clock call, no allocation).
//  * Enabled path: per-thread lock-free ring buffers (each worker thread owns its buffer),
//    events are stamped with steady_clock microseconds, depth and internal thread id.
//  * Outputs Chrome Trace JSON (chrome://tracing / Perfetto) and an aggregated Summary JSON.
//  * Auto export driven by GE_PROFILE / GE_PROFILE_TRACE / GE_PROFILE_FRAMES environment vars.
//
// The profiler is intentionally independent of Dear ImGui / nlohmann so it can live in ge_core
// and be used from headless benchmarks and unit tests.

#include <atomic>
#include <cstdint>
#include <deque>
#include <memory>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>

namespace ge {

// One recorded scope / instant event. String pointers are non-owning: macro events point at
// string literals, dynamic (Lua) names are interned in the Profiler string pool.
struct ProfileEvent {
    const char* name = "";
    const char* cat = "default";
    const char* file = "";
    const char* threadName = "main";
    uint32_t tid = 0;        // internal thread index (0 = main)
    int line = 0;
    int depth = 0;           // nesting depth on the recording thread (0 = outermost)
    int parentDepth = -1;    // parent depth (-1 = root)
    uint32_t frameIndex = 0;
    uint64_t startUs = 0;    // steady_clock microseconds since process epoch
    uint64_t durUs = 0;     // duration in microseconds (0 for instant events)
};

struct ProfileThreadInfo {
    uint32_t tid = 0;
    std::string name;
    size_t eventCount = 0;
    uint64_t dropped = 0;
};

struct ProfileFrameStat {
    uint32_t frameIndex = 0;
    uint64_t durUs = 0;
};

struct ProfileHotspot {
    std::string name;
    std::string cat;
    std::string file;
    int line = 0;
    uint64_t count = 0;
    uint64_t totalUs = 0;
    uint64_t maxUs = 0;
    uint64_t selfUs = 0;
    double pct = 0.0; // share of total recorded scope time, percent
};

class Profiler {
public:
    struct ThreadBuffer; // defined in Profiler.cpp (per-thread ring buffer)

    static Profiler& Get();
    ~Profiler();

    // ---- frame lifecycle (called by Application main loop) ----
    void BeginFrame();
    void EndFrame();
    uint32_t FrameIndex() const { return m_frameIndex.load(std::memory_order_relaxed); }
    double LastFrameMs() const;
    double Fps() const;

    // ---- enable / disable ----
    bool IsEnabled() const { return m_enabled.load(std::memory_order_relaxed); }
    void SetEnabled(bool enabled);
    // Runtime default used by Reset(); the constructor seeds it from GE_PROFILE.
    void SetEnabledDefault(bool enabled);
    bool DefaultEnabled() const { return m_defaultEnabled; }
    // Clears all buffers and frame stats; capacity 0 keeps the current per-thread ring size.
    void Reset(size_t perThreadCapacity = 0);

    // ---- threads ----
    // Names the current thread (e.g. "main", "resource-loader"). Safe to call repeatedly.
    void RegisterThread(const std::string& name);
    std::vector<ProfileThreadInfo> Threads() const;

    // ---- recording ----
    // Enters a scope: returns the start timestamp and the thread-local depth.
    uint64_t BeginScope(const char* name, const char* cat, const char* file, int line,
                         int& depthOut);
    void EndScope(const char* name, const char* cat, const char* file, int line,
                  uint64_t startUs, int depth);
    // Generic event record (used by the Lua line hook). Dynamic strings are interned.
    void RecordEvent(const ProfileEvent& event);
    void RecordLuaEvent(const std::string& name, const std::string& file, int line);

    // ---- export ----
    bool ExportChromeTrace(const std::string& path) const;
    bool ExportSummaryJson(const std::string& path) const;
    // Writes both files to the configured/default logs directory. Returns true if both wrote.
    bool ExportAllDefault();
    // Called on Application shutdown: exports once when auto-export is armed and not yet done.
    void ExportOnExit();

    // Auto-export configuration (env vars are read once in the constructor).
    void SetAutoExport(bool armed, const std::string& tracePath = "", int frameThreshold = 0,
                       const std::string& summaryPath = "");
    bool AutoExportArmed() const { return m_autoExport; }
    bool AutoExported() const { return m_autoExported.load(std::memory_order_relaxed); }
    int FrameThreshold() const { return m_frameThreshold; }
    std::string DefaultTracePath() const;
    std::string DefaultSummaryPath() const;

    // ---- panel / tooling access ----
    std::vector<ProfileEvent> SnapshotEvents() const;
    std::vector<ProfileHotspot> BuildHotspots(size_t topN = 50) const;
    std::vector<ProfileFrameStat> RecentFrames(size_t maxCount) const;
    uint64_t TotalEventCount() const;

    // ---- helpers ----
    static uint64_t NowUs();
    static bool ReadFileText(const std::string& path, std::string& out);
    static bool LoadTrace(const std::string& path, std::string& outJson);
    static bool LoadSummary(const std::string& path, std::string& outJson);

private:
    Profiler();
    Profiler(const Profiler&) = delete;
    Profiler& operator=(const Profiler&) = delete;

    ThreadBuffer* CurrentThreadBuffer(); // slow path: create/register the current thread
    ThreadBuffer* GetThreadBufferForCurrent() const;
    const char* InternString(const std::string& s);
    void ExportAutoIfThresholdReached();
    bool WriteJsonFile(const std::string& path, const std::string& content) const;

    std::atomic<bool> m_enabled{false};
    bool m_defaultEnabled = false;
    std::atomic<uint32_t> m_frameIndex{0};
    std::atomic<uint64_t> m_lastFrameUs{0};
    std::atomic<uint64_t> m_frameCount{0};
    uint64_t m_frameStartUs = 0; // main-thread only frame start timestamp

    // Per-thread ring buffers. The registry mutex is only taken on thread registration /
    // export / snapshot; the hot record path uses a thread_local cached pointer.
    mutable std::mutex m_registryMutex;
    std::unordered_map<uint32_t, ThreadBuffer*> m_threads; // owned; deleted in ~Profiler
    uint32_t m_nextTid = 0;

    // String pool for dynamic (Lua) event names; pointers stay valid until process exit.
    mutable std::mutex m_stringMutex;
    std::deque<std::string> m_stringPool;

    // Frame duration ring (main thread only, but guarded for safety).
    mutable std::mutex m_frameMutex;
    std::vector<ProfileFrameStat> m_frameRing;
    size_t m_frameRingCapacity = 256;

    // Auto export.
    bool m_autoExport = false;
    std::string m_tracePath;
    std::string m_summaryPath;
    int m_frameThreshold = 120;
    std::atomic<bool> m_autoExported{false};

    size_t m_perThreadCapacity = 1u << 15; // 32768 events per thread ring
};

// RAII scope timer. Constructed by GE_PROFILE_SCOPE* macros; when the profiler is disabled
// the constructor only performs one atomic load and never touches the clock.
class ScopedTimer {
public:
    ScopedTimer(const char* name, const char* cat, const char* file, int line);
    ~ScopedTimer();
    ScopedTimer(const ScopedTimer&) = delete;
    ScopedTimer& operator=(const ScopedTimer&) = delete;

private:
    const char* m_name = nullptr;
    const char* m_cat = nullptr;
    const char* m_file = nullptr;
    int m_line = 0;
    int m_depth = -1;
    uint64_t m_startUs = 0;
    bool m_active = false;
};

} // namespace ge

// ---- convenience macros ----------------------------------------------------
#define GE_PROFILE_CONCAT_IMPL(a, b) a##b
#define GE_PROFILE_CONCAT(a, b) GE_PROFILE_CONCAT_IMPL(a, b)

// Records a named scope with category "default".
#define GE_PROFILE_SCOPE(name)                                                                 \
    ::ge::ScopedTimer GE_PROFILE_CONCAT(ge_prof_scope_, __LINE__)(name, "default", __FILE__, \
                                                                  __LINE__)

// Records a named scope with an explicit category (e.g. "render", "lua", "audio").
#define GE_PROFILE_SCOPE_CAT(name, category)                                                   \
    ::ge::ScopedTimer GE_PROFILE_CONCAT(ge_prof_scope_cat_, __LINE__)(name, category, __FILE__, \
                                                                      __LINE__)

// Records the current function (name + file + line).
#define GE_PROFILE_FUNCTION()                                                                  \
    ::ge::ScopedTimer GE_PROFILE_CONCAT(ge_prof_func_, __LINE__)(__FUNCTION__, "function",     \
                                                                 __FILE__, __LINE__)
