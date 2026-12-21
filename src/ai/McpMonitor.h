#pragma once

#include <string>
#include <vector>

namespace ge::ai {

// One live ge_mcp.py server snapshot parsed from logs/mcp_status/<pid>.json.
struct McpServerInfo {
    int pid = 0;
    std::string transport;   // "stdio" | "http"
    std::string host;
    int port = 0;
    std::string client;
    std::string projectRoot;
    std::string version;
    double startedAt = 0.0;
    double lastHeartbeat = 0.0; // unix seconds
    int callCount = 0;
    std::string lastCallTool;
    bool lastCallOk = false;
    double lastCallTs = 0.0;
    int lastCallDurationMs = 0;
    bool stale = true;  // now - lastHeartbeat > 30s
    bool alive = false; // heartbeat-based liveness (== !stale)
};

// One line of logs/mcp_activity.jsonl.
struct McpActivityEvent {
    double ts = 0.0;
    int pid = 0;
    std::string transport;
    std::string client;
    std::string kind; // request|tool_call|tool_result|ai_request|ai_response|error
    std::string tool;
    bool ok = false;
    bool hasOk = false;
    int durationMs = 0;
    std::string summary;
};

// Reads the ge_mcp.py status directory and append-only activity stream for the AI panel.
// All file parsing is pure/static so unit tests can feed a temp directory. The monitor itself
// never spawns the MCP server; StartHttp/StopHttp/InstallClients only invoke the existing
// PowerShell scripts hidden (best-effort, user-triggered from the panel).
class McpMonitor {
public:
    static constexpr int kMaxEvents = 200;
    static constexpr double kStaleSeconds = 30.0;
    static constexpr size_t kMaxBytesPerRefresh = 512 * 1024;

    McpMonitor();
    explicit McpMonitor(std::string logDir); // test injection: <dir> is the logs directory

    void SetLogDir(std::string dir);
    const std::string& LogDir() const { return m_logDir; }
    std::string StatusDir() const;
    std::string ActivityFile() const;

    // Scans status files and increments the activity offset. nowSec <= 0 uses system time.
    void Refresh(double nowSec = -1.0);
    // Throttled refresh (status ~1s, activity ~0.5s); call once per UI frame.
    void Tick(double nowSec = -1.0);

    const std::vector<McpServerInfo>& Servers() const { return m_servers; }
    const std::vector<McpActivityEvent>& Events() const { return m_events; }

    // Best-effort hidden PowerShell actions. Returns false and fills outError on failure.
    bool StartHttp(std::string* outError = nullptr);
    bool StopHttp(std::string* outError = nullptr);
    bool InstallClients(std::string* outError = nullptr);

    // ---- pure helpers (unit tests) ----
    static std::string ResolveDefaultLogDir();
    static bool ParseStatusJson(const std::string& content, McpServerInfo& out, double nowSec);
    static bool ParseActivityLine(const std::string& line, McpActivityEvent& out);
    // Reads new bytes from path starting at offset; appends complete lines to out.
    // Returns the new offset. Handles rotation (file smaller than offset -> restart at 0).
    static size_t ReadNewEvents(const std::string& path, size_t offset, size_t maxBytes,
                                std::vector<McpActivityEvent>& out);
    static double NowSeconds();

private:
    void ScanStatus(double nowSec);
    void ScanActivity();
    std::string ResolveScriptPath() const;
    bool RunScript(const std::vector<std::string>& args, int timeoutMs, std::string* outError,
                   bool containInJob = true);

    std::string m_logDir;
    std::vector<McpServerInfo> m_servers;
    std::vector<McpActivityEvent> m_events;
    size_t m_activityOffset = 0;
    double m_lastStatusScan = -1e9;
    double m_lastActivityScan = -1e9;
};

} // namespace ge::ai
