// Process-level MCP protocol smoke test.
// Spawns tools/mcp/ge_mcp.py over stdio and verifies:
//   1. initialize returns serverInfo (ge-mcp)
//   2. a malformed JSON line produces a parse error without killing the server
//   3. tools/list returns the registered tool catalog
//
// Python path and server path are injected by CMake (GE_PYTHON_EXE_PATH /
// GE_MCP_SERVER_PATH). If Python or the server script is unavailable the
// test is skipped (early return) rather than failing the whole suite.

#include "GE_Test.h"

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <system_error>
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

namespace {

std::string ReadAll(const std::filesystem::path& p) {
    std::ifstream f(p, std::ios::binary);
    if (!f) return "";
    std::ostringstream ss;
    ss << f.rdbuf();
    return ss.str();
}

int CountSubstring(const std::string& haystack, const std::string& needle) {
    int count = 0;
    size_t pos = 0;
    while ((pos = haystack.find(needle, pos)) != std::string::npos) {
        ++count;
        pos += needle.size();
    }
    return count;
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

#if defined(_WIN32)
// Run a process with stdin/stdout/stderr redirected to files. Unlike
// std::system() + cmd.exe redirection, this preserves paths containing spaces
// without cmd quote-stripping quirks.
int RunWithFiles(const std::string& exe, const std::string& args,
                 const std::filesystem::path& inFile,
                 const std::filesystem::path& outFile,
                 const std::filesystem::path& errFile) {
    SECURITY_ATTRIBUTES sa{};
    sa.nLength = sizeof(sa);
    sa.bInheritHandle = TRUE;

    HANDLE hIn = CreateFileA(inFile.string().c_str(), GENERIC_READ,
                             FILE_SHARE_READ | FILE_SHARE_WRITE, &sa,
                             OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    HANDLE hOut = CreateFileA(outFile.string().c_str(), GENERIC_WRITE,
                              FILE_SHARE_READ | FILE_SHARE_WRITE, &sa,
                              CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    HANDLE hErr = CreateFileA(errFile.string().c_str(), GENERIC_WRITE,
                              FILE_SHARE_READ | FILE_SHARE_WRITE, &sa,
                              CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (hIn == INVALID_HANDLE_VALUE || hOut == INVALID_HANDLE_VALUE ||
        hErr == INVALID_HANDLE_VALUE) {
        if (hIn != INVALID_HANDLE_VALUE) CloseHandle(hIn);
        if (hOut != INVALID_HANDLE_VALUE) CloseHandle(hOut);
        if (hErr != INVALID_HANDLE_VALUE) CloseHandle(hErr);
        return -100;
    }

    std::string cmdLine = Quote(exe) + " " + args;
    std::vector<char> mutableCmd(cmdLine.begin(), cmdLine.end());
    mutableCmd.push_back('\0');

    STARTUPINFOA si{};
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESTDHANDLES;
    si.hStdInput = hIn;
    si.hStdOutput = hOut;
    si.hStdError = hErr;

    PROCESS_INFORMATION pi{};
    BOOL ok = CreateProcessA(nullptr, mutableCmd.data(), nullptr, nullptr, TRUE,
                             0, nullptr, nullptr, &si, &pi);
    int exitCode = -101;
    if (ok) {
        WaitForSingleObject(pi.hProcess, 60000);
        DWORD code = 0;
        if (GetExitCodeProcess(pi.hProcess, &code)) exitCode = static_cast<int>(code);
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
    }
    CloseHandle(hIn);
    CloseHandle(hOut);
    CloseHandle(hErr);
    return exitCode;
}
#else
int RunWithFiles(const std::string&, const std::string&,
                 const std::filesystem::path&, const std::filesystem::path&,
                 const std::filesystem::path&) {
    return -102;
}
#endif

} // namespace

GE_TEST(McpProtocol, initialize_tools_list_and_bad_json_recovery) {
    const std::string pythonExe = GE_PYTHON_EXE_PATH;
    const std::string serverPy = GE_MCP_SERVER_PATH;

    if (pythonExe.empty() || serverPy.empty() ||
        !std::filesystem::exists(serverPy)) {
        // Environment without Python / generated define: skip.
        GE_CHECK_MSG(true, "MCP protocol test skipped (python or server script unavailable)");
        return;
    }

    namespace fs = std::filesystem;
    fs::path workDir = fs::temp_directory_path() / "ge_mcp_protocol_test";
    std::error_code ec;
    fs::create_directories(workDir, ec);

    const fs::path inFile = workDir / "input.jsonl";
    const fs::path outFile = workDir / "output.jsonl";
    const fs::path errFile = workDir / "stderr.txt";

    {
        std::ofstream in(inFile, std::ios::binary | std::ios::trunc);
        GE_CHECK(in.good());
        in << "{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"initialize\","
              "\"params\":{\"protocolVersion\":\"2024-11-05\",\"capabilities\":{},"
              "\"clientInfo\":{\"name\":\"ut\",\"version\":\"1\"}}}\n";
        // Malformed line: must yield a JSON-RPC parse error, not crash.
        in << "{not valid json\n";
        in << "{\"jsonrpc\":\"2.0\",\"id\":2,\"method\":\"tools/list\",\"params\":{}}\n";
        // Tool call: engine_info must resolve the engine from the script path
        // (even though the server is spawned from an unrelated temp cwd) and
        // report the current engine version.
        in << "{\"jsonrpc\":\"2.0\",\"id\":3,\"method\":\"tools/call\","
              "\"params\":{\"name\":\"engine_info\",\"arguments\":{}}}\n";
    }

    const int rc = RunWithFiles(pythonExe, Quote(serverPy), inFile, outFile, errFile);
    GE_CHECK_MSG(rc == 0, "mcp server exited with non-zero code: " + std::to_string(rc) +
                              " stderr=" + ReadAll(errFile));

    const std::string out = ReadAll(outFile);
    GE_CHECK_MSG(!out.empty(), "mcp server produced no stdout; stderr=" + ReadAll(errFile));

    GE_CHECK_MSG(out.find("\"serverInfo\"") != std::string::npos,
                 "initialize response missing serverInfo");
    GE_CHECK_MSG(out.find("\"ge-mcp\"") != std::string::npos,
                 "initialize response missing server name ge-mcp");
    GE_CHECK_MSG(out.find("\"version\": \"0.1.0\"") != std::string::npos,
                 "initialize response missing server version 0.1.0");
    GE_CHECK_MSG(out.find("\"protocolVersion\"") != std::string::npos,
                 "initialize response missing protocolVersion");

    GE_CHECK_MSG(out.find("-32700") != std::string::npos ||
                     out.find("parse error") != std::string::npos,
                 "malformed JSON did not produce a parse error response");

    GE_CHECK_MSG(out.find("\"tools\"") != std::string::npos,
                 "tools/list response missing tools array");
    // Catalog must contain the headline tools.
    for (const char* toolName : {
             "engine_info", "project_open", "scene_read", "node_create",
             "component_set_property", "lua_eval", "run_tests", "export_game",
             "read_logs", "ai_ask"}) {
        GE_CHECK_MSG(out.find(std::string("\"name\": \"") + toolName + "\"") !=
                         std::string::npos,
                     std::string("tools/list missing tool: ") + toolName);
    }

    // Every registered tool carries an inputSchema object; the catalog must not shrink.
    GE_CHECK_MSG(CountSubstring(out, "\"inputSchema\"") >= 22,
                 "expected at least 22 tools with inputSchema");

    // engine_info self-locates engine_root / editor_exe from the script path
    // and reports the engine version from GEEditor.exe --version.
    GE_CHECK_MSG(out.find("engine_root") != std::string::npos,
                 "engine_info response missing engine_root; stderr=" + ReadAll(errFile));
    GE_CHECK_MSG(out.find("engine_version") != std::string::npos,
                 "engine_info response missing engine_version; stderr=" + ReadAll(errFile));
    GE_CHECK_MSG(out.find("4.1.0") != std::string::npos,
                 "engine_info response does not report version 4.1.0; stderr=" + ReadAll(errFile));

    // Cleanup best-effort; ignore errors.
    std::error_code rmEc;
    fs::remove(inFile, rmEc);
    fs::remove(outFile, rmEc);
    fs::remove(errFile, rmEc);
}
