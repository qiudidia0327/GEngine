// GEngine-CLI unit tests (suite=cli).
// Core logic is compiled into ge_build (see cmake/modules/module_cli.cmake),
// so these tests link directly into GEEditor. No external processes are
// spawned: the process runner is injected with a fake.

#include "GE_Test.h"

#include "cli/CliCore.h"
#include "core/Version.h"

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <sstream>

namespace fs = std::filesystem;

namespace {

std::string MakeTempDir(const std::string& tag) {
    static int s_counter = 0;
    const fs::path base = fs::temp_directory_path();
    const fs::path p = base / ("ge_cli_test_" + tag + "_" +
                               std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()) +
                               "_" + std::to_string(++s_counter));
    std::error_code ec;
    fs::remove_all(p, ec);
    fs::create_directories(p, ec);
    return p.generic_string();
}

void RemoveDir(const std::string& p) {
    std::error_code ec;
    fs::remove_all(p, ec);
}

std::string TestRoot() {
    const std::string exe = ge::cli::CurrentExePath();
    const std::string cwd = fs::current_path().generic_string();
    const char* env = std::getenv("GE_ENGINE_ROOT");
    return ge::cli::LocateRepoRoot(exe, env ? env : "", cwd);
}

// Context with captured output and a fake process runner.
struct Captured {
    std::ostringstream out;
    std::ostringstream err;
    ge::cli::CliContext ctx;
    std::vector<std::vector<std::string>> calls;

    ge::cli::ProcessResult FakeRunner(const std::vector<std::string>& argv,
                                     const std::string& /*workDir*/, int /*timeoutMs*/,
                                     const std::function<void(const std::string&)>& cb) {
        calls.push_back(argv);
        if (cb) cb("fake output line");
        ge::cli::ProcessResult r;
        r.launched = true;
        r.exitCode = 0;
        r.output = "fake output line\n";
        return r;
    }

    Captured() {
        ctx.out = &out;
        ctx.err = &err;
        ctx.runner = [this](const std::vector<std::string>& argv, const std::string& wd, int to,
                            const std::function<void(const std::string&)>& cb) {
            return FakeRunner(argv, wd, to, cb);
        };
    }
};

bool Contains(const std::vector<std::string>& v, const std::string& needle) {
    return std::find(v.begin(), v.end(), needle) != v.end();
}

bool ContainsSubstr(const std::vector<std::string>& v, const std::string& needle) {
    for (const std::string& s : v) {
        if (s.find(needle) != std::string::npos) return true;
    }
    return false;
}

} // namespace

GE_TEST(cli, parse_basic) {
    const ge::cli::ParsedArgs a = ge::cli::ParseArgs({"GEngine-CLI.exe", "version", "--json"});
    GE_CHECK(a.ok);
    GE_CHECK_EQ(a.command, std::string("version"));
    GE_CHECK(a.json);
}

GE_TEST(cli, parse_unknown_option) {
    const ge::cli::ParsedArgs a = ge::cli::ParseArgs({"GEngine-CLI.exe", "run", "--bogus"});
    GE_CHECK_FALSE(a.ok);
    GE_CHECK(!a.error.empty());
}

GE_TEST(cli, parse_value_and_bool_options) {
    const ge::cli::ParsedArgs a =
        ge::cli::ParseArgs({"GEngine-CLI.exe", "init", "Proj", "--template", "fps_target", "--force"});
    GE_CHECK(a.ok);
    GE_CHECK_EQ(a.positional.size(), 1u);
    GE_CHECK_EQ(a.positional[0], std::string("Proj"));
    GE_CHECK_EQ(a.opt("--template"), std::string("fps_target"));
    GE_CHECK(a.flag("--force"));
}

GE_TEST(cli, parse_dashdash_extra) {
    const ge::cli::ParsedArgs a = ge::cli::ParseArgs({"GEngine-CLI.exe", "run", "--", "--foo", "bar"});
    GE_CHECK_EQ(a.extra.size(), 2u);
    GE_CHECK_EQ(a.extra[0], std::string("--foo"));
    GE_CHECK_EQ(a.extra[1], std::string("bar"));
}

GE_TEST(cli, version_output) {
    const std::string root = TestRoot();

    Captured human;
    human.ctx.repoRoot = root;
    int rc = ge::cli::Dispatch(ge::cli::ParseArgs({"GEngine-CLI.exe", "version"}), human.ctx);
    GE_CHECK_EQ(rc, 0);
    const std::string hs = human.out.str();
    GE_CHECK(hs.find("GEngine-CLI") != std::string::npos);
    GE_CHECK(hs.find(ge::kEngineVersion) != std::string::npos);
    GE_CHECK(hs.find(ge::kEngineName) != std::string::npos);

    Captured json;
    json.ctx.repoRoot = root;
    rc = ge::cli::Dispatch(ge::cli::ParseArgs({"GEngine-CLI.exe", "version", "--json"}), json.ctx);
    GE_CHECK_EQ(rc, 0);
    const nlohmann::json j = nlohmann::json::parse(json.out.str());
    GE_CHECK_EQ(j["engineVersion"].get<std::string>(), std::string(ge::kEngineVersion));
    GE_CHECK_EQ(j["engineName"].get<std::string>(), std::string(ge::kEngineName));
    GE_CHECK_EQ(j["cliVersion"].get<std::string>(), std::string("4.2.0"));
}

GE_TEST(cli, template_list) {
    const std::string root = TestRoot();
    const std::vector<std::string> names = ge::cli::ListTemplates(root);
    GE_CHECK_GE(names.size(), 5u);

    Captured cap;
    cap.ctx.repoRoot = root;
    const int rc = ge::cli::Dispatch(ge::cli::ParseArgs({"GEngine-CLI.exe", "template", "list"}), cap.ctx);
    GE_CHECK_EQ(rc, 0);
    const std::string out = cap.out.str();
    GE_CHECK(out.find("blank") != std::string::npos);
    GE_CHECK(out.find("zombie_rogue") != std::string::npos);
}

GE_TEST(cli, init_temp_project) {
    const std::string root = TestRoot();
    const std::string tmp = MakeTempDir("init");
    const std::string target = tmp + "/NewProj";

    Captured ok;
    ok.ctx.repoRoot = root;
    ok.ctx.cwd = tmp;
    int rc = ge::cli::Dispatch(
        ge::cli::ParseArgs({"GEngine-CLI.exe", "init", target, "--template", "blank", "--json"}), ok.ctx);
    GE_CHECK_EQ(rc, 0);
    GE_CHECK(fs::exists(target + "/project.geproj"));

    // Non-empty target without --force must fail.
    {
        std::ofstream marker(target + "/marker.txt");
        marker << "x";
    }
    Captured noForce;
    noForce.ctx.repoRoot = root;
    noForce.ctx.cwd = tmp;
    rc = ge::cli::Dispatch(
        ge::cli::ParseArgs({"GEngine-CLI.exe", "init", target, "--template", "blank"}), noForce.ctx);
    GE_CHECK_NE(rc, 0);

    // --force merges/overwrites and succeeds.
    Captured forced;
    forced.ctx.repoRoot = root;
    forced.ctx.cwd = tmp;
    rc = ge::cli::Dispatch(
        ge::cli::ParseArgs({"GEngine-CLI.exe", "init", target, "--template", "blank", "--force"}),
        forced.ctx);
    GE_CHECK_EQ(rc, 0);
    GE_CHECK(fs::exists(target + "/project.geproj"));

    RemoveDir(tmp);
}

GE_TEST(cli, doctor_temp_root_structure) {
    const std::string tmp = MakeTempDir("doctor");

    // No runner => python check skipped; temp root lacks templates/exes => FAIL.
    const ge::cli::DoctorReport rep = ge::cli::RunDoctor(tmp, "", tmp, nullptr);
    GE_CHECK(rep.hasFail);
    GE_CHECK_GE(rep.checks.size(), 5u);
    const nlohmann::json j = rep.ToJson();
    GE_CHECK(j.contains("checks"));
    GE_CHECK_EQ(j["summary"]["fail"].get<int>(), rep.failCount);

    Captured cap;
    cap.ctx.repoRoot = tmp;
    cap.ctx.exeDir = "";
    cap.ctx.cwd = tmp;
    const int rc = ge::cli::Dispatch(
        ge::cli::ParseArgs({"GEngine-CLI.exe", "doctor", "--json"}), cap.ctx);
    GE_CHECK_EQ(rc, 1);
    GE_CHECK(cap.out.str().find("\"checks\"") != std::string::npos);

    RemoveDir(tmp);
}

GE_TEST(cli, trace_aggregate) {
    const std::string tmp = MakeTempDir("trace");
    const std::string tracePath = tmp + "/trace.json";
    {
        std::ofstream f(tracePath);
        f << R"({"traceEvents":[
          {"ph":"X","name":"Update","tid":"1","ts":1000,"dur":5000,"args":{"file":"src/a.cpp","line":"10"}},
          {"ph":"X","name":"Update","tid":"1","ts":2000,"dur":3000,"args":{"file":"src/a.cpp","line":"10"}},
          {"ph":"X","name":"Render","tid":"2","ts":1500,"dur":1000,"args":{"file":"src/b.cpp","line":"20"}},
          {"ph":"M","name":"thread_name","tid":"2","args":{"name":"RenderThread"}}
        ]})";
    }

    const ge::cli::TraceAggregate agg = ge::cli::LoadTraceFile(tracePath, 5, true);
    GE_CHECK(agg.ok);
    GE_CHECK_EQ(agg.eventCount, 3LL);
    GE_CHECK_EQ(agg.top.size(), 2u);
    GE_CHECK_EQ(agg.top[0].name, std::string("Update"));
    GE_CHECK_EQ(agg.top[0].totalUs, 8000LL);
    GE_CHECK_EQ(agg.top[0].count, 2LL);
    GE_CHECK_EQ(agg.top[0].file, std::string("src/a.cpp"));
    GE_CHECK_EQ(agg.top[0].line, std::string("10"));
    GE_CHECK_EQ(agg.threads.size(), 2u);
    bool foundThreadName = false;
    for (const ge::cli::TraceThread& t : agg.threads) {
        if (t.tid == "2" && t.name == "RenderThread") foundThreadName = true;
    }
    GE_CHECK(foundThreadName);
    GE_CHECK(agg.ToJson().contains("top"));

    RemoveDir(tmp);
}

GE_TEST(cli, import_parameter_parsing) {
    const ge::cli::ParsedArgs a = ge::cli::ParseArgs(
        {"GEngine-CLI.exe", "import", "a.png", "--project", "P", "--dest", "tex",
         "--slice", "128x128", "--json"});
    GE_CHECK(a.ok);
    GE_CHECK_EQ(a.command, std::string("import"));
    GE_CHECK_EQ(a.positional[0], std::string("a.png"));
    GE_CHECK_EQ(a.opt("--project"), std::string("P"));
    GE_CHECK_EQ(a.opt("--dest"), std::string("tex"));
    GE_CHECK_EQ(a.opt("--slice"), std::string("128x128"));
    GE_CHECK(a.json);
}

GE_TEST(cli, mcp_command_assembly_with_fake_runner) {
    const std::string root = TestRoot();

    Captured cap;
    cap.ctx.repoRoot = root;
    const int rc = ge::cli::Dispatch(
        ge::cli::ParseArgs({"GEngine-CLI.exe", "mcp", "status", "--json"}), cap.ctx);
    GE_CHECK_EQ(rc, 0);
    GE_CHECK_GE(cap.calls.size(), 1u);
    const std::vector<std::string>& statusArgv = cap.calls[0];
    GE_CHECK(Contains(statusArgv, "tools/mcp/ge_mcp.py"));
    GE_CHECK(Contains(statusArgv, "--status"));
    GE_CHECK(Contains(statusArgv, "--json"));

    const std::vector<std::string> install = ge::cli::BuildMcpInstallArgs(
        ge::cli::ParseArgs({"GEngine-CLI.exe", "mcp", "install", "--client", "doubao", "--dry-run"}),
        root, root + "/scripts/install_mcp.ps1");
    GE_CHECK(ContainsSubstr(install, "install_mcp.ps1"));
    GE_CHECK(Contains(install, "-Client"));
    GE_CHECK(Contains(install, "doubao"));
    GE_CHECK(Contains(install, "-DryRun"));
    GE_CHECK(Contains(install, "-ProjectRoot"));
    GE_CHECK(Contains(install, root));

    const std::vector<std::string> start = ge::cli::BuildMcpStartArgs(
        ge::cli::ParseArgs({"GEngine-CLI.exe", "mcp", "start", "--port", "9000"}),
        root + "/scripts/start_mcp_http.ps1");
    GE_CHECK(Contains(start, "-Port"));
    GE_CHECK(Contains(start, "9000"));

    const std::vector<std::string> stop =
        ge::cli::BuildMcpStopArgs(root + "/scripts/start_mcp_http.ps1");
    GE_CHECK(Contains(stop, "-Stop"));

    const std::vector<std::string> listClients =
        ge::cli::BuildMcpListClientsArgs(root + "/scripts/install_mcp.ps1");
    GE_CHECK(Contains(listClients, "-ListClients"));
}

GE_TEST(cli, run_and_test_arg_builders) {
    const std::vector<std::string> run = ge::cli::BuildRunArgs(
        ge::cli::ParseArgs({"GEngine-CLI.exe", "run", "--project", "P", "--scene", "S",
                            "--renderer", "vulkan", "--frames", "60", "--headless"}));
    GE_CHECK(Contains(run, "--headless"));
    GE_CHECK(Contains(run, "--no-agent"));
    GE_CHECK(Contains(run, "--project"));
    GE_CHECK(Contains(run, "vulkan"));
    GE_CHECK(Contains(run, "60"));

    const std::vector<std::string> test = ge::cli::BuildTestArgs(
        ge::cli::ParseArgs({"GEngine-CLI.exe", "test", "animation.", "--timeout", "45"}));
    GE_CHECK(Contains(test, "--run-tests"));
    GE_CHECK(Contains(test, "animation."));
    GE_CHECK(Contains(test, "--test-timeout"));
    GE_CHECK(Contains(test, "45"));
    GE_CHECK(Contains(test, "--no-agent"));

    const std::vector<std::string> bench = ge::cli::BuildTestArgs(
        ge::cli::ParseArgs({"GEngine-CLI.exe", "test", "--benchmark"}));
    GE_CHECK(Contains(bench, "--benchmark"));
    GE_CHECK(!Contains(bench, "--run-tests"));
}

GE_TEST(cli, locate_repo_root) {
    const std::string root = TestRoot();
    GE_CHECK(!root.empty());

    // Exe path walk-up: build_agent/bin/GEngine-CLI.exe -> repo root.
    const std::string viaExe =
        ge::cli::LocateRepoRoot(root + "/build_agent/bin/GEngine-CLI.exe", "", root);
    GE_CHECK_EQ(viaExe, root);

    // GE_ENGINE_ROOT override.
    const char* oldEnv = std::getenv("GE_ENGINE_ROOT");
#if defined(_WIN32)
    _putenv_s("GE_ENGINE_ROOT", root.c_str());
#else
    setenv("GE_ENGINE_ROOT", root.c_str(), 1);
#endif
    const std::string viaEnv = ge::cli::LocateRepoRoot("", "", root);
    GE_CHECK_EQ(viaEnv, root);
#if defined(_WIN32)
    if (oldEnv) _putenv_s("GE_ENGINE_ROOT", oldEnv);
    else _putenv_s("GE_ENGINE_ROOT", "");
#else
    if (oldEnv) setenv("GE_ENGINE_ROOT", oldEnv, 1);
    else unsetenv("GE_ENGINE_ROOT");
#endif
}

GE_TEST(cli, help_text) {
    GE_CHECK(ge::cli::HelpText("").find("doctor") != std::string::npos);
    GE_CHECK(ge::cli::HelpText("").find("交互模式") != std::string::npos);
    GE_CHECK(ge::cli::HelpText("").find("不是 AI 客户端") != std::string::npos);
    GE_CHECK(ge::cli::HelpText("trace").find("--top") != std::string::npos);
    GE_CHECK(ge::cli::HelpText("mcp").find("list-clients") != std::string::npos);
    GE_CHECK(ge::cli::HelpText("not_a_command").find("未知命令") != std::string::npos);
}
