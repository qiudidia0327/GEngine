#include "GE_Test.h"

#if defined(GE_ENABLE_AI) && GE_ENABLE_AI

#include "ai/McpMonitor.h"
#include "platform/FileSystem.h"
#include "platform/Paths.h"

#include "nlohmann/json.hpp"

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#if defined(_WIN32)
#include <windows.h>
#endif

#ifndef GE_PYTHON_EXE_PATH
#define GE_PYTHON_EXE_PATH ""
#endif
#ifndef GE_MCP_SERVER_PATH
#define GE_MCP_SERVER_PATH ""
#endif

using namespace ge;

namespace {

void WriteFileText(const std::string& path, const std::string& text) {
    fs::CreateParentDirectories(path);
    fs::WriteTextFile(path, text);
}

std::string Quote(const std::string& s);

// Runs exe with args (CreateProcessA, stdout redirected to a temp file).
// Unlike _popen this survives paths containing spaces ("User Data").
// Returns the process exit code (-100/-101 on launch/wait failure); output filled.
int RunCapture(const std::string& exe, const std::string& args, std::string* output,
               int timeoutMs = 60000) {
    int exitCode = -100;
#if defined(_WIN32)
    namespace fs = std::filesystem;
    const fs::path tmpDir = fs::temp_directory_path() /
                            ("ge_mcp_mon_" + std::to_string(GetCurrentProcessId()) + "_" +
                             std::to_string(GetTickCount64()));
    std::error_code ec;
    fs::create_directories(tmpDir, ec);
    const fs::path outFile = tmpDir / "out.txt";
    const fs::path errFile = tmpDir / "err.txt";

    SECURITY_ATTRIBUTES sa{};
    sa.nLength = sizeof(sa);
    sa.bInheritHandle = TRUE;
    HANDLE hOut = CreateFileA(outFile.string().c_str(), GENERIC_WRITE,
                              FILE_SHARE_READ | FILE_SHARE_WRITE, &sa, CREATE_ALWAYS,
                              FILE_ATTRIBUTE_NORMAL, nullptr);
    HANDLE hErr = CreateFileA(errFile.string().c_str(), GENERIC_WRITE,
                               FILE_SHARE_READ | FILE_SHARE_WRITE, &sa, CREATE_ALWAYS,
                               FILE_ATTRIBUTE_NORMAL, nullptr);
    if (hOut == INVALID_HANDLE_VALUE || hErr == INVALID_HANDLE_VALUE) {
        if (hOut != INVALID_HANDLE_VALUE) CloseHandle(hOut);
        if (hErr != INVALID_HANDLE_VALUE) CloseHandle(hErr);
        return exitCode;
    }

    const std::string cmdLine = Quote(exe) + " " + args;
    std::vector<char> mutableCmd(cmdLine.begin(), cmdLine.end());
    mutableCmd.push_back('\0');

    STARTUPINFOA si{};
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESTDHANDLES;
    si.hStdInput = GetStdHandle(STD_INPUT_HANDLE);
    si.hStdOutput = hOut;
    si.hStdError = hErr;

    PROCESS_INFORMATION pi{};
    if (CreateProcessA(nullptr, mutableCmd.data(), nullptr, nullptr, TRUE, 0, nullptr,
                       nullptr, &si, &pi)) {
        WaitForSingleObject(pi.hProcess, static_cast<DWORD>(timeoutMs));
        DWORD code = 0;
        if (GetExitCodeProcess(pi.hProcess, &code)) exitCode = static_cast<int>(code);
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
    } else {
        exitCode = -101;
    }
    CloseHandle(hOut);
    CloseHandle(hErr);

    if (output) {
        std::ifstream in(outFile, std::ios::binary);
        if (in) {
            std::ostringstream ss;
            ss << in.rdbuf();
            *output = ss.str();
        }
    }
    fs::remove_all(tmpDir, ec);
#else
    (void)exe;
    (void)args;
    (void)output;
    (void)timeoutMs;
#endif
    return exitCode;
}

std::string Quote(const std::string& s) {
    std::string out = "\"";
    for (char c : s) {
        if (c == '"') out += "\\\"";
        out += c;
    }
    out += "\"";
    return out;
}

} // namespace

GE_TEST(mcp, monitor_status_parse_stale_and_activity_incremental) {
    const std::string dir = fs::JoinPath(paths::BuildTmpDir(), "unit_mcp_monitor");
    fs::RemoveDirectoryRecursive(dir);
    const std::string logsDir = fs::JoinPath(dir, "logs");
    const std::string statusDir = fs::JoinPath(logsDir, "mcp_status");
    fs::CreateDirectories(statusDir);

    const double now = ai::McpMonitor::NowSeconds();
    const std::string aliveJson =
        "{\"pid\":111,\"transport\":\"stdio\",\"host\":\"\",\"port\":0,\"client\":\"qoder\","
        "\"project_root\":\"D:/engine-poject\",\"started_at\":1797850000.0,"
        "\"last_heartbeat\":" + std::to_string(now - 5.0) +
        ",\"call_count\":3,\"last_call\":{\"tool\":\"node_create\",\"ok\":true,\"ts\":" +
        std::to_string(now - 1.0) + ",\"duration_ms\":120},\"version\":\"0.1.0\"}";
    const std::string staleJson =
        "{\"pid\":222,\"transport\":\"http\",\"host\":\"127.0.0.1\",\"port\":8765,"
        "\"client\":\"doubao\",\"project_root\":\"D:/engine-poject\",\"started_at\":1797850000.0,"
        "\"last_heartbeat\":" + std::to_string(now - 999.0) +
        ",\"call_count\":9,\"last_call\":null,\"version\":\"0.1.0\"}";
    WriteFileText(fs::JoinPath(statusDir, "111.json"), aliveJson);
    WriteFileText(fs::JoinPath(statusDir, "222.json"), staleJson);

    ai::McpServerInfo alive;
    GE_CHECK(ai::McpMonitor::ParseStatusJson(aliveJson, alive, now));
    GE_CHECK_EQ(alive.pid, 111);
    GE_CHECK_EQ(alive.transport, std::string("stdio"));
    GE_CHECK_EQ(alive.client, std::string("qoder"));
    GE_CHECK_EQ(alive.callCount, 3);
    GE_CHECK_EQ(alive.lastCallTool, std::string("node_create"));
    GE_CHECK(alive.lastCallOk);
    GE_CHECK_EQ(alive.lastCallDurationMs, 120);
    GE_CHECK(alive.alive);
    GE_CHECK_FALSE(alive.stale);

    ai::McpServerInfo stale;
    GE_CHECK(ai::McpMonitor::ParseStatusJson(staleJson, stale, now));
    GE_CHECK_EQ(stale.port, 8765);
    GE_CHECK(stale.stale);
    GE_CHECK_FALSE(stale.alive);

    // Activity line parsing.
    ai::McpActivityEvent ev;
    GE_CHECK(ai::McpMonitor::ParseActivityLine(
        "{\"ts\":1.5,\"pid\":111,\"transport\":\"stdio\",\"client\":\"qoder\","
        "\"kind\":\"tool_result\",\"tool\":\"node_create\",\"ok\":true,\"duration_ms\":120,"
        "\"summary\":\"ok\"}", ev));
    GE_CHECK_EQ(ev.kind, std::string("tool_result"));
    GE_CHECK_EQ(ev.tool, std::string("node_create"));
    GE_CHECK(ev.ok);
    GE_CHECK(ev.hasOk);
    GE_CHECK_EQ(ev.durationMs, 120);
    GE_CHECK_FALSE(ai::McpMonitor::ParseActivityLine("not json", ev));

    // Incremental read + append + rotation reset.
    const std::string activityFile = fs::JoinPath(logsDir, "mcp_activity.jsonl");
    const std::string line1 =
        "{\"ts\":1,\"pid\":111,\"kind\":\"tool_call\",\"tool\":\"a\",\"ok\":null}\n";
    const std::string line2 =
        "{\"ts\":2,\"pid\":111,\"kind\":\"tool_result\",\"tool\":\"a\",\"ok\":true}\n";
    WriteFileText(activityFile, line1 + line2);

    std::vector<ai::McpActivityEvent> batch;
    size_t offset = ai::McpMonitor::ReadNewEvents(activityFile, 0, 512 * 1024, batch);
    GE_CHECK_EQ(batch.size(), static_cast<size_t>(2));
    GE_CHECK(offset == (line1 + line2).size());

    WriteFileText(activityFile, line1 + line2 + line1); // append a third line
    std::vector<ai::McpActivityEvent> more;
    offset = ai::McpMonitor::ReadNewEvents(activityFile, offset, 512 * 1024, more);
    GE_CHECK_EQ(more.size(), static_cast<size_t>(1));

    // Rotation: file shrinks below offset -> restart from 0.
    WriteFileText(activityFile, line1);
    std::vector<ai::McpActivityEvent> rotated;
    size_t newOffset = ai::McpMonitor::ReadNewEvents(activityFile, offset + 9999, 512 * 1024, rotated);
    GE_CHECK_EQ(rotated.size(), static_cast<size_t>(1));
    GE_CHECK(newOffset == line1.size());

    // Monitor refresh over the injected logs directory.
    ai::McpMonitor monitor(logsDir);
    monitor.Refresh(now);
    GE_CHECK_EQ(monitor.Servers().size(), static_cast<size_t>(2));
    GE_CHECK_GE(monitor.Events().size(), static_cast<size_t>(1));
}

GE_TEST(mcp, status_cli_json_and_install_script_list_dryrun) {
#if defined(_WIN32)
    const std::string pythonExe = GE_PYTHON_EXE_PATH;
    const std::string serverPy = GE_MCP_SERVER_PATH;
    if (pythonExe.empty() || serverPy.empty() || !fs::Exists(serverPy)) {
        return; // environment unavailable: skip silently
    }

    // --status --json must be valid JSON with servers[] and http{port,healthy}.
    std::string statusOut;
    const int statusRc = RunCapture(pythonExe, Quote(serverPy) + " --status --json", &statusOut);
    GE_CHECK_EQ(statusRc, 0);
    GE_CHECK(!statusOut.empty());
    nlohmann::json statusJson = nlohmann::json::parse(statusOut, nullptr, false);
    GE_CHECK(!statusJson.is_discarded());
    GE_CHECK(statusJson.contains("servers") && statusJson["servers"].is_array());
    GE_CHECK(statusJson.contains("http") && statusJson["http"].is_object());
    GE_CHECK(statusJson["http"].contains("port"));
    GE_CHECK(statusJson["http"].contains("healthy"));

    const std::string engineRoot = paths::EngineRoot();
    const std::string installPs1 = fs::JoinPath(engineRoot, "scripts/install_mcp.ps1");
    GE_CHECK(fs::Exists(installPs1));

    // -ListClients prints the supported client ids and must exit 0 (no post-list path logic).
    std::string listOut;
    const int listRc = RunCapture(
        "powershell.exe", "-NoProfile -ExecutionPolicy Bypass -File " + Quote(installPs1) +
                              " -ListClients",
        &listOut);
    GE_CHECK_EQ(listRc, 0);
    GE_CHECK(listOut.find("doubao") != std::string::npos);
    GE_CHECK(listOut.find("claude") != std::string::npos);
    GE_CHECK(listOut.find("windsurf") != std::string::npos);
    GE_CHECK(listOut.find("vscode") != std::string::npos);

    // -DryRun -Client vscode targets the "servers" format and never writes.
    const std::string tempProject = fs::JoinPath(paths::BuildTmpDir(), "unit_install_dryrun");
    fs::RemoveDirectoryRecursive(tempProject);
    fs::CreateDirectories(tempProject);
    std::string dryOut;
    const int dryRc = RunCapture(
        "powershell.exe",
        "-NoProfile -ExecutionPolicy Bypass -File " + Quote(installPs1) +
            " -Client vscode -DryRun -ProjectRoot " + Quote(tempProject),
        &dryOut);
    GE_CHECK_EQ(dryRc, 0);
    GE_CHECK(dryOut.find("ge-engine") != std::string::npos);
    GE_CHECK(dryOut.find("--project") != std::string::npos);
    GE_CHECK(dryOut.find("servers") != std::string::npos);
    GE_CHECK_FALSE(fs::Exists(fs::JoinPath(tempProject, ".vscode/mcp.json")));
#else
    // subprocess CLI tests are Windows-only
#endif
}

#endif // GE_ENABLE_AI
