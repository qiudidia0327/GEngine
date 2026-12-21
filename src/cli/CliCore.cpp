#include "cli/CliCore.h"

#include "build/AssetImport.h"
#include "core/CommandLine.h"
#include "core/Version.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <regex>
#include <sstream>
#include <tuple>
#include <type_traits>

namespace fs = std::filesystem;

namespace ge::cli {

#ifndef GE_CLI_VERSION
#define GE_CLI_VERSION "4.2.0"
#endif
#ifndef GE_CLI_BUILD_TYPE
#define GE_CLI_BUILD_TYPE "Unknown"
#endif

namespace {

using RunnerFn = std::function<ProcessResult(
    const std::vector<std::string>&, const std::string&, int,
    const std::function<void(const std::string&)>&)>;

std::string Join(const std::vector<std::string>& v, const std::string& sep) {
    std::ostringstream os;
    for (size_t i = 0; i < v.size(); ++i) {
        if (i) os << sep;
        os << v[i];
    }
    return os.str();
}

std::string Trim(const std::string& s) {
    const size_t a = s.find_first_not_of(" \t\r\n");
    if (a == std::string::npos) return "";
    const size_t b = s.find_last_not_of(" \t\r\n");
    return s.substr(a, b - a + 1);
}

std::string ToLower(std::string s) {
    for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

std::string ReadFileText(const std::string& path) {
    std::ifstream f(path, std::ios::binary);
    std::ostringstream ss;
    ss << f.rdbuf();
    return ss.str();
}

std::string AbsPath(const std::string& p, const std::string& cwd) {
    std::error_code ec;
    fs::path path(p);
    if (path.is_relative()) {
        fs::path base = cwd.empty() ? fs::current_path(ec) : fs::path(cwd);
        path = base / path;
    }
    return fs::absolute(path).lexically_normal().generic_string();
}

bool IsOptionToken(const std::string& t) {
    return t.size() > 1 && t[0] == '-';
}

std::string JsonFieldStr(const nlohmann::json& j, const char* key, const std::string& def = "") {
    if (!j.is_object() || !j.contains(key)) return def;
    const nlohmann::json& v = j[key];
    if (v.is_string()) return v.get<std::string>();
    if (v.is_number_integer()) return std::to_string(v.get<long long>());
    if (v.is_number_unsigned()) return std::to_string(v.get<unsigned long long>());
    return def;
}

std::ostream& Out(CliContext& ctx) { return ctx.out ? *ctx.out : std::cout; }
std::ostream& Err(CliContext& ctx) { return ctx.err ? *ctx.err : std::cerr; }

void PrintJson(CliContext& ctx, const nlohmann::json& j) { Out(ctx) << j.dump(2) << '\n'; }

// Runs a child process, streaming output line-by-line to ctx.out.
// timeoutMs < 0 => use ctx.timeoutMs; timeoutMs == 0 => wait indefinitely.
int RunAndStream(CliContext& ctx, const std::vector<std::string>& argv, const std::string& workDir,
                 int timeoutMs = -1) {
    if (!ctx.runner) {
        Err(ctx) << "错误: 未配置进程运行器\n";
        return 1;
    }
    const int effectiveTimeout = timeoutMs < 0 ? ctx.timeoutMs : timeoutMs;
    auto cb = [&](const std::string& line) {
        Out(ctx) << line << '\n';
        if (ctx.out) ctx.out->flush();
    };
    ProcessResult r = ctx.runner(argv, workDir, effectiveTimeout, cb);
    if (!r.launched) {
        Err(ctx) << "错误: 无法启动进程 " << (argv.empty() ? std::string("") : argv[0])
                 << ": " << r.error << "\n";
        return 1;
    }
    return r.exitCode;
}

ProcessResult RunCapture(CliContext& ctx, const std::vector<std::string>& argv,
                         const std::string& workDir) {
    if (!ctx.runner) return ProcessResult{};
    return ctx.runner(argv, workDir, ctx.timeoutMs, nullptr);
}

std::tuple<int, int, int> ParseSummary(const std::string& output) {
    std::regex re(R"(\[SUMMARY\]\s*total=(\d+)\s+passed=(\d+)\s+failed=(\d+))");
    std::smatch m;
    if (std::regex_search(output, m, re)) {
        return {std::stoi(m[1].str()), std::stoi(m[2].str()), std::stoi(m[3].str())};
    }
    return {-1, -1, -1};
}

std::string CompilerString() {
#if defined(__clang__)
    return "Clang " + std::to_string(__clang_major__) + "." + std::to_string(__clang_minor__);
#elif defined(__GNUC__)
    return "GCC " + std::to_string(__GNUC__) + "." + std::to_string(__GNUC_MINOR__) +
           "." + std::to_string(__GNUC_PATCHLEVEL__);
#elif defined(_MSC_VER)
    return "MSVC " + std::to_string(_MSC_VER);
#else
    return "unknown";
#endif
}

std::string PlatformString() {
#if defined(GE_PLATFORM_WINDOWS)
    return "Windows";
#elif defined(GE_PLATFORM_LINUX)
    return "Linux";
#else
    return "unknown";
#endif
}

} // namespace

// ---------------------------------------------------------------------------
// ParsedArgs
// ---------------------------------------------------------------------------

bool ParsedArgs::flag(const std::string& key) const {
    return options.find(key) != options.end();
}

std::string ParsedArgs::opt(const std::string& key, const std::string& fallback) const {
    auto it = options.find(key);
    return it == options.end() ? fallback : it->second;
}

ParsedArgs ParseArgs(const std::vector<std::string>& argv) {
    ParsedArgs args;
    static const std::vector<std::string> kValueOptions = {
        "--template", "--root", "--project", "--scene", "--renderer", "--frames",
        "--timeout", "--out", "--dest", "--slice", "--file", "--top", "--port",
        "--client", "--lua-frames"};
    static const std::vector<std::string> kBoolOptions = {
        "--json", "--force", "--headless", "--editor", "--benchmark", "--with-scene",
        "--dry-run", "--restart", "--stop", "--threads", "--help", "-h", "--version",
        "--offscreen"};

    auto isValueOption = [&](const std::string& k) {
        return std::find(kValueOptions.begin(), kValueOptions.end(), k) != kValueOptions.end();
    };
    auto isBoolOption = [&](const std::string& k) {
        return std::find(kBoolOptions.begin(), kBoolOptions.end(), k) != kBoolOptions.end();
    };

    for (size_t i = 1; i < argv.size(); ++i) {
        const std::string a = argv[i];
        if (a == "--") {
            for (++i; i < argv.size(); ++i) args.extra.push_back(argv[i]);
            break;
        }
        if (a == "--help" || a == "-h") {
            args.help = true;
            continue;
        }
        if (a == "--version") {
            args.version = true;
            continue;
        }
        if (a.rfind("--", 0) == 0) {
            std::string key = a;
            std::string value;
            const size_t eq = a.find('=');
            const bool hasEq = eq != std::string::npos;
            if (hasEq) {
                key = a.substr(0, eq);
                value = a.substr(eq + 1);
            }
            if (isBoolOption(key)) {
                args.options[key] = "1";
                continue;
            }
            if (isValueOption(key)) {
                if (hasEq) {
                    args.options[key] = value;
                } else if (i + 1 < argv.size() && !IsOptionToken(argv[i + 1])) {
                    args.options[key] = argv[++i];
                } else {
                    args.ok = false;
                    args.error = "选项 " + key + " 缺少参数值";
                    return args;
                }
                continue;
            }
            args.ok = false;
            args.error = "未知选项: " + a + "（运行 GEngine-CLI help 查看用法）";
            return args;
        }
        if (a.size() > 1 && a[0] == '-') {
            args.ok = false;
            args.error = "未知选项: " + a + "（运行 GEngine-CLI help 查看用法）";
            return args;
        }
        if (args.command.empty()) args.command = a;
        else args.positional.push_back(a);
    }
    args.json = args.flag("--json");
    return args;
}

ParsedArgs ParseArgs(int argc, char** argv) {
    std::vector<std::string> tokens;
    tokens.reserve(static_cast<size_t>(argc));
    for (int i = 0; i < argc; ++i) tokens.emplace_back(argv[i] ? argv[i] : "");
    return ParseArgs(tokens);
}

// ---------------------------------------------------------------------------
// Path helpers
// ---------------------------------------------------------------------------

std::string ExeDir(const std::string& exePath) {
    if (exePath.empty()) return ".";
    std::error_code ec;
    fs::path p(exePath);
    if (p.has_parent_path()) return p.parent_path().generic_string();
    return ".";
}

bool LooksLikeRepoRoot(const std::string& dir) {
    std::error_code ec;
    if (dir.empty() || !fs::is_directory(fs::path(dir) / "templates", ec)) return false;
    return fs::exists(fs::path(dir) / "CMakeLists.txt", ec) ||
           fs::exists(fs::path(dir) / "tools" / "mcp" / "ge_mcp.py", ec);
}

std::string LocateRepoRoot(const std::string& exePath, const std::string& envRoot,
                           const std::string& cwd) {
    auto tryWalk = [](const fs::path& start) -> std::string {
        std::error_code ec;
        if (start.empty()) return "";
        fs::path d = fs::absolute(start, ec);
        for (int up = 0; up < 8; ++up) {
            if (LooksLikeRepoRoot(d.generic_string())) return d.generic_string();
            fs::path parent = d.parent_path();
            if (parent == d) break;
            d = parent;
        }
        return "";
    };

    if (!envRoot.empty()) {
        std::string r = tryWalk(fs::path(envRoot));
        if (!r.empty()) return r;
    }
    if (!exePath.empty()) {
        std::error_code ec;
        fs::path exe(exePath);
        if (fs::exists(exe, ec)) {
            std::string r = tryWalk(exe.parent_path());
            if (!r.empty()) return r;
        }
    }
    if (!cwd.empty()) {
        std::string r = tryWalk(fs::path(cwd));
        if (!r.empty()) return r;
    }
    if (!envRoot.empty()) return fs::absolute(fs::path(envRoot)).generic_string();
    if (!cwd.empty()) return fs::absolute(fs::path(cwd)).generic_string();
    return ".";
}

std::vector<std::string> ListTemplates(const std::string& root) {
    std::vector<std::string> names;
    std::error_code ec;
    fs::path dir = fs::path(root) / "templates";
    if (!fs::is_directory(dir, ec)) return names;
    for (const auto& entry : fs::directory_iterator(dir, ec)) {
        if (entry.is_directory()) names.push_back(entry.path().filename().string());
    }
    std::sort(names.begin(), names.end());
    return names;
}

std::string FindEngineExe(const std::string& root, const std::string& exeDir,
                          const std::string& exeName) {
    std::vector<fs::path> candidates;
    if (!exeDir.empty()) {
        candidates.push_back(fs::path(exeDir) / exeName);
        candidates.push_back(fs::path(exeDir) / ".." / exeName);
    }
    candidates.push_back(fs::path(root) / "build_agent" / "bin" / exeName);
    candidates.push_back(fs::path(root) / "build" / "bin" / exeName);
    candidates.push_back(fs::path(root) / "dist" / exeName);
    candidates.push_back(fs::path(root) / exeName);
    std::error_code ec;
    for (const fs::path& c : candidates) {
        if (fs::exists(c, ec)) return fs::absolute(c).lexically_normal().generic_string();
    }
    return "";
}

std::string FindPython() {
    const char* env = std::getenv("GE_PYTHON_EXE");
    if (env && *env) return env;
    return "python";
}

// ---------------------------------------------------------------------------
// Trace aggregation
// ---------------------------------------------------------------------------

TraceAggregate AggregateTraceJson(const nlohmann::json& doc, int topN, bool includeThreads) {
    TraceAggregate agg;
    const nlohmann::json* events = nullptr;
    if (doc.is_object() && doc.contains("traceEvents") && doc["traceEvents"].is_array()) {
        events = &doc["traceEvents"];
    } else if (doc.is_array()) {
        events = &doc;
    } else {
        agg.error = "trace JSON 缺少 traceEvents 数组";
        return agg;
    }

    struct HotspotAcc {
        long long totalUs = 0;
        long long count = 0;
        long long maxUs = 0;
    };
    struct ThreadAcc {
        long long events = 0;
        long long totalUs = 0;
        std::string name;
    };

    std::map<std::string, HotspotAcc> hotspots;
    std::map<std::string, ThreadAcc> threads;
    std::map<std::string, std::string> threadNames;
    long long minTs = 0;
    long long maxEnd = 0;
    bool haveTs = false;

    for (const auto& ev : *events) {
        if (!ev.is_object()) continue;
        const std::string ph = JsonFieldStr(ev, "ph");
        const std::string tid = JsonFieldStr(ev, "tid", "0");
        if (ph == "M") {
            const std::string name = JsonFieldStr(ev, "name");
            if (name == "thread_name" && ev.contains("args") && ev["args"].is_object()) {
                threadNames[tid] = JsonFieldStr(ev["args"], "name");
            }
            continue;
        }
        if (ph != "X" || !ev.contains("dur") || !ev["dur"].is_number()) continue;

        const long long ts = ev.value("ts", 0LL);
        const long long dur = static_cast<long long>(ev.value("dur", 0.0));
        const std::string name = JsonFieldStr(ev, "name", "(unnamed)");
        std::string file;
        std::string line;
        if (ev.contains("args") && ev["args"].is_object()) {
            file = JsonFieldStr(ev["args"], "file");
            line = JsonFieldStr(ev["args"], "line");
        }

        agg.eventCount++;
        if (!haveTs) { minTs = ts; maxEnd = ts + dur; haveTs = true; }
        else { minTs = std::min(minTs, ts); maxEnd = std::max(maxEnd, ts + dur); }

        ThreadAcc& th = threads[tid];
        th.events++;
        th.totalUs += dur;

        const std::string key = name + "\x1f" + file + "\x1f" + line;
        HotspotAcc& h = hotspots[key];
        h.totalUs += dur;
        h.count++;
        h.maxUs = std::max(h.maxUs, dur);
    }

    if (haveTs) agg.spanUs = std::max(0LL, maxEnd - minTs);

    for (const auto& [tid, th] : threads) {
        TraceThread tt;
        tt.tid = tid;
        tt.name = threadNames.count(tid) ? threadNames[tid] : tid;
        tt.events = th.events;
        tt.totalUs = th.totalUs;
        agg.threads.push_back(tt);
    }
    std::sort(agg.threads.begin(), agg.threads.end(),
              [](const TraceThread& a, const TraceThread& b) { return a.totalUs > b.totalUs; });
    if (!includeThreads) agg.threads.clear();

    for (const auto& [key, h] : hotspots) {
        TraceHotspot hotspot;
        const size_t p1 = key.find('\x1f');
        const size_t p2 = p1 == std::string::npos ? std::string::npos : key.find('\x1f', p1 + 1);
        hotspot.name = p1 == std::string::npos ? key : key.substr(0, p1);
        if (p1 != std::string::npos && p2 != std::string::npos) {
            hotspot.file = key.substr(p1 + 1, p2 - p1 - 1);
            hotspot.line = key.substr(p2 + 1);
        }
        hotspot.totalUs = h.totalUs;
        hotspot.count = h.count;
        hotspot.maxUs = h.maxUs;
        agg.top.push_back(hotspot);
    }
    std::sort(agg.top.begin(), agg.top.end(),
              [](const TraceHotspot& a, const TraceHotspot& b) { return a.totalUs > b.totalUs; });
    if (topN > 0 && static_cast<int>(agg.top.size()) > topN) agg.top.resize(static_cast<size_t>(topN));

    agg.ok = true;
    return agg;
}

TraceAggregate LoadTraceFile(const std::string& path, int topN, bool includeThreads) {
    TraceAggregate agg;
    agg.file = path;
    std::ifstream f(path, std::ios::binary);
    if (!f) {
        agg.error = "无法打开 trace 文件: " + path;
        return agg;
    }
    std::ostringstream ss;
    ss << f.rdbuf();
    nlohmann::json doc;
    try {
        doc = nlohmann::json::parse(ss.str());
    } catch (const std::exception& e) {
        agg.error = std::string("trace JSON 解析失败: ") + e.what();
        return agg;
    }
    agg = AggregateTraceJson(doc, topN, includeThreads);
    agg.file = path;
    return agg;
}

nlohmann::json TraceAggregate::ToJson() const {
    nlohmann::json j;
    j["ok"] = ok;
    j["file"] = file;
    j["eventCount"] = eventCount;
    j["spanUs"] = spanUs;
    j["spanMs"] = spanUs / 1000.0;
    j["threads"] = nlohmann::json::array();
    for (const TraceThread& t : threads) {
        j["threads"].push_back({{"tid", t.tid}, {"name", t.name},
                                 {"events", t.events}, {"totalUs", t.totalUs},
                                 {"totalMs", t.totalUs / 1000.0}});
    }
    j["top"] = nlohmann::json::array();
    for (const TraceHotspot& h : top) {
        j["top"].push_back({{"name", h.name}, {"file", h.file}, {"line", h.line},
                            {"totalUs", h.totalUs}, {"totalMs", h.totalUs / 1000.0},
                            {"count", h.count}, {"maxUs", h.maxUs}, {"maxMs", h.maxUs / 1000.0}});
    }
    return j;
}

// ---------------------------------------------------------------------------
// Command-line builders
// ---------------------------------------------------------------------------

std::vector<std::string> BuildRunArgs(const ParsedArgs& a) {
    std::vector<std::string> v;
    if (a.flag("--project")) { v.push_back("--project"); v.push_back(a.opt("--project")); }
    if (a.flag("--scene")) { v.push_back("--scene"); v.push_back(a.opt("--scene")); }
    if (a.flag("--renderer")) { v.push_back("--renderer"); v.push_back(a.opt("--renderer", "auto")); }
    if (a.flag("--frames")) { v.push_back("--frames"); v.push_back(a.opt("--frames")); }
    if (a.flag("--headless")) { v.push_back("--headless"); v.push_back("--no-agent"); }
    v.insert(v.end(), a.extra.begin(), a.extra.end());
    return v;
}

std::vector<std::string> BuildTestArgs(const ParsedArgs& a) {
    if (a.flag("--benchmark")) return {"--headless", "--benchmark", "--no-agent"};
    std::vector<std::string> v{"--headless", "--run-tests"};
    if (!a.positional.empty()) v.push_back(a.positional[0]);
    v.push_back("--no-agent");
    if (a.flag("--timeout")) {
        v.push_back("--test-timeout");
        v.push_back(a.opt("--timeout", "30"));
    }
    return v;
}

std::vector<std::string> BuildExportArgs(const ParsedArgs& a) {
    std::vector<std::string> v{"--headless"};
    if (a.flag("--project")) { v.push_back("--project"); v.push_back(a.opt("--project")); }
    v.push_back("--export");
    v.push_back(a.opt("--out", "export"));
    v.push_back("--no-agent");
    return v;
}

std::vector<std::string> BuildLuaArgs(const ParsedArgs& a) {
    std::vector<std::string> v{"--run-lua"};
    if (!a.positional.empty()) v.push_back(a.positional[0]);
    if (a.flag("--project")) { v.push_back("--project"); v.push_back(a.opt("--project")); }
    if (a.flag("--with-scene")) v.push_back("--with-scene");
    if (a.flag("--frames")) { v.push_back("--lua-frames"); v.push_back(a.opt("--frames")); }
    if (a.flag("--headless")) v.push_back("--headless");
    v.push_back("--no-agent");
    return v;
}

std::vector<std::string> BuildMcpStatusArgs(const ParsedArgs& a) {
    std::vector<std::string> v{FindPython(), "tools/mcp/ge_mcp.py", "--status"};
    if (a.json) v.push_back("--json");
    return v;
}

std::vector<std::string> BuildMcpInstallArgs(const ParsedArgs& a, const std::string& root,
                                             const std::string& scriptPath) {
    std::vector<std::string> v{"powershell.exe", "-NoProfile", "-ExecutionPolicy", "Bypass",
                               "-File", scriptPath, "-ProjectRoot", root};
    if (a.flag("--client")) { v.push_back("-Client"); v.push_back(a.opt("--client")); }
    if (a.flag("--dry-run")) v.push_back("-DryRun");
    return v;
}

std::vector<std::string> BuildMcpStartArgs(const ParsedArgs& a, const std::string& scriptPath) {
    std::vector<std::string> v{"powershell.exe", "-NoProfile", "-ExecutionPolicy", "Bypass",
                               "-File", scriptPath};
    if (a.flag("--port")) { v.push_back("-Port"); v.push_back(a.opt("--port", "8765")); }
    if (a.flag("--restart")) v.push_back("-Restart");
    return v;
}

std::vector<std::string> BuildMcpStopArgs(const std::string& scriptPath) {
    return {"powershell.exe", "-NoProfile", "-ExecutionPolicy", "Bypass", "-File", scriptPath, "-Stop"};
}

std::vector<std::string> BuildMcpListClientsArgs(const std::string& scriptPath) {
    return {"powershell.exe", "-NoProfile", "-ExecutionPolicy", "Bypass", "-File", scriptPath,
            "-ListClients"};
}

// ---------------------------------------------------------------------------
// Doctor
// ---------------------------------------------------------------------------

DoctorReport RunDoctor(const std::string& root, const std::string& exeDir,
                       const std::string& cwd, const RunnerFn& runner) {
    DoctorReport report;
    auto add = [&](const std::string& name, const std::string& status, const std::string& detail) {
        report.checks.push_back({name, status, detail});
        if (status == "OK") report.okCount++;
        else if (status == "WARN") report.warnCount++;
        else { report.failCount++; report.hasFail = true; }
    };

    // 1. Engine executables
    const std::string editor = FindEngineExe(root, exeDir, "GEEditor.exe");
    const std::string runtime = FindEngineExe(root, exeDir, "GERuntime.exe");
    if (!editor.empty() && !runtime.empty()) {
        add("引擎可执行文件", "OK", "GEEditor.exe / GERuntime.exe 均已找到");
    } else if (!editor.empty() || !runtime.empty()) {
        add("引擎可执行文件", "WARN",
            std::string("仅找到部分: ") + (editor.empty() ? "GEEditor.exe 缺失 " : "") +
            (runtime.empty() ? "GERuntime.exe 缺失" : ""));
    } else {
        add("引擎可执行文件", "FAIL", "未找到 GEEditor.exe/GERuntime.exe（请先运行 agent_build.ps1 构建）");
    }

    // 2. Engine version
    add("引擎版本", "OK", std::string(ge::kEngineName) + " " + ge::kEngineVersion);

    // 3. Repo root
    if (LooksLikeRepoRoot(root)) {
        add("仓库根定位", "OK", root);
    } else {
        add("仓库根定位", "WARN", "未能确认仓库根标记（templates/ + CMakeLists.txt），当前推断: " + root);
    }

    // 4. templates
    const std::vector<std::string> templates = ListTemplates(root);
    if (!templates.empty()) {
        add("templates 模板目录", "OK", std::to_string(templates.size()) + " 个模板: " + Join(templates, ", "));
    } else {
        add("templates 模板目录", "FAIL", "缺少 templates 目录或目录为空: " + (fs::path(root) / "templates").generic_string());
    }

    // 5. projects
    std::error_code ec;
    if (fs::is_directory(fs::path(root) / "projects", ec)) {
        int count = 0;
        for (const auto& e : fs::directory_iterator(fs::path(root) / "projects", ec)) {
            if (e.is_directory()) count++;
        }
        add("projects 工程目录", "OK", std::to_string(count) + " 个工程");
    } else {
        add("projects 工程目录", "WARN", "缺少 projects 目录（可选）");
    }

    // 6. Python + MCP script
    const bool mcpScript = fs::exists(fs::path(root) / "tools" / "mcp" / "ge_mcp.py", ec);
    std::string pyVersion;
    bool pyOk = false;
    if (runner) {
        ProcessResult py = runner({FindPython(), "--version"}, root, 10000, nullptr);
        pyOk = py.launched && py.exitCode == 0;
        pyVersion = Trim(py.output);
    }
    if (pyOk && mcpScript) {
        add("Python / MCP 脚本", "OK", pyVersion + "；tools/mcp/ge_mcp.py 存在");
    } else if (pyOk) {
        add("Python / MCP 脚本", "WARN", pyVersion + " 可用，但 tools/mcp/ge_mcp.py 缺失");
    } else if (mcpScript) {
        add("Python / MCP 脚本", "FAIL", "tools/mcp/ge_mcp.py 存在，但无法运行 python --version");
    } else {
        add("Python / MCP 脚本", "FAIL", "未找到可用 Python 或 tools/mcp/ge_mcp.py（MCP 功能需要）");
    }

    // 7. MCP HTTP health (optional service)
    if (IsTcpPortOpen("127.0.0.1", 8765, 300)) {
        const std::string health = HttpGet("127.0.0.1", 8765, "/health", 1000);
        if (health.find("200") != std::string::npos || health.find("ok") != std::string::npos) {
            add("MCP HTTP 服务", "OK", "127.0.0.1:8765 健康检查通过");
        } else {
            add("MCP HTTP 服务", "WARN", "8765 端口在监听，但 /health 响应异常");
        }
    } else {
        add("MCP HTTP 服务", "WARN", "未运行（可执行 GEngine-CLI mcp start 启动）");
    }

    // 8. logs writable
    fs::path logsDir = fs::path(root) / "logs";
    fs::create_directories(logsDir, ec);
    fs::path probe = logsDir / (".cli_write_test_" + std::to_string(static_cast<long long>(ge::CurrentProcessId())) + ".tmp");
    std::ofstream probeFile(probe, std::ios::binary | std::ios::trunc);
    if (probeFile.good()) {
        probeFile << "ok";
        probeFile.close();
        std::error_code rmEc;
        fs::remove(probe, rmEc);
        add("logs 目录可写", "OK", logsDir.generic_string());
    } else {
        add("logs 目录可写", "FAIL", "无法写入: " + logsDir.generic_string());
    }

    // 9. assets/i18n
    if (fs::is_directory(fs::path(root) / "assets" / "i18n", ec)) {
        add("assets/i18n 多语言", "OK", "存在");
    } else {
        add("assets/i18n 多语言", "WARN", "缺少 assets/i18n（编辑器多语言资源）");
    }

    (void)cwd;
    return report;
}

nlohmann::json DoctorReport::ToJson() const {
    nlohmann::json j;
    j["summary"] = {{"ok", okCount}, {"warn", warnCount}, {"fail", failCount}};
    j["checks"] = nlohmann::json::array();
    for (const DoctorCheck& c : checks) {
        j["checks"].push_back({{"name", c.name}, {"status", c.status}, {"detail", c.detail}});
    }
    return j;
}

// ---------------------------------------------------------------------------
// Init
// ---------------------------------------------------------------------------

InitResult InitProject(const std::string& root, const std::string& targetDir,
                       const std::string& templateName, bool force) {
    InitResult result;
    result.templateName = templateName;

    fs::path src = fs::path(root) / "templates" / templateName;
    std::error_code ec;
    if (!fs::is_directory(src, ec)) {
        result.error = "模板不存在: " + templateName + "；可用模板: " + Join(ListTemplates(root), ", ");
        return result;
    }

    fs::path target(targetDir);
    if (fs::exists(target, ec)) {
        if (!fs::is_empty(target, ec) && !force) {
            result.error = "目标目录非空: " + target.generic_string() + "（使用 --force 覆盖合并）";
            return result;
        }
    } else {
        fs::create_directories(target, ec);
        if (ec) {
            result.error = "无法创建目标目录: " + ec.message();
            return result;
        }
    }

    fs::copy(src, target, fs::copy_options::recursive | fs::copy_options::overwrite_existing, ec);
    if (ec) {
        result.error = "复制模板失败: " + ec.message();
        return result;
    }

    if (!fs::exists(target / "project.geproj", ec)) {
        result.error = "初始化后未找到 project.geproj";
        return result;
    }

    result.ok = true;
    result.target = target.lexically_normal().generic_string();
    return result;
}

// ---------------------------------------------------------------------------
// Import (SFINAE: works before AssetImport::Import lands)
// ---------------------------------------------------------------------------

template <class T, class = void>
struct HasAssetImportImport : std::false_type {};

template <class T>
struct HasAssetImportImport<T, std::void_t<decltype(
    T::Import(std::declval<const std::string&>(),
              std::declval<const std::string&>(),
              std::declval<const nlohmann::json&>()))>> : std::true_type {};

struct ImportCallResult {
    bool ok = false;
    bool legacy = false;
    std::string importedTo;
    std::string type;
    nlohmann::json issues = nlohmann::json::array();
    nlohmann::json stats = nlohmann::json::object();
};

template <class T>
ImportCallResult DoImport(const std::string& source, const std::string& projectRoot,
                           const std::string& destSubdir, const nlohmann::json& options,
                           std::true_type) {
    ge::ImportReport rep = T::Import(source, projectRoot, options);
    ImportCallResult r;
    r.ok = rep.ok;
    r.legacy = false;
    r.importedTo = !rep.importedTo.empty() ? rep.importedTo
                   : (!rep.assetPath.empty() ? rep.assetPath : rep.absolutePath);
    r.type = rep.type;
    r.stats = rep.stats;
    for (const ge::ImportIssue& iss : rep.issues) {
        r.issues.push_back({{"severity", ge::ImportSeverityName(iss.severity)},
                            {"code", iss.code}, {"message", iss.message},
                            {"suggestion", iss.suggestion}});
    }
    return r;
}

template <class T>
ImportCallResult DoImport(const std::string& source, const std::string& projectRoot,
                         const std::string& destSubdir, const nlohmann::json& options,
                         std::false_type) {
    (void)options;
    ge::ImportReport rep = T::Inspect(source, projectRoot);
    ImportCallResult r;
    r.ok = rep.ok;
    r.legacy = true;
    r.type = rep.type;
    r.stats = rep.stats;
    for (const ge::ImportIssue& iss : rep.issues) {
        r.issues.push_back({{"severity", ge::ImportSeverityName(iss.severity)},
                            {"code", iss.code}, {"message", iss.message},
                            {"suggestion", iss.suggestion}});
    }

    std::string sub = destSubdir;
    if (sub.empty()) {
        if (rep.type == "texture") sub = "textures";
        else if (rep.type == "model") sub = "models";
        else if (rep.type == "audio") sub = "sounds";
        else sub = "imports";
    }
    fs::path destDir = fs::path(projectRoot) / "assets" / sub;
    std::error_code ec;
    fs::create_directories(destDir, ec);
    fs::path srcPath(source);
    fs::path destFile = destDir / srcPath.filename();
    fs::copy_file(srcPath, destFile, fs::copy_options::overwrite_existing, ec);
    if (ec) {
        r.ok = false;
        r.issues.push_back({{"severity", "error"}, {"code", "copy_failed"},
                            {"message", ec.message()}});
        return r;
    }
    r.importedTo = (fs::path("assets") / sub / srcPath.filename()).generic_string();
    return r;
}

// ---------------------------------------------------------------------------
// Commands
// ---------------------------------------------------------------------------

int CmdVersion(const ParsedArgs& args, CliContext& ctx) {
    if (args.json) {
        PrintJson(ctx, {{"cliVersion", GE_CLI_VERSION},
                        {"engineName", ge::kEngineName},
                        {"engineVersion", ge::kEngineVersion},
                        {"buildType", GE_CLI_BUILD_TYPE},
                        {"compiler", CompilerString()},
                        {"platform", PlatformString()}});
        return 0;
    }
    Out(ctx) << "GEngine-CLI " << GE_CLI_VERSION << '\n'
             << "引擎名称: " << ge::kEngineName << '\n'
             << "引擎版本: " << ge::kEngineVersion << '\n'
             << "构建类型: " << GE_CLI_BUILD_TYPE << '\n'
             << "编译器: " << CompilerString() << '\n'
             << "平台: " << PlatformString() << '\n';
    return 0;
}

std::string HelpText(const std::string& command) {
    const std::string general =
        "GEngine-CLI " GE_CLI_VERSION " - GEngine 通用命令行工具（工程/构建/测试/导入/导出/性能诊断）\n"
        "用法: GEngine-CLI <命令> [选项] [--json]\n"
        "说明: 这是命令行工具，没有图形界面，也不是 AI 客户端；请在本终端输入命令，\n"
        "      或直接双击 GEngine-CLI.exe 进入 GEngine> 交互模式（exit 退出）。\n\n"
        "工程与构建:\n"
        "  version                 显示引擎/CLI 版本信息\n"
        "  help [command]          显示帮助（可指定子命令）\n"
        "  doctor                  检查构建/环境健康状态\n"
        "  init <dir> [--template <name>] [--force]\n"
        "                          从模板创建新工程\n"
        "  template list           列出可用模板\n"
        "  template new <name> <dir>  等价于 init --template <name>\n"
        "  run [--project <dir>] [--scene <file>] [--renderer auto|opengl|vulkan]\n"
        "      [--frames N] [--headless] [--editor] [--] <额外参数>\n"
        "                          启动 GERuntime.exe（--editor 用 GEEditor.exe）\n"
        "  test [filter] [--timeout N] [--benchmark] [--json]\n"
        "                          运行 GEEditor 无头单元测试\n"
        "  export [--project <dir>] [--out <name|file.gebuild>]\n"
        "                          无头打包导出工程\n"
        "  lua <script.lua> [--project <dir>] [--frames N] [--with-scene] [--headless]\n"
        "                          无头执行 Lua 脚本\n"
        "  import <file> [--project <dir>] [--dest <subdir>] [--slice WxH] [--json]\n"
        "                          导入资源（AssetImport）\n\n"
        "性能诊断:\n"
        "  trace [--file <path>] [--top N] [--threads] [--json]\n"
        "                          聚合 profiler trace（logs/profiler_trace.json）\n\n"
        "AI / MCP（可选子命令组，仅供 MCP 客户端联动，与上方的引擎命令无关）:\n"
        "  mcp status [--json]     查看 MCP 服务状态\n"
        "  mcp install [--client <name>] [--dry-run]\n"
        "  mcp start [--port N] [--restart] | mcp stop | mcp list-clients\n\n"
        "全局选项: --json 机器可读输出；--help/-h 帮助；--version 版本；--repl/-i 交互模式；\n"
        "          无参数在脚本中显示本帮助，双击时进入交互模式。\n"
        "仓库根定位: GE_ENGINE_ROOT 环境变量 > exe 逐级向上 > 当前目录。\n";

    if (command.empty() || command == "help") return general;

    static const std::map<std::string, std::string> kTopicHelp = {
        {"version", "version: 显示 GEngine-CLI 与引擎版本、构建类型、编译器、平台。\n"
                   "用法: GEngine-CLI version [--json]\n"},
        {"doctor", "doctor: 逐项检查引擎可执行文件、版本、仓库根、templates/projects、\n"
                   "Python/MCP 脚本、MCP HTTP 健康、logs 可写、assets/i18n。\n"
                   "输出 [OK]/[WARN]/[FAIL]；存在 FAIL 时退出码为 1。\n"
                   "用法: GEngine-CLI doctor [--json]\n"},
        {"init", "init: 从 templates/<name> 复制创建新工程。\n"
                 "用法: GEngine-CLI init <dir> [--template blank] [--force] [--json]\n"
                 "目标目录非空且未指定 --force 时拒绝覆盖；创建后校验 project.geproj。\n"},
        {"template", "template list: 列出全部模板；template new <name> <dir>: 创建工程。\n"
                     "用法: GEngine-CLI template list [--json]\n"
                     "      GEngine-CLI template new <name> <dir> [--force] [--json]\n"},
        {"run", "run: 启动 GERuntime.exe（默认）或 GEEditor.exe（--editor），透传输出与退出码。\n"
                "用法: GEngine-CLI run [--project <dir>] [--scene <file>] [--renderer auto|opengl|vulkan]\n"
                "      [--frames N] [--headless] [--editor] [--] <传给引擎的额外参数>\n"
                "--headless 时自动追加 --headless --no-agent。\n"},
        {"test", "test: 运行 GEEditor.exe --headless --run-tests [filter] --no-agent。\n"
                 "用法: GEngine-CLI test [filter] [--timeout N] [--benchmark] [--json]\n"
                 "--benchmark 改为 --headless --benchmark --no-agent；失败退出码 1。\n"},
        {"export", "export: 无头打包，透传 GEEditor.exe --headless --export <out> --no-agent。\n"
                   "用法: GEngine-CLI export [--project <dir>] [--out <name|file.gebuild>] [--json]\n"},
        {"lua", "lua: 调用 GEEditor.exe --run-lua <script> 无头执行脚本。\n"
                "用法: GEngine-CLI lua <script.lua> [--project <dir>] [--frames N]\n"
                "      [--with-scene] [--headless] [--json]\n"},
        {"import", "import: 资源导入。AssetImport::Import 可用时调用正式导入；\n"
                   "否则降级为 Inspect 校验 + 复制到 assets/<类型子目录>（标注 legacy copy）。\n"
                   "用法: GEngine-CLI import <file> [--project <dir>] [--dest <subdir>]\n"
                   "      [--slice WxH] [--json]\n"},
        {"mcp", "mcp: MCP 服务管理。\n"
                "  status       python tools/mcp/ge_mcp.py --status [--json]\n"
                "  install      scripts/install_mcp.ps1 -Client <name> -ProjectRoot <root> [-DryRun]\n"
                "  start        scripts/start_mcp_http.ps1 [-Port N] [-Restart]\n"
                "  stop         scripts/start_mcp_http.ps1 -Stop\n"
                "  list-clients scripts/install_mcp.ps1 -ListClients\n"},
        {"trace", "trace: 解析 Chrome Trace JSON（logs/profiler_trace.json 或 --file），\n"
                  "聚合事件数、时间跨度、线程与 Top N 热点（name + file:line）。\n"
                  "用法: GEngine-CLI trace [--file <path>] [--top N] [--threads] [--json]\n"
                  "文件缺失时提示先运行 GEEditor --headless --benchmark 或设置 GE_PROFILE_TRACE。\n"},
    };
    auto it = kTopicHelp.find(command);
    if (it != kTopicHelp.end()) return it->second;
    return "未知命令: " + command + "\n运行 GEngine-CLI help 查看全部命令。\n";
}

int CmdHelp(const ParsedArgs& args, CliContext& ctx) {
    std::string topic;
    if (!args.positional.empty()) topic = args.positional[0];
    else if (args.command != "help" && !args.command.empty()) topic = args.command;
    Out(ctx) << HelpText(topic);
    return 0;
}

int CmdDoctor(const ParsedArgs& args, CliContext& ctx) {
    DoctorReport report = RunDoctor(ctx.repoRoot, ctx.exeDir, ctx.cwd, ctx.runner);
    if (args.json) {
        nlohmann::json j = report.ToJson();
        j["root"] = ctx.repoRoot;
        j["exeDir"] = ctx.exeDir;
        PrintJson(ctx, j);
    } else {
        Out(ctx) << "GEngine-CLI doctor - 仓库根: " << ctx.repoRoot << '\n';
        for (const DoctorCheck& c : report.checks) {
            Out(ctx) << '[' << c.status << "] " << c.name << ": " << c.detail << '\n';
        }
        Out(ctx) << "汇总: " << report.okCount << " OK / " << report.warnCount
                 << " WARN / " << report.failCount << " FAIL\n";
    }
    return report.hasFail ? 1 : 0;
}

int CmdInit(const ParsedArgs& args, CliContext& ctx) {
    if (args.positional.empty()) {
        Err(ctx) << "错误: 缺少目标目录。用法: GEngine-CLI init <dir> [--template blank] [--force]\n";
        return 1;
    }
    const std::string target = AbsPath(args.positional[0], ctx.cwd);
    const std::string tpl = args.opt("--template", "blank");
    InitResult r = InitProject(ctx.repoRoot, target, tpl, args.flag("--force"));
    if (!r.ok) {
        Err(ctx) << "错误: " << r.error << '\n';
        return 1;
    }
    if (args.json) {
        PrintJson(ctx, {{"ok", true}, {"target", r.target}, {"template", r.templateName},
                        {"projectFile", (fs::path(r.target) / "project.geproj").generic_string()}});
    } else {
        Out(ctx) << "[OK] 已从模板 " << r.templateName << " 创建工程: " << r.target << '\n'
                 << "下一步: GEngine-CLI run --project \"" << r.target << "\"\n";
    }
    return 0;
}

int CmdTemplate(const ParsedArgs& args, CliContext& ctx) {
    const std::string sub = args.positional.empty() ? "list" : args.positional[0];
    if (sub == "list") {
        const std::vector<std::string> names = ListTemplates(ctx.repoRoot);
        if (args.json) {
            nlohmann::json arr = nlohmann::json::array();
            for (const std::string& name : names) {
                nlohmann::json item{{"name", name}};
                std::ifstream f(fs::path(ctx.repoRoot) / "templates" / name / "project.geproj",
                                std::ios::binary);
                if (f) {
                    try {
                        nlohmann::json doc = nlohmann::json::parse(f);
                        if (doc.is_object()) {
                            item["description"] = doc.value("description", "");
                            item["displayName"] = doc.value("name", name);
                        }
                    } catch (...) { /* 忽略损坏的模板元数据 */ }
                }
                arr.push_back(item);
            }
            PrintJson(ctx, {{"templates", arr}});
        } else {
            Out(ctx) << "可用模板 (" << names.size() << "):\n";
            for (const std::string& name : names) {
                std::string desc;
                std::ifstream f(fs::path(ctx.repoRoot) / "templates" / name / "project.geproj",
                                std::ios::binary);
                if (f) {
                    try {
                        nlohmann::json doc = nlohmann::json::parse(f);
                        if (doc.is_object()) desc = doc.value("description", "");
                    } catch (...) {}
                }
                Out(ctx) << "  " << name;
                if (!desc.empty()) Out(ctx) << "  - " << desc;
                Out(ctx) << '\n';
            }
        }
        return 0;
    }
    if (sub == "new") {
        if (args.positional.size() < 3) {
            Err(ctx) << "错误: 用法: GEngine-CLI template new <name> <dir> [--force]\n";
            return 1;
        }
        const std::string name = args.positional[1];
        const std::string target = AbsPath(args.positional[2], ctx.cwd);
        InitResult r = InitProject(ctx.repoRoot, target, name, args.flag("--force"));
        if (!r.ok) {
            Err(ctx) << "错误: " << r.error << '\n';
            return 1;
        }
        if (args.json) {
            PrintJson(ctx, {{"ok", true}, {"target", r.target}, {"template", r.templateName}});
        } else {
            Out(ctx) << "[OK] 已从模板 " << r.templateName << " 创建工程: " << r.target << '\n';
        }
        return 0;
    }
    Err(ctx) << "错误: 未知 template 子命令 '" << sub << "'（可用: list | new）\n";
    return 1;
}

int CmdRun(const ParsedArgs& args, CliContext& ctx) {
    const bool editor = args.flag("--editor");
    const std::string exeName = editor ? "GEEditor.exe" : "GERuntime.exe";
    const std::string exe = FindEngineExe(ctx.repoRoot, ctx.exeDir, exeName);
    if (exe.empty()) {
        Err(ctx) << "错误: 未找到 " << exeName << "（请先运行 agent_build.ps1 -Target "
                 << (editor ? "GEEditor" : "GERuntime") << "）\n";
        return 1;
    }
    std::vector<std::string> argv;
    argv.push_back(exe);
    std::vector<std::string> built = BuildRunArgs(args);
    argv.insert(argv.end(), built.begin(), built.end());

    if (args.json) {
        ProcessResult r = RunCapture(ctx, argv, ctx.cwd);
        PrintJson(ctx, {{"ok", r.launched && r.exitCode == 0}, {"exitCode", r.exitCode},
                        {"exe", exe}, {"args", built}, {"output", r.output},
                        {"launchError", r.error}});
        return r.launched ? r.exitCode : 1;
    }
    // Interactive `run` (especially non-headless game window) waits indefinitely.
    return RunAndStream(ctx, argv, ctx.cwd, 0);
}

int CmdTest(const ParsedArgs& args, CliContext& ctx) {
    const std::string exe = FindEngineExe(ctx.repoRoot, ctx.exeDir, "GEEditor.exe");
    if (exe.empty()) {
        Err(ctx) << "错误: 未找到 GEEditor.exe（请先运行 agent_build.ps1 -Target GEEditor）\n";
        return 1;
    }
    std::vector<std::string> argv{exe};
    std::vector<std::string> built = BuildTestArgs(args);
    argv.insert(argv.end(), built.begin(), built.end());

    if (args.json) {
        ProcessResult r = RunCapture(ctx, argv, ctx.cwd);
        auto [total, passed, failed] = ParseSummary(r.output);
        PrintJson(ctx, {{"ok", r.launched && r.exitCode == 0 && failed <= 0},
                        {"exitCode", r.exitCode}, {"total", total}, {"passed", passed},
                        {"failed", failed}, {"output", r.output}, {"launchError", r.error}});
        if (!r.launched) return 1;
        return (r.exitCode != 0 || failed > 0) ? 1 : 0;
    }

    std::string accumulated;
    auto cb = [&](const std::string& line) {
        accumulated += line;
        accumulated += '\n';
        Out(ctx) << line << '\n';
        if (ctx.out) ctx.out->flush();
    };
    ProcessResult r = ctx.runner(argv, ctx.cwd, ctx.timeoutMs, cb);
    if (!r.launched) {
        Err(ctx) << "错误: 无法启动 GEEditor.exe: " << r.error << '\n';
        return 1;
    }
    auto [total, passed, failed] = ParseSummary(accumulated);
    if (total >= 0) {
        Out(ctx) << "GEngine-CLI 测试摘要: total=" << total << " passed=" << passed
                 << " failed=" << failed << '\n';
    }
    if (r.exitCode != 0) return r.exitCode;
    return failed > 0 ? 1 : 0;
}

int CmdExport(const ParsedArgs& args, CliContext& ctx) {
    const std::string exe = FindEngineExe(ctx.repoRoot, ctx.exeDir, "GEEditor.exe");
    if (exe.empty()) {
        Err(ctx) << "错误: 未找到 GEEditor.exe\n";
        return 1;
    }
    std::vector<std::string> argv{exe};
    std::vector<std::string> built = BuildExportArgs(args);
    argv.insert(argv.end(), built.begin(), built.end());
    const std::string out = args.opt("--out", "export");

    if (args.json) {
        ProcessResult r = RunCapture(ctx, argv, ctx.cwd);
        PrintJson(ctx, {{"ok", r.launched && r.exitCode == 0}, {"exitCode", r.exitCode},
                        {"export", out}, {"output", r.output}, {"launchError", r.error}});
        return r.launched ? r.exitCode : 1;
    }
    return RunAndStream(ctx, argv, ctx.cwd);
}

int CmdLua(const ParsedArgs& args, CliContext& ctx) {
    if (args.positional.empty()) {
        Err(ctx) << "错误: 缺少脚本路径。用法: GEngine-CLI lua <script.lua> [选项]\n";
        return 1;
    }
    const std::string exe = FindEngineExe(ctx.repoRoot, ctx.exeDir, "GEEditor.exe");
    if (exe.empty()) {
        Err(ctx) << "错误: 未找到 GEEditor.exe（--run-lua 由编辑器无头模式执行）\n";
        return 1;
    }
    std::vector<std::string> argv{exe};
    std::vector<std::string> built = BuildLuaArgs(args);
    argv.insert(argv.end(), built.begin(), built.end());

    if (args.json) {
        ProcessResult r = RunCapture(ctx, argv, ctx.cwd);
        PrintJson(ctx, {{"ok", r.launched && r.exitCode == 0}, {"exitCode", r.exitCode},
                        {"script", args.positional[0]}, {"output", r.output},
                        {"launchError", r.error}});
        return r.launched ? r.exitCode : 1;
    }
    return RunAndStream(ctx, argv, ctx.cwd);
}

int CmdImport(const ParsedArgs& args, CliContext& ctx) {
    if (args.positional.empty()) {
        Err(ctx) << "错误: 缺少资源文件。用法: GEngine-CLI import <file> [--project <dir>] [--dest <subdir>] [--slice WxH]\n";
        return 1;
    }
    const std::string source = AbsPath(args.positional[0], ctx.cwd);
    std::error_code ec;
    if (!fs::exists(source, ec)) {
        Err(ctx) << "错误: 源文件不存在: " << source << '\n';
        return 1;
    }
    const std::string projectRoot = args.opt("--project", ctx.repoRoot);
    const std::string dest = args.opt("--dest");
    const std::string slice = args.opt("--slice");

    nlohmann::json options = nlohmann::json::object();
    if (!dest.empty()) options["dest"] = dest;
    if (!slice.empty()) {
        // Accept "WxH" (or "WxHxM xS") and convert to the Import API object form.
        const size_t sep = slice.find_first_of("xX*");
        if (sep != std::string::npos) {
            const int w = std::atoi(slice.substr(0, sep).c_str());
            const std::string rest = slice.substr(sep + 1);
            const size_t sep2 = rest.find_first_of("xX*");
            const int h = std::atoi(rest.substr(0, sep2).c_str());
            nlohmann::json sliceObj = {{"tileWidth", w}, {"tileHeight", h}};
            if (sep2 != std::string::npos) {
                const std::string tail = rest.substr(sep2 + 1);
                const size_t sep3 = tail.find_first_of("xX*");
                if (sep3 != std::string::npos) {
                    sliceObj["margin"] = std::atoi(tail.substr(0, sep3).c_str());
                    sliceObj["spacing"] = std::atoi(tail.substr(sep3 + 1).c_str());
                }
            }
            options["slice"] = sliceObj;
        } else {
            options["slice"] = slice; // let the engine interpret other forms
        }
    }

    ImportCallResult r = DoImport<ge::AssetImport>(
        source, projectRoot, dest, options, HasAssetImportImport<ge::AssetImport>{});

    if (args.json) {
        PrintJson(ctx, {{"ok", r.ok}, {"legacyCopy", r.legacy}, {"importedTo", r.importedTo},
                        {"type", r.type}, {"issues", r.issues}, {"stats", r.stats}});
        return r.ok ? 0 : 1;
    }

    Out(ctx) << (r.legacy ? "[OK] 资源已导入 (legacy copy): " : "[OK] 资源已导入: ")
             << r.importedTo << '\n';
    if (!r.type.empty()) Out(ctx) << "  类型: " << r.type << '\n';
    int errors = 0;
    int warnings = 0;
    for (const auto& iss : r.issues) {
        const std::string sev = iss.value("severity", "tip");
        if (sev == "error") errors++;
        else if (sev == "warn") warnings++;
        Out(ctx) << "  [" << sev << "] " << iss.value("code", "") << ": "
                 << iss.value("message", "") << '\n';
    }
    Out(ctx) << "  问题统计: " << warnings << " warn / " << errors << " error\n";
    if (r.legacy) Out(ctx) << "  提示: AssetImport::Import 落地后将自动切换为正式导入流程。\n";
    return r.ok ? 0 : 1;
}

int CmdMcp(const ParsedArgs& args, CliContext& ctx) {
    const std::string sub = args.positional.empty() ? "status" : args.positional[0];
    const std::string scriptsDir = (fs::path(ctx.repoRoot) / "scripts").generic_string();

    auto runScript = [&](const std::vector<std::string>& argv, const std::string& workDir) -> int {
        if (args.json) {
            ProcessResult r = RunCapture(ctx, argv, workDir);
            PrintJson(ctx, {{"ok", r.launched && r.exitCode == 0}, {"exitCode", r.exitCode},
                            {"output", r.output}, {"launchError", r.error}});
            return r.launched ? r.exitCode : 1;
        }
        return RunAndStream(ctx, argv, workDir);
    };

    if (sub == "status") {
        return runScript(BuildMcpStatusArgs(args), ctx.repoRoot);
    }

    if (sub == "install" || sub == "list-clients") {
        const std::string script = (fs::path(scriptsDir) / "install_mcp.ps1").generic_string();
        if (!fs::exists(script)) {
            Err(ctx) << "错误: 找不到脚本: " << script << '\n';
            return 1;
        }
        const std::string scriptText = ReadFileText(script);
        std::vector<std::string> missing;
        if (sub == "install") {
            if (args.flag("--client") && scriptText.find("-Client") == std::string::npos)
                missing.push_back("-Client");
            if (args.flag("--dry-run") && scriptText.find("-DryRun") == std::string::npos)
                missing.push_back("-DryRun");
        } else if (scriptText.find("-ListClients") == std::string::npos) {
            missing.push_back("-ListClients");
        }
        if (!missing.empty()) {
            Err(ctx) << "错误: install_mcp.ps1 尚未支持参数 " << Join(missing, " ")
                     << "（MCP 安装脚本升级进行中），请等待升级完成后重试。"
                        "当前脚本支持 -ProjectRoot / -SmokeTest / -Force。\n";
            return 1;
        }
        if (sub == "list-clients") return runScript(BuildMcpListClientsArgs(script), ctx.repoRoot);
        return runScript(BuildMcpInstallArgs(args, ctx.repoRoot, script), ctx.repoRoot);
    }

    if (sub == "start" || sub == "stop") {
        const std::string script = (fs::path(scriptsDir) / "start_mcp_http.ps1").generic_string();
        if (!fs::exists(script)) {
            Err(ctx) << "错误: 找不到脚本: " << script << '\n';
            return 1;
        }
        if (sub == "stop") return runScript(BuildMcpStopArgs(script), ctx.repoRoot);
        return runScript(BuildMcpStartArgs(args, script), ctx.repoRoot);
    }

    Err(ctx) << "错误: 未知 mcp 子命令 '" << sub << "'（可用: status | install | start | stop | list-clients）\n";
    return 1;
}

int CmdTrace(const ParsedArgs& args, CliContext& ctx) {
    std::string file = args.opt("--file");
    if (file.empty()) {
        const char* envTrace = std::getenv("GE_PROFILE_TRACE");
        if (envTrace && *envTrace) file = envTrace;
        else file = (fs::path(ctx.repoRoot) / "logs" / "profiler_trace.json").generic_string();
    }
    int topN = 20;
    if (args.flag("--top")) topN = std::atoi(args.opt("--top", "20").c_str());
    const bool threads = args.flag("--threads");

    TraceAggregate agg = LoadTraceFile(file, topN, threads);
    if (!agg.ok) {
        Err(ctx) << "错误: " << agg.error << '\n'
                 << "提示: 先运行 GEEditor.exe --headless --benchmark 生成 logs/profiler_trace.json，"
                    "或用 --file 指定 trace 文件，或设置 GE_PROFILE_TRACE 环境变量。\n";
        return 1;
    }

    if (args.json) {
        PrintJson(ctx, agg.ToJson());
        return 0;
    }

    Out(ctx) << "Trace: " << agg.file << '\n'
             << "事件数: " << agg.eventCount << "  时间跨度: " << std::fixed
             << std::setprecision(3) << agg.spanUs / 1000.0 << " ms  线程: "
             << agg.threads.size() << '\n';
    Out(ctx) << "Top " << agg.top.size() << " 热点（按总耗时）:\n";
    Out(ctx) << "  #  总耗时(ms)   次数   最大(ms)   名称  文件:行号\n";
    for (size_t i = 0; i < agg.top.size(); ++i) {
        const TraceHotspot& h = agg.top[i];
        Out(ctx) << "  " << (i + 1) << "  " << std::setw(12) << std::fixed << std::setprecision(3)
                 << h.totalUs / 1000.0 << "  " << std::setw(6) << h.count << "  "
                 << std::setw(10) << h.maxUs / 1000.0 << "   " << h.name;
        if (!h.file.empty()) Out(ctx) << "  " << h.file << ":" << h.line;
        Out(ctx) << '\n';
    }
    if (threads) {
        Out(ctx) << "线程:\n";
        for (const TraceThread& t : agg.threads) {
            Out(ctx) << "  tid=" << t.tid << " name=" << t.name << " events=" << t.events
                     << " total=" << std::fixed << std::setprecision(3) << t.totalUs / 1000.0 << " ms\n";
        }
    }
    return 0;
}

// ---------------------------------------------------------------------------
// Dispatch / entry
// ---------------------------------------------------------------------------

int Dispatch(const ParsedArgs& args, CliContext& ctx) {
    if (!args.ok) {
        Err(ctx) << "错误: " << args.error << "\n";
        return 1;
    }
    if (args.version) return CmdVersion(args, ctx);
    if (args.help || args.command.empty()) return CmdHelp(args, ctx);

    const std::string& cmd = args.command;
    if (cmd == "version") return CmdVersion(args, ctx);
    if (cmd == "help") return CmdHelp(args, ctx);
    if (cmd == "doctor") return CmdDoctor(args, ctx);
    if (cmd == "init") return CmdInit(args, ctx);
    if (cmd == "template") return CmdTemplate(args, ctx);
    if (cmd == "run") return CmdRun(args, ctx);
    if (cmd == "test") return CmdTest(args, ctx);
    if (cmd == "export") return CmdExport(args, ctx);
    if (cmd == "lua") return CmdLua(args, ctx);
    if (cmd == "import") return CmdImport(args, ctx);
    if (cmd == "mcp") return CmdMcp(args, ctx);
    if (cmd == "trace") return CmdTrace(args, ctx);

    Err(ctx) << "错误: 未知命令 '" << cmd << "'，运行 GEngine-CLI help 查看可用命令。\n";
    return 1;
}

int CliMain(int argc, char** argv) {
    CliContext ctx;
    ctx.exePath = argc > 0 && argv[0] ? argv[0] : "";
    ctx.exeDir = ExeDir(ctx.exePath);
    std::error_code ec;
    ctx.cwd = fs::current_path(ec).generic_string();
    const char* envRoot = std::getenv("GE_ENGINE_ROOT");
    ctx.repoRoot = LocateRepoRoot(ctx.exePath, envRoot ? envRoot : "", ctx.cwd);
    ctx.runner = &RunProcess;
    ctx.out = &std::cout;
    ctx.err = &std::cerr;

    ParsedArgs args = ParseArgs(argc, argv);
    return Dispatch(args, ctx);
}

} // namespace ge::cli
