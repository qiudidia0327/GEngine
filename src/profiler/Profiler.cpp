#include "profiler/Profiler.h"

#include "platform/FileSystem.h"
#include "platform/Paths.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <deque>
#include <mutex>
#include <sstream>
#include <thread>
#include <unordered_map>

namespace ge {

// Per-thread ring buffer. Each recording thread owns one instance; the hot path only takes
// the thread_local cached pointer and never locks.
struct Profiler::ThreadBuffer {
    uint32_t tid = 0;
    std::string name;
    std::vector<ProfileEvent> events;
    size_t head = 0;
    size_t capacity = 1u << 15;
    uint64_t dropped = 0;

    void Push(const ProfileEvent& e) {
        if (capacity == 0) capacity = 1u << 15;
        if (events.size() < capacity) {
            events.push_back(e);
        } else {
            events[head] = e;
            head = (head + 1) % capacity;
            ++dropped;
        }
    }

    // Iterates events in chronological order (ring wrap aware).
    template <typename Fn>
    void ForEachChronological(Fn&& fn) const {
        if (events.size() < capacity || head == 0) {
            for (const auto& e : events) fn(e);
            return;
        }
        for (size_t i = head; i < events.size(); ++i) fn(events[i]);
        for (size_t i = 0; i < head; ++i) fn(events[i]);
    }

    size_t EventCount() const { return events.size(); }
};

namespace {

using Clock = std::chrono::steady_clock;

thread_local Profiler::ThreadBuffer* tls_buffer = nullptr;
thread_local int tls_depth = 0;

std::string JsonEscape(const std::string& s) {
    std::string out;
    out.reserve(s.size() + 8);
    for (char c : s) {
        switch (c) {
            case '"': out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\b': out += "\\b"; break;
            case '\f': out += "\\f"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default:
                if (static_cast<unsigned char>(c) < 0x20) {
                    char buf[8];
                    std::snprintf(buf, sizeof(buf), "\\u%04x", static_cast<unsigned char>(c));
                    out += buf;
                } else {
                    out += c;
                }
                break;
        }
    }
    return out;
}

std::string FormatMs(uint64_t us) {
    char buf[32];
    std::snprintf(buf, sizeof(buf), "%.3f", us / 1000.0);
    return buf;
}

} // namespace

Profiler& Profiler::Get() {
    static Profiler instance;
    return instance;
}

Profiler::~Profiler() {
    std::lock_guard<std::mutex> lk(m_registryMutex);
    for (auto& kv : m_threads) delete kv.second;
    m_threads.clear();
}

Profiler::Profiler() {
    const char* envProf = std::getenv("GE_PROFILE");
    const bool envOn = envProf != nullptr &&
                       (std::strcmp(envProf, "1") == 0 || std::strcmp(envProf, "true") == 0 ||
                        std::strcmp(envProf, "TRUE") == 0 || std::strcmp(envProf, "on") == 0 ||
                        std::strcmp(envProf, "ON") == 0);
    const char* envTrace = std::getenv("GE_PROFILE_TRACE");
    const bool traceArmed = envTrace != nullptr && envTrace[0] != '\0';
    const char* envFrames = std::getenv("GE_PROFILE_FRAMES");
    if (envFrames != nullptr) {
        const int v = std::atoi(envFrames);
        if (v > 0) m_frameThreshold = v;
    }
    m_defaultEnabled = envOn || traceArmed;
    m_enabled.store(m_defaultEnabled, std::memory_order_relaxed);
    m_autoExport = envOn || traceArmed;
    if (traceArmed) m_tracePath = envTrace;
}

uint64_t Profiler::NowUs() {
    return static_cast<uint64_t>(
        std::chrono::duration_cast<std::chrono::microseconds>(Clock::now().time_since_epoch())
            .count());
}

void Profiler::SetEnabled(bool enabled) {
    m_enabled.store(enabled, std::memory_order_relaxed);
}

void Profiler::SetEnabledDefault(bool enabled) {
    m_defaultEnabled = enabled;
}

void Profiler::Reset(size_t perThreadCapacity) {
    if (perThreadCapacity > 0) m_perThreadCapacity = perThreadCapacity;
    {
        std::lock_guard<std::mutex> lk(m_registryMutex);
        for (auto& kv : m_threads) {
            ThreadBuffer& tb = *kv.second;
            tb.events.clear();
            tb.head = 0;
            tb.dropped = 0;
            tb.capacity = m_perThreadCapacity;
        }
    }
    {
        std::lock_guard<std::mutex> lk(m_frameMutex);
        m_frameRing.clear();
    }
    m_frameIndex.store(0, std::memory_order_relaxed);
    m_lastFrameUs.store(0, std::memory_order_relaxed);
    m_frameCount.store(0, std::memory_order_relaxed);
    m_autoExported.store(false, std::memory_order_relaxed);
    tls_depth = 0;
}

Profiler::ThreadBuffer* Profiler::CurrentThreadBuffer() {
    if (tls_buffer != nullptr) return tls_buffer;
    std::lock_guard<std::mutex> lk(m_registryMutex);
    if (tls_buffer != nullptr) return tls_buffer; // another thread may have set it
    const uint32_t tid = m_nextTid++;
    auto* tb = new ThreadBuffer();
    tb->tid = tid;
    tb->name = "thread-" + std::to_string(tid);
    tb->capacity = m_perThreadCapacity;
    m_threads.emplace(tid, tb);
    tls_buffer = tb;
    return tb;
}

Profiler::ThreadBuffer* Profiler::GetThreadBufferForCurrent() const { return tls_buffer; }

void Profiler::RegisterThread(const std::string& name) {
    ThreadBuffer* tb = CurrentThreadBuffer();
    std::lock_guard<std::mutex> lk(m_registryMutex);
    tb->name = name;
}

std::vector<ProfileThreadInfo> Profiler::Threads() const {
    std::lock_guard<std::mutex> lk(m_registryMutex);
    std::vector<ProfileThreadInfo> out;
    out.reserve(m_threads.size());
    for (const auto& kv : m_threads) {
        const ThreadBuffer& tb = *kv.second;
        out.push_back({tb.tid, tb.name, tb.EventCount(), tb.dropped});
    }
    std::sort(out.begin(), out.end(),
              [](const ProfileThreadInfo& a, const ProfileThreadInfo& b) { return a.tid < b.tid; });
    return out;
}

const char* Profiler::InternString(const std::string& s) {
    std::lock_guard<std::mutex> lk(m_stringMutex);
    m_stringPool.push_back(s);
    return m_stringPool.back().c_str();
}

uint64_t Profiler::BeginScope(const char* name, const char* cat, const char* file, int line,
                              int& depthOut) {
    (void)name;
    (void)cat;
    (void)file;
    (void)line;
    if (!m_enabled.load(std::memory_order_relaxed)) {
        depthOut = -1;
        return 0;
    }
    depthOut = tls_depth++;
    return NowUs();
}

void Profiler::EndScope(const char* name, const char* cat, const char* file, int line,
                        uint64_t startUs, int depth) {
    if (!m_enabled.load(std::memory_order_relaxed)) return;
    if (tls_depth > 0) --tls_depth;
    else tls_depth = 0;
    ProfileEvent e;
    e.name = name;
    e.cat = cat != nullptr ? cat : "default";
    e.file = file != nullptr ? file : "";
    e.line = line;
    e.depth = depth;
    e.parentDepth = depth > 0 ? depth - 1 : -1;
    e.startUs = startUs;
    e.durUs = NowUs() - startUs;
    RecordEvent(e);
}

void Profiler::RecordEvent(const ProfileEvent& event) {
    if (!m_enabled.load(std::memory_order_relaxed)) return;
    ThreadBuffer* tb = CurrentThreadBuffer();
    ProfileEvent e = event;
    e.tid = tb->tid;
    e.threadName = tb->name.c_str();
    e.frameIndex = m_frameIndex.load(std::memory_order_relaxed);
    tb->Push(e);
}

void Profiler::RecordLuaEvent(const std::string& name, const std::string& file, int line) {
    if (!m_enabled.load(std::memory_order_relaxed)) return;
    ProfileEvent e;
    e.name = InternString(name);
    e.cat = "lua";
    e.file = InternString(file);
    e.line = line;
    e.depth = tls_depth;
    e.parentDepth = tls_depth > 0 ? tls_depth - 1 : -1;
    e.startUs = NowUs();
    e.durUs = 0;
    RecordEvent(e);
}

void Profiler::BeginFrame() {
    m_frameIndex.fetch_add(1, std::memory_order_relaxed);
    m_frameStartUs = NowUs();
}

void Profiler::EndFrame() {
    const uint64_t dur = NowUs() - m_frameStartUs;
    m_lastFrameUs.store(dur, std::memory_order_relaxed);
    m_frameCount.fetch_add(1, std::memory_order_relaxed);
    {
        std::lock_guard<std::mutex> lk(m_frameMutex);
        m_frameRing.push_back({m_frameIndex.load(std::memory_order_relaxed), dur});
        if (m_frameRing.size() > m_frameRingCapacity) m_frameRing.erase(m_frameRing.begin());
    }
    ExportAutoIfThresholdReached();
}

double Profiler::LastFrameMs() const { return m_lastFrameUs.load(std::memory_order_relaxed) / 1000.0; }

double Profiler::Fps() const {
    const uint64_t us = m_lastFrameUs.load(std::memory_order_relaxed);
    return us > 0 ? 1000000.0 / static_cast<double>(us) : 0.0;
}

std::vector<ProfileFrameStat> Profiler::RecentFrames(size_t maxCount) const {
    std::lock_guard<std::mutex> lk(m_frameMutex);
    if (maxCount == 0 || maxCount >= m_frameRing.size()) return m_frameRing;
    return std::vector<ProfileFrameStat>(m_frameRing.end() - static_cast<ptrdiff_t>(maxCount),
                                         m_frameRing.end());
}

uint64_t Profiler::TotalEventCount() const {
    std::lock_guard<std::mutex> lk(m_registryMutex);
    uint64_t total = 0;
    for (const auto& kv : m_threads) total += kv.second->EventCount();
    return total;
}

std::vector<ProfileEvent> Profiler::SnapshotEvents() const {
    std::lock_guard<std::mutex> lk(m_registryMutex);
    std::vector<ProfileEvent> out;
    size_t total = 0;
    for (const auto& kv : m_threads) total += kv.second->EventCount();
    out.reserve(total);
    for (const auto& kv : m_threads) {
        kv.second->ForEachChronological([&](const ProfileEvent& e) { out.push_back(e); });
    }
    return out;
}

std::vector<ProfileHotspot> Profiler::BuildHotspots(size_t topN) const {
    struct Agg {
        uint64_t count = 0;
        uint64_t totalUs = 0;
        uint64_t maxUs = 0;
        uint64_t selfUs = 0;
        ProfileEvent sample;
    };
    std::unordered_map<std::string, Agg> agg;
    uint64_t grandTotalUs = 0;

    std::lock_guard<std::mutex> lk(m_registryMutex);
    // Per-thread chronological walk: a depth stack accumulates direct-child durations so
    // self time = scope duration - sum(direct children durations).
    for (const auto& kv : m_threads) {
        ThreadBuffer& tb = *kv.second;
        struct StackFrame {
            const ProfileEvent* ev;
            uint64_t childUs = 0;
        };
        std::vector<StackFrame> stack;
        auto flushFrame = [&](const StackFrame& sf) {
            const ProfileEvent& e = *sf.ev;
            const std::string key =
                std::string(e.name) + "\x1f" + e.file + ":" + std::to_string(e.line);
            Agg& a = agg[key];
            a.selfUs += e.durUs > sf.childUs ? e.durUs - sf.childUs : 0;
        };
        tb.ForEachChronological([&](const ProfileEvent& e) {
            while (!stack.empty() && stack.back().ev->depth >= e.depth) {
                flushFrame(stack.back());
                stack.pop_back();
            }
            if (!stack.empty()) stack.back().childUs += e.durUs;
            stack.push_back({&e, 0});

            const std::string key =
                std::string(e.name) + "\x1f" + e.file + ":" + std::to_string(e.line);
            Agg& a = agg[key];
            a.count++;
            a.totalUs += e.durUs;
            a.maxUs = std::max(a.maxUs, e.durUs);
            a.sample = e;
            grandTotalUs += e.durUs;
        });
        // Flush frames still open at the end of the buffer.
        for (const auto& sf : stack) flushFrame(sf);
    }

    std::vector<ProfileHotspot> rows;
    rows.reserve(agg.size());
    for (const auto& kv : agg) {
        const Agg& a = kv.second;
        ProfileHotspot h;
        h.name = a.sample.name != nullptr ? a.sample.name : "";
        h.cat = a.sample.cat != nullptr ? a.sample.cat : "";
        h.file = a.sample.file != nullptr ? a.sample.file : "";
        h.line = a.sample.line;
        h.count = a.count;
        h.totalUs = a.totalUs;
        h.maxUs = a.maxUs;
        h.selfUs = a.selfUs;
        h.pct = grandTotalUs > 0 ? 100.0 * static_cast<double>(a.totalUs) / grandTotalUs : 0.0;
        rows.push_back(std::move(h));
    }
    std::sort(rows.begin(), rows.end(),
              [](const ProfileHotspot& a, const ProfileHotspot& b) { return a.totalUs > b.totalUs; });
    if (topN > 0 && rows.size() > topN) rows.resize(topN);
    return rows;
}

std::string Profiler::DefaultTracePath() const {
    return paths::LogsDir() + "/profiler_trace.json";
}

std::string Profiler::DefaultSummaryPath() const {
    return paths::LogsDir() + "/profiler_summary.json";
}

bool Profiler::WriteJsonFile(const std::string& path, const std::string& content) const {
    const std::string parent = fs::ParentPath(path);
    if (!parent.empty()) fs::CreateDirectories(parent);
    return fs::WriteTextFile(path, content);
}

bool Profiler::ExportChromeTrace(const std::string& path) const {
    std::ostringstream os;
    os << "{\"traceEvents\":[";
    bool first = true;
    std::lock_guard<std::mutex> lk(m_registryMutex);
    for (const auto& kv : m_threads) {
        const ThreadBuffer& tb = *kv.second;
        tb.ForEachChronological([&](const ProfileEvent& e) {
            if (!first) os << ",";
            first = false;
            os << "{\"ph\":\"X\",\"name\":\"" << JsonEscape(e.name) << "\",\"cat\":\""
               << JsonEscape(e.cat) << "\",\"pid\":1,\"tid\":" << e.tid << ",\"ts\":" << e.startUs
               << ",\"dur\":" << e.durUs << ",\"args\":{\"file\":\"" << JsonEscape(e.file)
               << "\",\"line\":" << e.line << ",\"depth\":" << e.depth << "}}";
        });
    }
    os << "]}";
    return WriteJsonFile(path, os.str());
}

bool Profiler::ExportSummaryJson(const std::string& path) const {
    const std::vector<ProfileHotspot> hotspots = BuildHotspots(50);
    const std::vector<ProfileHotspot> all = BuildHotspots(0);
    const std::vector<ProfileThreadInfo> threads = Threads();
    const std::vector<ProfileFrameStat> frames = RecentFrames(0);
    const std::vector<ProfileEvent> events = SnapshotEvents();

    uint64_t frameTotal = 0, frameMax = 0, frameMin = 0;
    for (const auto& f : frames) {
        frameTotal += f.durUs;
        frameMax = std::max(frameMax, f.durUs);
        frameMin = frameMin == 0 ? f.durUs : std::min(frameMin, f.durUs);
    }

    struct CatAgg {
        uint64_t count = 0;
        uint64_t totalUs = 0;
    };
    std::unordered_map<std::string, CatAgg> byCat;
    std::unordered_map<uint32_t, uint64_t> threadTotal;
    for (const auto& e : events) {
        CatAgg& c = byCat[e.cat != nullptr ? e.cat : "default"];
        c.count++;
        c.totalUs += e.durUs;
        threadTotal[e.tid] += e.durUs;
    }

    std::ostringstream os;
    os << "{\n";
    os << "  \"format\": \"gengine-profiler-summary/1\",\n";
    os << "  \"engine\": \"GEngine\",\n";
    os << "  \"version\": \"4.0.0\",\n";
    os << "  \"generated_at_epoch\": " << static_cast<long long>(std::time(nullptr)) << ",\n";
    os << "  \"total_events\": " << events.size() << ",\n";
    os << "  \"frames\": {\"count\": " << frames.size()
       << ", \"avg_ms\": " << FormatMs(frames.empty() ? 0 : frameTotal / frames.size())
       << ", \"max_ms\": " << FormatMs(frameMax) << ", \"min_ms\": " << FormatMs(frameMin)
       << "},\n";

    os << "  \"by_category\": {";
    bool firstCat = true;
    for (const auto& kv : byCat) {
        if (!firstCat) os << ",";
        firstCat = false;
        os << "\"" << JsonEscape(kv.first) << "\": {\"count\": " << kv.second.count
           << ", \"total_ms\": " << FormatMs(kv.second.totalUs) << "}";
    }
    os << "},\n";

    os << "  \"by_thread\": [";
    bool firstTh = true;
    for (const auto& t : threads) {
        if (!firstTh) os << ",";
        firstTh = false;
        os << "{\"tid\": " << t.tid << ", \"name\": \"" << JsonEscape(t.name)
           << "\", \"events\": " << t.eventCount << ", \"dropped\": " << t.dropped
           << ", \"total_ms\": " << FormatMs(threadTotal[t.tid]) << "}";
    }
    os << "],\n";

    auto writeHotspot = [&](const ProfileHotspot& h, bool comma) {
        os << "    {\"name\": \"" << JsonEscape(h.name) << "\", \"cat\": \"" << JsonEscape(h.cat)
           << "\", \"file\": \"" << JsonEscape(h.file) << "\", \"line\": " << h.line
           << ", \"count\": " << h.count << ", \"total_ms\": " << FormatMs(h.totalUs)
           << ", \"max_ms\": " << FormatMs(h.maxUs) << ", \"avg_ms\": "
           << FormatMs(h.count > 0 ? h.totalUs / h.count : 0)
           << ", \"self_ms\": " << FormatMs(h.selfUs) << ", \"pct\": " << h.pct << "}";
        if (comma) os << ",";
        os << "\n";
    };

    os << "  \"hotspots\": [\n";
    for (size_t i = 0; i < hotspots.size(); ++i) writeHotspot(hotspots[i], i + 1 < hotspots.size());
    os << "  ],\n";

    os << "  \"functions\": [\n";
    for (size_t i = 0; i < all.size(); ++i) writeHotspot(all[i], i + 1 < all.size());
    os << "  ]\n";
    os << "}\n";
    return WriteJsonFile(path, os.str());
}

bool Profiler::ExportAllDefault() {
    const std::string tracePath = m_tracePath.empty() ? DefaultTracePath() : m_tracePath;
    const std::string summaryPath = m_summaryPath.empty() ? DefaultSummaryPath() : m_summaryPath;
    const bool okTrace = ExportChromeTrace(tracePath);
    const bool okSummary = ExportSummaryJson(summaryPath);
    return okTrace && okSummary;
}

void Profiler::ExportOnExit() {
    if (!m_autoExport || m_autoExported.load(std::memory_order_relaxed)) return;
    m_autoExported.store(true, std::memory_order_relaxed);
    ExportAllDefault();
}

void Profiler::ExportAutoIfThresholdReached() {
    if (!m_autoExport || m_autoExported.load(std::memory_order_relaxed)) return;
    if (static_cast<int>(m_frameIndex.load(std::memory_order_relaxed)) >= m_frameThreshold) {
        m_autoExported.store(true, std::memory_order_relaxed);
        ExportAllDefault();
    }
}

void Profiler::SetAutoExport(bool armed, const std::string& tracePath, int frameThreshold,
                             const std::string& summaryPath) {
    m_autoExport = armed;
    if (!tracePath.empty()) m_tracePath = tracePath;
    if (!summaryPath.empty()) m_summaryPath = summaryPath;
    if (frameThreshold > 0) m_frameThreshold = frameThreshold;
    m_autoExported.store(false, std::memory_order_relaxed);
}

bool Profiler::ReadFileText(const std::string& path, std::string& out) {
    return fs::ReadTextFile(path, out);
}

bool Profiler::LoadTrace(const std::string& path, std::string& outJson) {
    return ReadFileText(path, outJson);
}

bool Profiler::LoadSummary(const std::string& path, std::string& outJson) {
    return ReadFileText(path, outJson);
}

ScopedTimer::ScopedTimer(const char* name, const char* cat, const char* file, int line)
    : m_name(name), m_cat(cat), m_file(file), m_line(line) {
    if (!Profiler::Get().IsEnabled()) {
        m_active = false;
        return;
    }
    m_active = true;
    m_startUs = Profiler::Get().BeginScope(m_name, m_cat, m_file, m_line, m_depth);
}

ScopedTimer::~ScopedTimer() {
    if (!m_active) return;
    Profiler::Get().EndScope(m_name, m_cat, m_file, m_line, m_startUs, m_depth);
}

} // namespace ge
