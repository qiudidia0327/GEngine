#include "GE_Test.h"

#include "log/Logger.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <exception>
#include <thread>

namespace ge::test {

namespace {

struct ActiveTest {
    std::atomic<bool> running{false};
    std::atomic<int64_t> startMs{0};
    std::atomic<int> timeoutMs{30000};
    char name[256] = {0};
};

ActiveTest g_active;
std::atomic<bool> g_watchdogStop{false};

int64_t NowMs() {
    using namespace std::chrono;
    return duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count();
}

void WatchdogMain() {
    while (!g_watchdogStop.load(std::memory_order_relaxed)) {
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
        if (!g_active.running.load(std::memory_order_acquire)) continue;
        const int64_t start = g_active.startMs.load(std::memory_order_relaxed);
        const int timeout = g_active.timeoutMs.load(std::memory_order_relaxed);
        if (NowMs() - start > timeout) {
            char line[512];
            std::snprintf(line, sizeof(line), "[FAIL] %s: timeout after %d ms (watchdog)\n",
                          g_active.name, timeout);
            std::fwrite(line, 1, std::strlen(line), stdout);
            std::fflush(stdout);
            log::Logger::Get().Log(log::Level::Error, "test", 9001,
                                   std::string(g_active.name) + ": timeout after " +
                                       std::to_string(timeout) + " ms");
            log::Logger::Get().Shutdown();
            std::_Exit(kExitTimeout);
        }
    }
}

} // namespace

Registry& Registry::Get() {
    static Registry instance;
    return instance;
}

void Registry::Add(const std::string& name, std::function<void()> fn, int timeoutSec) {
    TestCase tc;
    tc.name = name;
    tc.fn = std::move(fn);
    tc.timeoutSec = timeoutSec > 0 ? timeoutSec : 30;
    m_cases.push_back(std::move(tc));
}

void Registry::Clear() { m_cases.clear(); }

int RunAllTests(const std::string& filter, int defaultTimeoutSec) {
    auto& cases = Registry::Get().Cases();

    std::string defaultName = "timeout";
    g_active.running.store(false);
    std::snprintf(g_active.name, sizeof(g_active.name), "%s", defaultName.c_str());
    g_active.timeoutMs.store((defaultTimeoutSec > 0 ? defaultTimeoutSec : 30) * 1000);
    g_watchdogStop.store(false);
    std::thread watchdog(WatchdogMain);

    // Sort by name for deterministic output across build orders.
    std::vector<const TestCase*> ordered;
    ordered.reserve(cases.size());
    for (const auto& c : cases) {
        if (filter.empty() || c.name.find(filter) != std::string::npos) ordered.push_back(&c);
    }
    std::sort(ordered.begin(), ordered.end(),
              [](const TestCase* a, const TestCase* b) { return a->name < b->name; });

    if (ordered.empty()) {
        std::printf("[WARN] no tests matched filter '%s'\n", filter.c_str());
        std::fflush(stdout);
    }

    int passed = 0;
    int failed = 0;
    const int64_t runStart = NowMs();

    for (const TestCase* tc : ordered) {
        std::snprintf(g_active.name, sizeof(g_active.name), "%s", tc->name.c_str());
        g_active.timeoutMs.store(tc->timeoutSec * 1000);
        g_active.startMs.store(NowMs());
        g_active.running.store(true, std::memory_order_release);

        const int64_t t0 = NowMs();
        std::string failure;
        try {
            tc->fn();
        } catch (const TestFailure& f) {
            failure = f.what();
        } catch (const std::exception& e) {
            failure = std::string("unhandled std::exception: ") + e.what();
        } catch (...) {
            failure = "unhandled unknown exception";
        }
        const int64_t elapsed = NowMs() - t0;
        g_active.running.store(false, std::memory_order_release);

        if (failure.empty()) {
            ++passed;
            std::printf("[PASS] %s (%lld ms)\n", tc->name.c_str(), static_cast<long long>(elapsed));
            std::fflush(stdout);
            log::Logger::Get().Logf(log::Level::Info, "test", 0, "[PASS] %s (%lld ms)",
                                    tc->name.c_str(), static_cast<long long>(elapsed));
        } else {
            ++failed;
            std::printf("[FAIL] %s: %s\n", tc->name.c_str(), failure.c_str());
            std::fflush(stdout);
            log::Logger::Get().Logf(log::Level::Error, "test", 9001, "[FAIL] %s: %s",
                                    tc->name.c_str(), failure.c_str());
        }
    }

    g_watchdogStop.store(true);
    if (watchdog.joinable()) watchdog.join();

    const int64_t totalMs = NowMs() - runStart;
    std::printf("[SUMMARY] total=%d passed=%d failed=%d time=%lld ms\n",
                static_cast<int>(ordered.size()), passed, failed, static_cast<long long>(totalMs));
    if (failed == 0) {
        std::printf("[OK] all tests passed\n");
    } else {
        std::printf("[FAILED] %d test(s) failed\n", failed);
    }
    std::fflush(stdout);
    log::Logger::Get().Logf(log::Level::Info, "test", 0,
                            "[SUMMARY] total=%d passed=%d failed=%d time=%lld ms",
                            static_cast<int>(ordered.size()), passed, failed,
                            static_cast<long long>(totalMs));
    return failed == 0 ? kExitOk : kExitFailed;
}

} // namespace ge::test
