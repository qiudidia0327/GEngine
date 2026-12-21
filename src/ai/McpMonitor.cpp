#include "ai/McpMonitor.h"

#include "platform/FileSystem.h"
#include "platform/Paths.h"
#include "platform/Process.h"

#include "nlohmann/json.hpp"

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <fstream>
#include <sstream>

namespace ge::ai {

namespace {

double JsonDouble(const nlohmann::json& j, const char* key, double fallback = 0.0) {
    if (!j.contains(key) || j[key].is_null()) return fallback;
    try {
        if (j[key].is_number()) return j[key].get<double>();
        if (j[key].is_string()) return std::stod(j[key].get<std::string>());
    } catch (...) {
        // fall through
    }
    return fallback;
}

int JsonInt(const nlohmann::json& j, const char* key, int fallback = 0) {
    if (!j.contains(key) || j[key].is_null()) return fallback;
    try {
        if (j[key].is_number_integer()) return j[key].get<int>();
        if (j[key].is_number()) return static_cast<int>(j[key].get<double>());
        if (j[key].is_string()) return std::stoi(j[key].get<std::string>());
    } catch (...) {
        // fall through
    }
    return fallback;
}

std::string JsonString(const nlohmann::json& j, const char* key,
                       const std::string& fallback = "") {
    if (!j.contains(key) || j[key].is_null()) return fallback;
    try {
        if (j[key].is_string()) return j[key].get<std::string>();
    } catch (...) {
        // fall through
    }
    return fallback;
}

} // namespace

McpMonitor::McpMonitor() : m_logDir(ResolveDefaultLogDir()) {}

McpMonitor::McpMonitor(std::string logDir) : m_logDir(std::move(logDir)) {}

void McpMonitor::SetLogDir(std::string dir) {
    m_logDir = std::move(dir);
    m_activityOffset = 0;
    m_servers.clear();
    m_events.clear();
}

std::string McpMonitor::StatusDir() const {
    return fs::JoinPath(m_logDir, "mcp_status");
}

std::string McpMonitor::ActivityFile() const {
    return fs::JoinPath(m_logDir, "mcp_activity.jsonl");
}

double McpMonitor::NowSeconds() {
    return std::chrono::duration<double>(
               std::chrono::system_clock::now().time_since_epoch())
        .count();
}

std::string McpMonitor::ResolveDefaultLogDir() {
    if (const char* env = std::getenv("GE_MCP_LOG_DIR"); env != nullptr && *env != '\0') {
        return fs::Normalize(env);
    }
    const std::string engineRoot = paths::EngineRoot();
    if (!engineRoot.empty() && fs::IsDirectory(engineRoot)) {
        return fs::JoinPath(engineRoot, "logs");
    }
    const std::string projectRoot = paths::ProjectRoot();
    if (!projectRoot.empty() && fs::IsDirectory(projectRoot)) {
        return fs::JoinPath(projectRoot, "logs");
    }
    const std::string exeDir = paths::ExecutableDir();
    if (!exeDir.empty()) {
        return fs::JoinPath(fs::JoinPath(fs::JoinPath(exeDir, ".."), ".."), "logs");
    }
    return "logs";
}

bool McpMonitor::ParseStatusJson(const std::string& content, McpServerInfo& out, double nowSec) {
    try {
        nlohmann::json j = nlohmann::json::parse(content);
        out = McpServerInfo{};
        out.pid = JsonInt(j, "pid");
        out.transport = JsonString(j, "transport");
        out.host = JsonString(j, "host");
        out.port = JsonInt(j, "port");
        out.client = JsonString(j, "client", "mcp-client");
        out.projectRoot = JsonString(j, "project_root");
        out.version = JsonString(j, "version");
        out.startedAt = JsonDouble(j, "started_at");
        out.lastHeartbeat = JsonDouble(j, "last_heartbeat");
        out.callCount = JsonInt(j, "call_count");
        if (j.contains("last_call") && j["last_call"].is_object()) {
            const auto& lc = j["last_call"];
            out.lastCallTool = JsonString(lc, "tool");
            out.lastCallOk = lc.contains("ok") && lc["ok"].is_boolean() && lc["ok"].get<bool>();
            out.lastCallTs = JsonDouble(lc, "ts");
            out.lastCallDurationMs = JsonInt(lc, "duration_ms");
        }
        const double now = nowSec > 0.0 ? nowSec : NowSeconds();
        out.stale = out.lastHeartbeat <= 0.0 || (now - out.lastHeartbeat) > kStaleSeconds;
        out.alive = !out.stale;
        return true;
    } catch (...) {
        return false;
    }
}

bool McpMonitor::ParseActivityLine(const std::string& line, McpActivityEvent& out) {
    if (line.empty()) return false;
    try {
        nlohmann::json j = nlohmann::json::parse(line);
        out = McpActivityEvent{};
        out.ts = JsonDouble(j, "ts");
        out.pid = JsonInt(j, "pid");
        out.transport = JsonString(j, "transport");
        out.client = JsonString(j, "client");
        out.kind = JsonString(j, "kind");
        out.tool = JsonString(j, "tool");
        out.durationMs = JsonInt(j, "duration_ms");
        out.summary = JsonString(j, "summary");
        if (j.contains("ok") && !j["ok"].is_null() && j["ok"].is_boolean()) {
            out.hasOk = true;
            out.ok = j["ok"].get<bool>();
        }
        return !out.kind.empty();
    } catch (...) {
        return false;
    }
}

size_t McpMonitor::ReadNewEvents(const std::string& path, size_t offset, size_t maxBytes,
                                 std::vector<McpActivityEvent>& out) {
    std::error_code ec;
    const uint64_t fileSize = fs::FileSize(path);
    if (fileSize == 0) return offset;
    if (offset > fileSize) offset = 0; // rotated / replaced
    if (offset == fileSize) return offset;

    std::ifstream f(fs::ToNativePath(path), std::ios::binary);
    if (!f) return offset;
    f.seekg(static_cast<std::streamoff>(offset), std::ios::beg);
    const size_t want = std::min<size_t>(maxBytes, static_cast<size_t>(fileSize - offset));
    std::string chunk(want, '\0');
    f.read(chunk.data(), static_cast<std::streamsize>(want));
    const std::streamsize got = f.gcount();
    if (got <= 0) return offset;
    chunk.resize(static_cast<size_t>(got));

    // Only consume complete lines; keep a trailing partial line for next refresh.
    size_t consume = chunk.size();
    if (!chunk.empty() && chunk.back() != '\n') {
        const size_t lastNl = chunk.find_last_of('\n');
        if (lastNl == std::string::npos) return offset; // no complete line yet
        consume = lastNl + 1;
    }
    size_t lineStart = 0;
    for (size_t i = 0; i < consume; ++i) {
        if (chunk[i] == '\n') {
            std::string line = chunk.substr(lineStart, i - lineStart);
            if (!line.empty() && line.back() == '\r') line.pop_back();
            McpActivityEvent event;
            if (ParseActivityLine(line, event)) out.push_back(std::move(event));
            lineStart = i + 1;
        }
    }
    return offset + consume;
}

void McpMonitor::ScanStatus(double nowSec) {
    m_servers.clear();
    const std::string dir = StatusDir();
    if (!fs::IsDirectory(dir)) return;
    const std::vector<std::string> files = fs::ListDirectory(dir, false, ".json");
    for (const std::string& file : files) {
        std::string content;
        if (!fs::ReadTextFile(file, content)) continue;
        McpServerInfo info;
        if (ParseStatusJson(content, info, nowSec)) m_servers.push_back(std::move(info));
    }
    std::sort(m_servers.begin(), m_servers.end(),
              [](const McpServerInfo& a, const McpServerInfo& b) { return a.pid < b.pid; });
}

void McpMonitor::ScanActivity() {
    std::vector<McpActivityEvent> batch;
    m_activityOffset = ReadNewEvents(ActivityFile(), m_activityOffset, kMaxBytesPerRefresh, batch);
    if (!batch.empty()) {
        m_events.insert(m_events.end(), batch.begin(), batch.end());
        if (m_events.size() > static_cast<size_t>(kMaxEvents)) {
            m_events.erase(m_events.begin(),
                           m_events.begin() + (m_events.size() - kMaxEvents));
        }
    }
}

void McpMonitor::Refresh(double nowSec) {
    const double now = nowSec > 0.0 ? nowSec : NowSeconds();
    ScanStatus(now);
    ScanActivity();
    m_lastStatusScan = now;
    m_lastActivityScan = now;
}

void McpMonitor::Tick(double nowSec) {
    const double now = nowSec > 0.0 ? nowSec : NowSeconds();
    if (now - m_lastStatusScan >= 1.0) ScanStatus(now);
    if (now - m_lastActivityScan >= 0.5) ScanActivity();
}

std::string McpMonitor::ResolveScriptPath() const {
    return fs::JoinPath(paths::EngineRoot(), "tools/mcp/ge_mcp.py");
}

bool McpMonitor::RunScript(const std::vector<std::string>& args, int timeoutMs,
                           std::string* outError, bool containInJob) {
    const std::string root = paths::EngineRoot();
    platform::ProcessResult result =
        platform::RunProcessHidden("powershell.exe", args, root, timeoutMs, true, containInJob);
    if (!result.launched) {
        if (outError) *outError = "failed to launch powershell.exe";
        return false;
    }
    if (!result.exited || result.exitCode != 0) {
        if (outError) {
            std::ostringstream ss;
            ss << "script exited code " << result.exitCode;
            if (!result.output.empty()) ss << ": " << result.output.substr(0, 500);
            *outError = ss.str();
        }
        return false;
    }
    return true;
}

bool McpMonitor::StartHttp(std::string* outError) {
    const std::string script = fs::JoinPath(paths::EngineRoot(), "scripts/start_mcp_http.ps1");
    if (!fs::Exists(script)) {
        if (outError) *outError = "start_mcp_http.ps1 not found";
        return false;
    }
    // start_mcp_http.ps1 launches pythonw as a detached background server; do not put the
    // helper in a kill-on-close Job Object or the server dies when the script returns.
    return RunScript({"-NoProfile", "-ExecutionPolicy", "Bypass", "-File", script}, 30000,
                     outError, false);
}

bool McpMonitor::StopHttp(std::string* outError) {
    const std::string script = fs::JoinPath(paths::EngineRoot(), "scripts/start_mcp_http.ps1");
    if (!fs::Exists(script)) {
        if (outError) *outError = "start_mcp_http.ps1 not found";
        return false;
    }
    return RunScript({"-NoProfile", "-ExecutionPolicy", "Bypass", "-File", script, "-Stop"},
                     30000, outError);
}

bool McpMonitor::InstallClients(std::string* outError) {
    const std::string script = fs::JoinPath(paths::EngineRoot(), "scripts/install_mcp.ps1");
    if (!fs::Exists(script)) {
        if (outError) *outError = "install_mcp.ps1 not found";
        return false;
    }
    return RunScript({"-NoProfile", "-ExecutionPolicy", "Bypass", "-File", script,
                      "-Client", "auto"},
                     120000, outError);
}

} // namespace ge::ai
