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
    std::string runLuaPath;      // --run-lua <file.gelua>: headless execute a Lua script and exit
    bool runLuaWithScene = false; // --with-scene: warm up/load the project scene before --run-lua
    int runLuaFrames = 0;        // --lua-frames <n>: deterministic scene frames to step after --run-lua
    std::string pakPath;         // --pak <file.gepak> (runtime package)
    int frames = -1;             // --frames <n> (headless frame budget; default 60)
    int testTimeoutSec = 30;     // --test-timeout <sec>
    bool noEditor = false;       // --runtime: run as runtime (no editor UI) even in GEEditor
    std::string renderer = "auto"; // --renderer <auto|vulkan|opengl>: graphics backend selection
    int profileEvery = 0;          // --profile <n>: log average phase timings (update/render/present) every n frames

    // --offscreen [WxH]: render with a hidden window only (never shown on the desktop, no
    // taskbar entry, no focus stealing) and optionally write PNG frames to disk. Used for
    // unattended visual verification / automated frame capture without disturbing the user.
    bool offscreen = false;
    int offscreenWidth = 1280;
    int offscreenHeight = 720;
    std::string captureDir;      // --capture-dir <dir>: write frame_NNNNN.png files in offscreen mode
    int captureEvery = 1;        // --capture-every <n>: capture 1 of every n frames
    int captureStart = 0;        // --capture-start <frame>: first frame index to capture

    // Any non-interactive mode: never create windows / touch real input.
    bool IsHeadless() const {
        return headless || agentMode || runTests || smoke || benchmark || crashTest ||
               !exportTemplate.empty() || !runLuaPath.empty();
    }
};

AppOptions ParseCommandLine(int argc, char** argv);
std::string UsageText();

// Process id helper (platform).
int CurrentProcessId();

} // namespace ge
