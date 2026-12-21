#include "GE_Test.h"

#include "core/CommandLine.h"

#include <string>
#include <vector>

using namespace ge;

namespace {
AppOptions Parse(const std::vector<std::string>& args) {
    std::vector<char*> argv;
    argv.reserve(args.size());
    for (const auto& s : args) argv.push_back(const_cast<char*>(s.c_str()));
    return ParseCommandLine(static_cast<int>(argv.size()), argv.data());
}
} // namespace

GE_TEST(commandline, flags) {
    const AppOptions def = Parse({"GEEditor.exe"});
    GE_CHECK_FALSE(def.headless);
    GE_CHECK_FALSE(def.runTests);
    // In a GE_AGENT_MODE build agentMode defaults on (=> IsHeadless()); normal builds off.
#if defined(GE_AGENT_MODE) && GE_AGENT_MODE
    GE_CHECK(def.agentMode);
    GE_CHECK(def.IsHeadless());
    const AppOptions off = Parse({"GEEditor.exe", "--no-agent"});
    GE_CHECK_FALSE(off.agentMode);
    GE_CHECK_FALSE(off.IsHeadless());
#else
    GE_CHECK_FALSE(def.agentMode);
    GE_CHECK_FALSE(def.IsHeadless());
#endif

    const AppOptions o = Parse({"GEEditor.exe", "--headless", "--run-tests", "math.", "--frames", "12",
                                "--project", "templates/2d_platformer", "--scene", "main.gescene",
                                "--test-timeout", "45"});
    GE_CHECK(o.headless);
    GE_CHECK(o.runTests);
    GE_CHECK_EQ(o.testFilter, std::string("math."));
    GE_CHECK_EQ(o.frames, 12);
    GE_CHECK_EQ(o.projectDir, std::string("templates/2d_platformer"));
    GE_CHECK_EQ(o.scenePath, std::string("main.gescene"));
    GE_CHECK_EQ(o.testTimeoutSec, 45);
    GE_CHECK(o.IsHeadless());

    const AppOptions smoke = Parse({"GEEditor.exe", "--smoke"});
    GE_CHECK(smoke.smoke);
    GE_CHECK(smoke.IsHeadless());

    const AppOptions noFilter = Parse({"GEEditor.exe", "--run-tests", "--headless"});
    GE_CHECK(noFilter.runTests);
    GE_CHECK(noFilter.headless);
    GE_CHECK(noFilter.testFilter.empty());

    const AppOptions help = Parse({"GEEditor.exe", "--help"});
    GE_CHECK(help.showHelp);
    const AppOptions ver = Parse({"GEEditor.exe", "--version"});
    GE_CHECK(ver.showVersion);

    // Scene-aware Lua eval flags: --with-scene and --lua-frames.
    const AppOptions lua = Parse({"GEEditor.exe", "--project", "projects/AetherBreach",
                                  "--headless", "--run-lua", "probe.lua", "--with-scene",
                                  "--lua-frames", "12"});
    GE_CHECK_EQ(lua.runLuaPath, std::string("probe.lua"));
    GE_CHECK(lua.runLuaWithScene);
    GE_CHECK_EQ(lua.runLuaFrames, 12);
    GE_CHECK(lua.IsHeadless());
    const AppOptions luaDefaults = Parse({"GEEditor.exe", "--run-lua", "probe.lua"});
    GE_CHECK(luaDefaults.runLuaWithScene == false);
    GE_CHECK_EQ(luaDefaults.runLuaFrames, 0);
}
