#include "core/CommandLine.h"

#include <cstdlib>
#include <cstring>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <unistd.h>
#endif

namespace ge {

int CurrentProcessId() {
#if defined(_WIN32)
    return static_cast<int>(GetCurrentProcessId());
#else
    return static_cast<int>(getpid());
#endif
}

AppOptions ParseCommandLine(int argc, char** argv) {
    AppOptions o;
#if defined(GE_AGENT_MODE) && GE_AGENT_MODE
    o.agentMode = true;
#endif
    if (const char* env = std::getenv("GE_HEADLESS")) {
        if (std::strcmp(env, "1") == 0 || std::strcmp(env, "true") == 0) o.headless = true;
    }

    auto needValue = [&](int& i) -> const char* {
        if (i + 1 < argc) return argv[++i];
        return nullptr;
    };

    for (int i = 1; i < argc; ++i) {
        const std::string a = argv[i] ? argv[i] : "";
        if (a == "--headless") {
            o.headless = true;
        } else if (a == "--agent") {
            o.agentMode = true;
        } else if (a == "--no-agent") {
            o.agentMode = false;
        } else if (a == "--run-tests") {
            o.runTests = true;
            if (i + 1 < argc && argv[i + 1] != nullptr && argv[i + 1][0] != '-') {
                o.testFilter = argv[++i];
            }
        } else if (a == "--smoke") {
            o.smoke = true;
        } else if (a == "--benchmark") {
            o.benchmark = true;
        } else if (a == "--crash-test") {
            o.crashTest = true;
        } else if (a == "--help" || a == "-h") {
            o.showHelp = true;
        } else if (a == "--version") {
            o.showVersion = true;
        } else if (a == "--runtime") {
            o.noEditor = true;
        } else if (a == "--project") {
            if (const char* v = needValue(i)) o.projectDir = v;
        } else if (a == "--scene") {
            if (const char* v = needValue(i)) o.scenePath = v;
        } else if (a == "--export") {
            if (const char* v = needValue(i)) o.exportTemplate = v;
        } else if (a == "--frames") {
            if (const char* v = needValue(i)) o.frames = std::atoi(v);
        } else if (a == "--test-timeout") {
            if (const char* v = needValue(i)) {
                const int t = std::atoi(v);
                if (t > 0) o.testTimeoutSec = t;
            }
        } else if (a == "--fixed-dt") {
            // accepted for compatibility; deterministic headless dt is 1/60
            needValue(i);
        } else {
            // Unknown switches are warned at startup, not fatal.
        }
    }
    return o;
}

std::string UsageText() {
    return "GEngine command line options:\n"
           "  --headless              No window / GL / audio / real input (NullRenderer)\n"
           "  --agent                 Agent isolation mode (pid logs, no dialogs/hot reload)\n"
           "  --run-tests [filter]    Run registered tests, print [PASS]/[FAIL], exit with code\n"
           "  --smoke                 Headless self-check: init modules, load sample, 60 frames\n"
           "  --benchmark             Run performance benchmark and write logs/benchmark.json\n"
           "  --crash-test            Deliberately crash to verify minidump generation\n"
           "  --frames <n>            Headless frame budget (default 60)\n"
           "  --test-timeout <sec>    Per-test timeout watchdog (default 30)\n"
           "  --project <dir>         Project directory (.geproj)\n"
           "  --scene <file>          Startup scene file (.gescene)\n"
           "  --runtime               Run without editor UI\n"
           "  --export <name>         Export/package project (stage 16)\n"
           "  --version               Print version and exit\n"
           "  --help                  Print this help\n";
}

} // namespace ge
