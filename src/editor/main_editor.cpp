// GEEditor entry point.
// Handles early modes (help/version/tests/crash-test) before constructing the Application.
#define SDL_MAIN_HANDLED
#include <SDL.h>

#include "benchmark/Benchmark.h"
#include "blueprint/BlueprintModule.h"
#include "build/BuildConfig.h"
#include "build/BuildPipeline.h"
#include "core/Application.h"
#include "core/CommandLine.h"
#include "core/CrashHandler.h"
#include "core/ErrorCode.h"
#include "core/Version.h"
#include "editor/EditorModules.h"
#include "editor/shell/EditorShell.h"
#include "log/Logger.h"
#include "platform/FileSystem.h"
#include "platform/Paths.h"
#include "scene/SceneModule.h"
#include "scripting/ScriptModule.h"

#include <chrono>
#include <cstdio>
#include <string>

#if defined(GE_ENABLE_TESTS) && GE_ENABLE_TESTS
#include "GE_Test.h"
#endif

namespace {

// Runs the deliberate-crash path used to validate the minidump pipeline (2.1).
// Always headless: logs to logs/agent_<pid>.log, writes crash_*.dmp and crash_*.log, exits with
// the exception code (0xC0000005). Never returns.
int RunCrashTest(const char* argv0) {
    ge::paths::Initialize(argv0, "");
    const std::string logsDir = ge::paths::EnsureDir(ge::paths::LogsDir());
    const std::string logFile =
        logsDir + "/agent_" + std::to_string(ge::CurrentProcessId()) + ".log";
    ge::log::Logger::Get().Init(logFile, false, ge::log::Level::Trace);

    ge::CrashHandler::Options crash;
    crash.logDir = logsDir;
    crash.headless = true;
    crash.enabled = true;
    ge::CrashHandler::Install(crash);

    for (int i = 0; i < 5; ++i) {
        GE_INFOF("crash-test", ge::ErrorCode::CrashTest, "about to crash, line %d", i + 1);
    }
    ge::CrashHandler::TriggerTestCrash();
    return 1;
}

#if defined(GE_ENABLE_TESTS) && GE_ENABLE_TESTS
int RunTestsMode(const ge::AppOptions& opts, const char* argv0) {
    ge::paths::Initialize(argv0, opts.projectDir);
    const std::string logsDir = ge::paths::EnsureDir(ge::paths::LogsDir());
    const std::string logFile =
        logsDir + "/agent_" + std::to_string(ge::CurrentProcessId()) + ".log";
    ge::log::Logger::Get().Init(logFile, true, ge::log::Level::Trace);
    ge::log::Logger::Get().SetRotation(10u * 1024u * 1024u, 5);

    ge::CrashHandler::Options crash;
    crash.logDir = logsDir;
    crash.headless = true;
    crash.enabled = true;
    ge::CrashHandler::Install(crash);

    GE_INFOF("test", ge::ErrorCode::Ok, "Test run starting (filter='%s', timeout=%ds)",
             opts.testFilter.c_str(), opts.testTimeoutSec);
    const int rc = ge::test::RunAllTests(opts.testFilter, opts.testTimeoutSec);
    GE_INFOF("test", ge::ErrorCode::Ok, "Test run finished with code %d", rc);
    ge::CrashHandler::Uninstall();
    ge::log::Logger::Get().Shutdown();
    return rc;
}
#endif

// Runs the headless performance benchmark (--benchmark), writes logs/benchmark_report.json
// and prints the JSON report to stdout. Threshold violations are Warn-only.
int RunBenchmarkMode(const ge::AppOptions& opts, const char* argv0) {
    using Clock = std::chrono::steady_clock;
    const auto t0 = Clock::now();
    ge::paths::Initialize(argv0, opts.projectDir);
    const std::string logsDir = ge::paths::EnsureDir(ge::paths::LogsDir());
    const std::string logFile =
        logsDir + "/agent_" + std::to_string(ge::CurrentProcessId()) + ".log";
    ge::log::Logger::Get().Init(logFile, true, ge::log::Level::Trace);
    ge::log::Logger::Get().SetRotation(10u * 1024u * 1024u, 5);

    ge::CrashHandler::Options crash;
    crash.logDir = logsDir;
    crash.headless = true;
    crash.enabled = true;
    ge::CrashHandler::Install(crash);

    ge::Application app(opts);
    ge::RegisterDefaultEngineModules(app);
    ge::RegisterScriptingModule(app);
    ge::RegisterBlueprintModule(app);
    if (!app.Initialize(argv0)) {
        ge::CrashHandler::Uninstall();
        ge::log::Logger::Get().Shutdown();
        return 1;
    }
    const double startupMs =
        std::chrono::duration<double, std::milli>(Clock::now() - t0).count();
    const ge::BenchmarkReport report = ge::RunBenchmark(startupMs);
    const nlohmann::json doc = report.ToJson();
    const std::string reportPath = logsDir + "/benchmark_report.json";
    ge::fs::WriteTextFile(reportPath, doc.dump(2));
    std::printf("%s\n", doc.dump(2).c_str());
    GE_INFOF("benchmark", ge::ErrorCode::Ok,
             "Benchmark finished: report='%s', within_budget=%d, violations=%d",
             reportPath.c_str(), report.withinBudget ? 1 : 0,
             static_cast<int>(report.violations.size()));
    ge::CrashHandler::Uninstall();
    ge::log::Logger::Get().Shutdown();
    return 0;
}

// Runs the stage-16 packaging pipeline (--export <name|file.gebuild>) headlessly:
// validates .gebuild, packs project.geproj + assets into .gepak, copies GERuntime and
// verifies the exported game with a hidden --headless --smoke run. Prints JSON summary.
int RunExportMode(const ge::AppOptions& opts, const char* argv0) {
    ge::paths::Initialize(argv0, opts.projectDir);
    const std::string logsDir = ge::paths::EnsureDir(ge::paths::LogsDir());
    const std::string logFile =
        logsDir + "/agent_" + std::to_string(ge::CurrentProcessId()) + ".log";
    ge::log::Logger::Get().Init(logFile, true, ge::log::Level::Trace);
    ge::log::Logger::Get().SetRotation(10u * 1024u * 1024u, 5);

    ge::CrashHandler::Options crash;
    crash.logDir = logsDir;
    crash.headless = true;
    crash.enabled = true;
    ge::CrashHandler::Install(crash);

    const std::string projectRoot = ge::paths::ProjectRoot();
    const std::string arg = opts.exportTemplate;
    ge::BuildConfig config;
    std::string configPath = ge::BuildPipeline::ResolveConfigPath(projectRoot, arg);
    if (!configPath.empty()) {
        std::string message;
        ge::ErrorCode err = ge::ErrorCode::Ok;
        if (!ge::BuildConfig::LoadFromFile(configPath, config, &err, &message)) {
            const nlohmann::json fail = {{"ok", false},
                                         {"error", ge::ToInt(err)},
                                         {"message", message},
                                         {"config", configPath}};
            std::printf("%s\n", fail.dump(2).c_str());
            ge::CrashHandler::Uninstall();
            ge::log::Logger::Get().Shutdown();
            return 1;
        }
    } else {
        const bool looksLikeName = !arg.empty() && arg.find('/') == std::string::npos &&
                                   arg.find('\\') == std::string::npos;
        config = ge::BuildPipeline::DefaultConfigForProject(projectRoot,
                                                            looksLikeName ? arg : std::string());
        if (config.name == "MyGame" && looksLikeName) config.name = arg;
        config.NormalizeAndValidate(nullptr);
    }

    ge::BuildResult result;
    ge::BuildPipeline::Export(config, projectRoot, result);
    const nlohmann::json summary = result.ToJson();
    std::printf("%s\n", summary.dump(2).c_str());
    GE_INFOF("build", ge::ErrorCode::Ok, "Export mode finished: ok=%d log='%s'",
             result.ok ? 1 : 0, result.logPath.c_str());
    ge::CrashHandler::Uninstall();
    ge::log::Logger::Get().Shutdown();
    return result.ok ? 0 : 1;
}

} // namespace

int main(int argc, char** argv) {
    SDL_SetMainReady();

    const ge::AppOptions opts = ge::ParseCommandLine(argc, argv);
    const char* argv0 = argc > 0 && argv[0] != nullptr ? argv[0] : ".";

    if (opts.showHelp) {
        std::printf("%s\n", ge::UsageText().c_str());
        return 0;
    }
    if (opts.showVersion) {
        std::printf("%s v%s - %s\n", ge::kEngineName, ge::kEngineVersion, ge::kEngineTagline);
        return 0;
    }
    if (opts.crashTest) {
        return RunCrashTest(argv0);
    }
    if (!opts.exportTemplate.empty()) {
        return RunExportMode(opts, argv0);
    }
    if (opts.benchmark) {
        return RunBenchmarkMode(opts, argv0);
    }
    if (!opts.runLuaPath.empty()) {
        // Headless Lua eval used by the MCP server / AI tooling: initialize modules, run the
        // requested chunk in the global environment, print a machine-readable result marker
        // and exit without entering the render loop.
        ge::Application app(opts);
        ge::RegisterDefaultEngineModules(app);
        ge::RegisterScriptingModule(app);
        if (!app.Initialize(argv0)) {
            std::printf("GE_LUA_RESULT ok=0\nGE_LUA_ERROR application initialization failed\n");
            ge::log::Logger::Get().Shutdown();
            return 1;
        }
        bool ok = false;
        std::string err;
        // Scene-aware Lua eval: step one deterministic frame so SceneModule loads the project
        // start scene and ScriptModule attaches it to LuaVM (ge.get_root / ge.spawn_prefab work).
        const bool sceneWarmup = opts.runLuaWithScene || opts.runLuaFrames > 0;
        if (sceneWarmup) app.StepFrame(0.0f);
        if (auto* scripts = app.FindModule<ge::ScriptModule>()) {
            ok = scripts->GetVM().RunFile(opts.runLuaPath);
            err = scripts->GetVM().LastError();
        } else {
            err = "ScriptModule unavailable";
        }
        // Optional post-script frames: lets timers, node scripts and physics advance so a single
        // MCP lua_eval call can drive and observe real gameplay state without QA hooks.
        for (int i = 0; ok && i < opts.runLuaFrames; ++i) app.StepFrame(0.0f);
        std::printf("GE_LUA_RESULT ok=%d\n", ok ? 1 : 0);
        if (!ok && !err.empty()) std::printf("GE_LUA_ERROR %s\n", err.c_str());
        ge::log::Logger::Get().Shutdown();
        return ok ? 0 : 1;
    }
#if defined(GE_ENABLE_TESTS) && GE_ENABLE_TESTS
    if (opts.runTests) {
        return RunTestsMode(opts, argv0);
    }
#endif

    ge::Application app(opts);
    ge::RegisterDefaultEngineModules(app);
    ge::RegisterScriptingModule(app);
    ge::RegisterBlueprintModule(app);
    if (!opts.noEditor) {
        ge::editor::RegisterEditorShell(app);
        ge::editor::RegisterEditorModules(app);
    }
    if (!app.Initialize(argv0)) {
        return 1;
    }
    const int rc = app.Run();
    ge::log::Logger::Get().Shutdown();
    return rc;
}
