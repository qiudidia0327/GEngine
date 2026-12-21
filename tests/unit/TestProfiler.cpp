// GEngine 4.0 Profiler unit tests (suite: profiler).
// Auto-compiled into GEEditor by the tests/unit/*.cpp glob. Run with:
//   GEEditor.exe --headless --run-tests profiler. --no-agent

#include "GE_Test.h"

#include "platform/FileSystem.h"
#include "platform/Paths.h"
#include "profiler/Profiler.h"
#include "scripting/LuaVM.h"

#include "nlohmann/json.hpp"

#include <chrono>
#include <cstdio>
#include <string>
#include <thread>
#include <vector>

using namespace ge;

namespace {

std::string TestTmpDir() {
    const std::string dir = fs::JoinPath(paths::BuildTmpDir(), "profiler_tests");
    fs::CreateDirectories(dir);
    return dir;
}

const ProfileEvent* FindEvent(const std::vector<ProfileEvent>& events, const std::string& name) {
    for (const ProfileEvent& e : events) {
        if (e.name != nullptr && name == e.name) return &e;
    }
    return nullptr;
}

} // namespace

GE_TEST(profiler, scope_nesting_depth_file_line) {
    Profiler& profiler = Profiler::Get();
    profiler.Reset(1024);
    profiler.SetEnabled(true);
    profiler.BeginFrame();
    {
        GE_PROFILE_SCOPE("prof_test_outer");
        {
            GE_PROFILE_SCOPE_CAT("prof_test_inner", "testcat");
        }
    }
    profiler.EndFrame();

    const std::vector<ProfileEvent> events = profiler.SnapshotEvents();
    const ProfileEvent* outer = FindEvent(events, "prof_test_outer");
    const ProfileEvent* inner = FindEvent(events, "prof_test_inner");
    GE_CHECK_NOT_NULL(outer);
    GE_CHECK_NOT_NULL(inner);
    GE_CHECK_EQ(outer->depth, 0);
    GE_CHECK_EQ(inner->depth, 1);
    GE_CHECK_EQ(inner->parentDepth, 0);
    GE_CHECK_EQ(std::string(inner->cat), "testcat");
    GE_CHECK(outer->file != nullptr);
    GE_CHECK(std::string(outer->file).find("TestProfiler.cpp") != std::string::npos);
    GE_CHECK_GT(outer->line, 0);
    GE_CHECK_GT(outer->startUs, 0);

    profiler.SetEnabled(false);
    profiler.Reset();
}

GE_TEST(profiler, ring_buffer_wrap_drops_oldest) {
    Profiler& profiler = Profiler::Get();
    profiler.Reset(64);
    profiler.SetEnabled(true);
    for (int i = 0; i < 200; ++i) {
        ProfileEvent e;
        e.name = "wrap_evt";
        e.cat = "t";
        e.file = "x.cpp";
        e.line = i;
        e.startUs = static_cast<uint64_t>(i);
        e.durUs = 1;
        profiler.RecordEvent(e);
    }
    const std::vector<ProfileEvent> events = profiler.SnapshotEvents();
    GE_CHECK_EQ(events.size(), 64u); // per-thread ring capacity
    bool dropped = false;
    for (const ProfileThreadInfo& t : profiler.Threads()) {
        if (t.dropped > 0) dropped = true;
    }
    GE_CHECK(dropped);

    profiler.SetEnabled(false);
    profiler.Reset();
}

GE_TEST(profiler, disabled_records_nothing) {
    Profiler& profiler = Profiler::Get();
    profiler.Reset(1024);
    profiler.SetEnabled(false);
    {
        GE_PROFILE_SCOPE("should_not_record");
    }
    ProfileEvent e;
    e.name = "manual_should_not_record";
    profiler.RecordEvent(e);
    GE_CHECK_EQ(profiler.SnapshotEvents().size(), 0u);
    profiler.Reset();
}

GE_TEST(profiler, chrome_trace_json_valid) {
    Profiler& profiler = Profiler::Get();
    profiler.Reset(1024);
    profiler.SetEnabled(true);
    profiler.BeginFrame();
    {
        GE_PROFILE_SCOPE_CAT("trace_scope", "render");
    }
    profiler.EndFrame();

    const std::string path = fs::JoinPath(TestTmpDir(), "trace.json");
    GE_CHECK(profiler.ExportChromeTrace(path));
    std::string json;
    GE_CHECK(Profiler::ReadFileText(path, json));
    const nlohmann::json doc = nlohmann::json::parse(json);
    GE_CHECK(doc.contains("traceEvents"));
    GE_CHECK(doc["traceEvents"].is_array());

    bool found = false;
    for (const auto& ev : doc["traceEvents"]) {
        if (ev.value("name", std::string()) == "trace_scope") {
            found = true;
            GE_CHECK_EQ(ev["ph"].get<std::string>(), "X");
            GE_CHECK(ev.contains("ts"));
            GE_CHECK(ev.contains("dur"));
            GE_CHECK(ev.contains("tid"));
            GE_CHECK(ev.contains("args"));
            GE_CHECK(ev["args"].contains("file"));
            GE_CHECK(ev["args"].contains("line"));
            GE_CHECK_GE(ev["args"]["line"].get<int>(), 0);
        }
    }
    GE_CHECK(found);

    profiler.SetEnabled(false);
    profiler.Reset();
}

GE_TEST(profiler, summary_json_aggregation) {
    Profiler& profiler = Profiler::Get();
    profiler.Reset(1024);
    profiler.SetEnabled(true);
    for (int i = 0; i < 3; ++i) {
        ProfileEvent e;
        e.name = "known_hotspot";
        e.cat = "t";
        e.file = "known.cpp";
        e.line = 42;
        e.depth = 0;
        e.parentDepth = -1;
        e.startUs = 0;
        e.durUs = static_cast<uint64_t>(1000 * (i + 1)); // 1,2,3 ms
        profiler.RecordEvent(e);
    }

    const std::string path = fs::JoinPath(TestTmpDir(), "summary.json");
    GE_CHECK(profiler.ExportSummaryJson(path));
    std::string json;
    GE_CHECK(Profiler::ReadFileText(path, json));
    const nlohmann::json doc = nlohmann::json::parse(json);
    GE_CHECK(doc.contains("hotspots"));

    bool found = false;
    for (const auto& h : doc["hotspots"]) {
        if (h.value("name", std::string()) == "known_hotspot") {
            found = true;
            GE_CHECK_EQ(h["count"].get<uint64_t>(), 3u);
            GE_CHECK_NEAR(h["total_ms"].get<double>(), 6.0, 1e-6);
            GE_CHECK_NEAR(h["max_ms"].get<double>(), 3.0, 1e-6);
            GE_CHECK_NEAR(h["avg_ms"].get<double>(), 2.0, 1e-6);
            GE_CHECK_NEAR(h["self_ms"].get<double>(), 6.0, 1e-6);
            GE_CHECK_GT(h["pct"].get<double>(), 0.0);
            GE_CHECK_EQ(h["file"].get<std::string>(), "known.cpp");
            GE_CHECK_EQ(h["line"].get<int>(), 42);
        }
    }
    GE_CHECK(found);

    profiler.SetEnabled(false);
    profiler.Reset();
}

GE_TEST(profiler, multithread_registered_names) {
    Profiler& profiler = Profiler::Get();
    profiler.Reset(1024);
    profiler.SetEnabled(true);

    std::thread t1([] {
        Profiler::Get().RegisterThread("worker-a");
        GE_PROFILE_SCOPE("worker_scope_a");
    });
    std::thread t2([] {
        Profiler::Get().RegisterThread("worker-b");
        GE_PROFILE_SCOPE("worker_scope_b");
    });
    t1.join();
    t2.join();

    bool hasA = false, hasB = false;
    for (const ProfileThreadInfo& t : profiler.Threads()) {
        if (t.name == "worker-a") hasA = true;
        if (t.name == "worker-b") hasB = true;
    }
    GE_CHECK(hasA);
    GE_CHECK(hasB);

    const std::vector<ProfileEvent> events = profiler.SnapshotEvents();
    GE_CHECK_NOT_NULL(FindEvent(events, "worker_scope_a"));
    GE_CHECK_NOT_NULL(FindEvent(events, "worker_scope_b"));

    profiler.SetEnabled(false);
    profiler.Reset();
}

GE_TEST(profiler, lua_line_events_with_file_line) {
    Profiler& profiler = Profiler::Get();
    profiler.Reset(4096);
    profiler.SetEnabled(true);

    LuaVM vm;
    GE_CHECK(vm.Initialize()); // hook auto-installed while profiler enabled
    GE_CHECK(vm.IsProfilerHookEnabled());

    const std::string script =
        "local a = 1\n"
        "local b = 2\n"
        "local c = a + b\n"
        "return c\n";
    GE_CHECK(vm.RunString(script, "@profiler_test.lua"));

    bool foundFile = false;
    int matchedLine = 0;
    for (const ProfileEvent& e : profiler.SnapshotEvents()) {
        if (e.cat != nullptr && std::string(e.cat) == "lua" && e.file != nullptr &&
            std::string(e.file) == "profiler_test.lua") {
            foundFile = true;
            if (e.line == 3) matchedLine = 3;
        }
    }
    GE_CHECK(foundFile);
    GE_CHECK_EQ(matchedLine, 3);

    vm.Shutdown();
    profiler.SetEnabled(false);
    profiler.Reset();
}

GE_TEST(profiler, auto_export_at_frame_threshold) {
    Profiler& profiler = Profiler::Get();
    profiler.Reset(1024);
    profiler.SetEnabled(true);

    const std::string tracePath = fs::JoinPath(TestTmpDir(), "auto_trace.json");
    const std::string summaryPath = fs::JoinPath(TestTmpDir(), "auto_summary.json");
    profiler.SetAutoExport(true, tracePath, 3, summaryPath);

    for (int i = 0; i < 3; ++i) {
        profiler.BeginFrame();
        {
            GE_PROFILE_SCOPE("auto_export_frame");
        }
        profiler.EndFrame();
    }
    GE_CHECK(profiler.AutoExported());
    GE_CHECK(fs::Exists(tracePath));
    GE_CHECK(fs::Exists(summaryPath));

    profiler.SetAutoExport(false);
    profiler.SetEnabled(false);
    profiler.Reset();
}

GE_TEST(profiler, load_trace_helper) {
    Profiler& profiler = Profiler::Get();
    profiler.Reset(1024);
    profiler.SetEnabled(true);
    profiler.BeginFrame();
    {
        GE_PROFILE_SCOPE("load_helper_scope");
    }
    profiler.EndFrame();

    const std::string path = fs::JoinPath(TestTmpDir(), "load.json");
    GE_CHECK(profiler.ExportChromeTrace(path));
    std::string out;
    GE_CHECK(Profiler::LoadTrace(path, out));
    GE_CHECK(out.find("traceEvents") != std::string::npos);

    profiler.SetEnabled(false);
    profiler.Reset();
}

GE_TEST(profiler, scope_overhead_microbench) {
    // Informational micro-benchmark (no hard threshold: Debug build on a shared machine).
    // [PROF_BENCH] lines are captured in the agent_build test log for the performance report.
    Profiler& profiler = Profiler::Get();
    constexpr int kIters = 200000;

    profiler.SetEnabled(false);
    profiler.Reset(1 << 18);
    auto t0 = std::chrono::steady_clock::now();
    for (int i = 0; i < kIters; ++i) {
        GE_PROFILE_SCOPE("bench_disabled_scope");
    }
    auto t1 = std::chrono::steady_clock::now();
    const double disabledNs =
        std::chrono::duration<double, std::nano>(t1 - t0).count() / static_cast<double>(kIters);

    profiler.SetEnabled(true);
    profiler.Reset(1 << 18);
    profiler.BeginFrame();
    t0 = std::chrono::steady_clock::now();
    for (int i = 0; i < kIters; ++i) {
        GE_PROFILE_SCOPE("bench_enabled_scope");
    }
    t1 = std::chrono::steady_clock::now();
    profiler.EndFrame();
    const double enabledNs =
        std::chrono::duration<double, std::nano>(t1 - t0).count() / static_cast<double>(kIters);
    const uint64_t recorded = profiler.TotalEventCount();

    std::printf("[PROF_BENCH] disabled_scope=%.2f ns/scope  enabled_scope=%.2f ns/scope  events=%llu\n",
                disabledNs, enabledNs, static_cast<unsigned long long>(recorded));
    std::fflush(stdout);

    GE_CHECK(recorded > 0);
    profiler.SetEnabled(false);
    profiler.Reset();
}
