#pragma once

#include <string>

namespace ge {

struct AppOptions {
    bool headless = false;       // --headless (or GE_HEADLESS=1): no window/GL/audio/real input
    bool agentMode = false;      // --agent: isolation mode (no popups/hot reload, pid log names)
    bool runTests = false;       // --run-tests [filter]
    std::string testFilter;
    bool smoke = false;          // --smoke: headless self-check (60 frames) and exit
    bool benchmark = false;      // --benchmark: run perf benchmark, output JSON, exit
    bool crashTest = false;      // --crash-test: deliberately crash to validate minidump pipeline
    bool showHelp = false;       // --help / -h
    bool showVersion = false;    // --version
    std::string projectDir;      // --project <dir>
    std::string scenePath;       // --scene <file>
    std::string exportTemplate;  // --export <name|file.gebuild> (packaging, stage 16)
    std::string pakPath;         // --pak <file.gepak> (runtime package)
    int frames = -1;             // --frames <n> (headless frame budget; default 60)
    int testTimeoutSec = 30;     // --test-timeout <sec>
    bool noEditor = false;       // --runtime: run as runtime (no editor UI) even in GEEditor

    // Any non-interactive mode: never create windows / touch real input.
    bool IsHeadless() const {
        return headless || agentMode || runTests || smoke || benchmark || crashTest ||
               !exportTemplate.empty();
    }
};

AppOptions ParseCommandLine(int argc, char** argv);
std::string UsageText();

// Process id helper (platform).
int CurrentProcessId();

} // namespace ge
