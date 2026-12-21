#include "core/CommandLine.h"

#include "platform/Process.h"

#include <cstdlib>
#include <cstring>

namespace ge {

int CurrentProcessId() { return platform::CurrentProcessId(); }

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
        } else if (a == "--offscreen" || a == "--offscreen-ui") {
            o.offscreen = true;
            // --offscreen renders runtime-style (no editor); --offscreen-ui keeps the editor UI so
            // it can be captured from a hidden window without ever appearing on the desktop.
            if (a == "--offscreen") o.noEditor = true;
            if (i + 1 < argc && argv[i + 1] != nullptr && argv[i + 1][0] != '-') {
                const std::string v = argv[++i];
                const size_t x = v.find_first_of("xX*");
                if (x != std::string::npos) {
                    const int w = std::atoi(v.substr(0, x).c_str());
                    const int h = std::atoi(v.substr(x + 1).c_str());
                    if (w >= 64 && h >= 64 && w <= 7680 && h <= 4320) {
                        o.offscreenWidth = w;
                        o.offscreenHeight = h;
                    }
                }
            }
        } else if (a == "--capture-dir") {
            if (const char* v = needValue(i)) o.captureDir = v;
        } else if (a == "--capture-every") {
            if (const char* v = needValue(i)) {
                const int n = std::atoi(v);
                if (n >= 1) o.captureEvery = n;
            }
        } else if (a == "--capture-start") {
            if (const char* v = needValue(i)) {
                const int n = std::atoi(v);
                if (n >= 0) o.captureStart = n;
            }
        } else if (a == "--profile") {
            if (const char* v = needValue(i)) {
                const int n = std::atoi(v);
                if (n >= 1) o.profileEvery = n;
            }
        } else if (a == "--project") {
            if (const char* v = needValue(i)) o.projectDir = v;
        } else if (a == "--scene") {
            if (const char* v = needValue(i)) o.scenePath = v;
        } else if (a == "--export") {
            if (const char* v = needValue(i)) o.exportTemplate = v;
        } else if (a == "--run-lua") {
            if (const char* v = needValue(i)) o.runLuaPath = v;
        } else if (a == "--with-scene") {
            o.runLuaWithScene = true;
        } else if (a == "--lua-frames") {
            if (const char* v = needValue(i)) {
                const int n = std::atoi(v);
                if (n > 0) o.runLuaFrames = n;
            }
        } else if (a == "--pak") {
            if (const char* v = needValue(i)) o.pakPath = v;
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
        } else if (a == "--renderer") {
            if (const char* v = needValue(i)) {
                std::string mode(v);
                for (char& c : mode) {
                    if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
                }
                if (mode == "vk") mode = "vulkan";
                if (mode == "gl") mode = "opengl";
                if (mode == "auto" || mode == "vulkan" || mode == "opengl") o.renderer = mode;
            }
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
           "  --renderer <mode>       Graphics backend: auto (default, Vulkan then OpenGL fallback) | vulkan | opengl\n"
           "  --offscreen [WxH]       Hidden window / zero visible UI; renders like the runtime (default 1280x720)\n"
           "  --offscreen-ui [WxH]    Like --offscreen but keeps the editor UI (hidden editor capture)\n"
           "  --capture-dir <dir>     With --offscreen: save RGBA PNG frames as frame_NNNNN.png\n"
           "  --capture-every <n>     With --capture-dir: save 1 of every n frames (default 1)\n"
           "  --capture-start <n>     With --capture-dir: first frame index to save (default 0)\n"
           "  --profile <n>           Log averaged frame phase timings (update/render/present) every n frames\n"
           "  --export <name|file.gebuild>  Export/package the project into a standalone exe\n"
           "  --run-lua <file.gelua>   Headless: execute a Lua script (ge.* bindings) and exit\n"
           "  --with-scene            With --run-lua: warm up the project scene (scripts/nodes ready)\n"
           "  --lua-frames <n>        With --run-lua: step n deterministic scene frames after the script\n"
           "  --pak <file.gepak>      Run a packaged .gepak (runtime)\n"
           "  --version               Print version and exit\n"
           "  --help                  Print this help\n";
}

} // namespace ge
