#include "ai/AgentBridgeServer.h"

#include "ai/AiSafety.h"
#include "httplib/httplib.h"
#include "log/Logger.h"
#include "platform/FileSystem.h"
#include "platform/Paths.h"

#include <atomic>
#include <cstdio>
#include <fstream>
#include <mutex>
#include <random>
#include <sstream>
#include <thread>

namespace ge::ai {

namespace {

std::string Trim(const std::string& s) {
    size_t start = 0;
    while (start < s.size() && (s[start] == ' ' || s[start] == '\r' || s[start] == '\n' ||
                                s[start] == '\t')) {
        ++start;
    }
    size_t end = s.size();
    while (end > start && (s[end - 1] == ' ' || s[end - 1] == '\r' || s[end - 1] == '\n' ||
                           s[end - 1] == '\t')) {
        --end;
    }
    return s.substr(start, end - start);
}

} // namespace

struct AgentBridgeServer::Impl {
    ToolRegistry* tools = nullptr;
    ToolCallContext baseContext;
    BridgeServerOptions options;
    std::string token;
    std::string tokenPath;
    std::string logPath;
    int port = 0;
    std::atomic<bool> running{false};
    std::atomic<int> proposalCounter{0};
    std::unique_ptr<httplib::Server> server;
    std::thread thread;
    mutable std::mutex logMutex;
    std::mutex callMutex;

    void LogLine(const std::string& method, const std::string& path, int status,
                 const std::string& detail = "") {
        std::lock_guard<std::mutex> lock(logMutex);
        if (logPath.empty()) return;
        fs::CreateParentDirectories(logPath);
        std::ofstream out(logPath, std::ios::app | std::ios::binary);
        if (!out) return;
        out << LocalTimestamp() << " " << method << " " << path << " status=" << status;
        if (!detail.empty()) out << " " << detail;
        out << "\n";
    }

    bool Authorized(const httplib::Request& req, httplib::Response& res,
                    const std::string& method, const std::string& path) {
        const std::string expected = "Bearer " + token;
        const std::string header = req.get_header_value("Authorization");
        if (!header.empty() && header == expected) return true;
        res.status = 401;
        res.set_content(nlohmann::json{{"error", "unauthorized"}}.dump(), "application/json");
        LogLine(method, path, 401, "unauthorized");
        return false;
    }

    nlohmann::json CallTool(const std::string& name, const nlohmann::json& args, bool& outOk) {
        nlohmann::json out = nlohmann::json::object();
        if (tools == nullptr) {
            outOk = false;
            out["ok"] = false;
            out["error"] = "tool registry is not available";
            return out;
        }
        std::lock_guard<std::mutex> lock(callMutex);
        ToolCallContext ctx = baseContext;
        ctx.proposalCounter = proposalCounter.fetch_add(1);
        const nlohmann::json safeArgs = args.is_null() ? nlohmann::json::object() : args;
        ToolExecutionResult tr = tools->Call(name, safeArgs, ctx);
        outOk = tr.ok;
        out["ok"] = tr.ok;
        out["tool"] = name;
        out["text"] = tr.text;
        out["output"] = tr.output;
        if (tr.blocked) out["blocked"] = true;
        if (!tr.ok) out["error"] = tr.errorMessage;
        if (tr.producedProposal) {
            out["proposal"] = ProposalToJson(tr.proposal);
            Audit("bridge_proposal", name, tr.proposal.id);
        } else {
            Audit("bridge_tool", name, tr.ok ? "ok" : tr.errorMessage);
        }
        return out;
    }

    void Audit(const std::string& event, const std::string& name, const std::string& detail) {
        (void)event;
        LogLine("TOOL", name, 200, detail);
    }

    void RegisterRoutes() {
        const auto toolsHandler = [this](const httplib::Request& req, httplib::Response& res) {
            if (!Authorized(req, res, "GET", req.path)) return;
            nlohmann::json body = {{"protocol", "mcp"},
                                   {"version", "1.0"},
                                   {"tools", tools != nullptr ? tools->ToMcpTools()
                                                              : nlohmann::json::array()}};
            res.status = 200;
            res.set_content(body.dump(), "application/json");
            LogLine("GET", req.path, 200);
        };
        server->Get("/mcp/tools", toolsHandler);
        server->Get("/tools", toolsHandler);

        const auto rpcHandler = [this](const httplib::Request& req, httplib::Response& res) {
            if (!Authorized(req, res, "POST", req.path)) return;
            nlohmann::json doc = nlohmann::json::parse(req.body, nullptr, false);
            if (doc.is_discarded() || !doc.is_object()) {
                res.status = 400;
                res.set_content(nlohmann::json{{"error", "invalid JSON body"}}.dump(),
                                "application/json");
                LogLine("POST", req.path, 400, "invalid_json");
                return;
            }
            const std::string method = doc.value("method", "");
            nlohmann::json response = {{"jsonrpc", "2.0"}};
            if (doc.contains("id")) response["id"] = doc["id"];
            else response["id"] = nullptr;

            if (method == "initialize") {
                response["result"] = {{"protocolVersion", "2024-11-05"},
                                      {"serverInfo", {{"name", "GEngine"}, {"version", "0.13.0"}}},
                                      {"capabilities", {{"tools", nlohmann::json::object()}}}};
                res.status = 200;
                res.set_content(response.dump(), "application/json");
                LogLine("POST", req.path, 200, "initialize");
                return;
            }
            if (method == "tools/list") {
                response["result"] = {{"tools", tools != nullptr ? tools->ToMcpTools()
                                                                 : nlohmann::json::array()}};
                res.status = 200;
                res.set_content(response.dump(), "application/json");
                LogLine("POST", req.path, 200, "tools/list");
                return;
            }
            if (method == "tools/call") {
                const auto params = doc.value("params", nlohmann::json::object());
                if (!params.is_object() || !params.contains("name") || !params["name"].is_string()) {
                    response["error"] = {{"code", -32602}, {"message", "missing tool name"}};
                    res.status = 200;
                    res.set_content(response.dump(), "application/json");
                    LogLine("POST", req.path, 200, "tools/call invalid");
                    return;
                }
                const std::string name = params["name"].get<std::string>();
                const nlohmann::json args = params.value("arguments", nlohmann::json::object());
                bool ok = false;
                const nlohmann::json toolResult = CallTool(name, args, ok);
                nlohmann::json result = {{"content",
                                          nlohmann::json::array({{{"type", "text"},
                                                                  {"text", toolResult.value("text", "")}}})},
                                         {"isError", !ok},
                                         {"output", toolResult.value("output", nlohmann::json::object())}};
                if (toolResult.contains("proposal")) result["proposal"] = toolResult["proposal"];
                response["result"] = std::move(result);
                res.status = 200;
                res.set_content(response.dump(), "application/json");
                LogLine("POST", req.path, 200, "tools/call " + name);
                return;
            }
            response["error"] = {{"code", -32601}, {"message", "Method not found"}};
            res.status = 200;
            res.set_content(response.dump(), "application/json");
            LogLine("POST", req.path, 200, "unknown_method");
        };
        server->Post("/mcp", rpcHandler);

        const auto callHandler = [this](const httplib::Request& req, httplib::Response& res) {
            if (!Authorized(req, res, "POST", req.path)) return;
            nlohmann::json doc = nlohmann::json::parse(req.body, nullptr, false);
            if (doc.is_discarded() || !doc.is_object() || !doc.contains("name") ||
                !doc["name"].is_string()) {
                res.status = 400;
                res.set_content(
                    nlohmann::json{{"error", "body must be {\"name\":\"tool\",\"arguments\":{...}}"}}
                        .dump(),
                    "application/json");
                LogLine("POST", req.path, 400, "invalid_json");
                return;
            }
            const std::string name = doc["name"].get<std::string>();
            const nlohmann::json args = doc.value("arguments", nlohmann::json::object());
            bool ok = false;
            const nlohmann::json result = CallTool(name, args, ok);
            res.status = 200;
            res.set_content(result.dump(), "application/json");
            LogLine("POST", req.path, 200, "call " + name);
        };
        server->Post("/mcp/tools/call", callHandler);
        server->Post("/tools/call", callHandler);
    }
};

AgentBridgeServer::AgentBridgeServer() = default;

AgentBridgeServer::~AgentBridgeServer() { Stop(); }

std::string AgentBridgeServer::GenerateToken() {
    std::random_device rd;
    std::mt19937_64 gen((static_cast<uint64_t>(rd()) << 32) ^ static_cast<uint64_t>(rd()));
    std::uniform_int_distribution<uint64_t> dist;
    uint64_t a = dist(gen);
    uint64_t b = dist(gen);
    char buf[33];
    std::snprintf(buf, sizeof(buf), "%016llx%016llx", static_cast<unsigned long long>(a),
                  static_cast<unsigned long long>(b));
    return std::string(buf);
}

bool AgentBridgeServer::Start(ToolRegistry* tools, const ToolCallContext& baseContext,
                              const BridgeServerOptions& options, ErrorCode* outError) {
    if (outError != nullptr) *outError = ErrorCode::Ok;
    Stop();
    if (tools == nullptr) {
        if (outError != nullptr) *outError = ErrorCode::AiBridgeFailed;
        GE_ERROR("ai", ErrorCode::AiBridgeFailed, "Cannot start agent bridge without a tool registry");
        return false;
    }

    m_impl = std::make_unique<Impl>();
    Impl& impl = *m_impl;
    impl.tools = tools;
    impl.baseContext = baseContext;
    impl.options = options;
    impl.tokenPath = options.tokenPath.empty()
                         ? fs::JoinPath(paths::LogsDir(), "agent_bridge_token")
                         : options.tokenPath;
    impl.logPath = options.logPath.empty() ? fs::JoinPath(paths::LogsDir(), "ai_bridge.log")
                                           : options.logPath;

    // Reuse the existing token file (trimmed) or generate a fresh random token.
    std::string existing;
    if (fs::ReadTextFile(impl.tokenPath, existing)) {
        existing = Trim(existing);
        if (existing.size() >= 16) impl.token = existing;
    }
    if (impl.token.empty()) {
        impl.token = GenerateToken();
        fs::CreateParentDirectories(impl.tokenPath);
        if (!fs::WriteTextFile(impl.tokenPath, impl.token + "\n")) {
            GE_WARNF("ai", ErrorCode::AiBridgeFailed, "Cannot write bridge token file '%s'",
                     impl.tokenPath.c_str());
        }
    }

    impl.server = std::make_unique<httplib::Server>();
    impl.RegisterRoutes();

    bool bound = false;
    if (options.port > 0) {
        bound = impl.server->bind_to_port("127.0.0.1", options.port);
        impl.port = bound ? options.port : 0;
    } else {
        impl.port = impl.server->bind_to_any_port("127.0.0.1");
        bound = impl.port > 0;
    }
    if (!bound) {
        GE_ERROR("ai", ErrorCode::AiBridgeFailed,
                 "Failed to bind agent bridge on 127.0.0.1 (port=" +
                     std::to_string(options.port) + ")");
        impl.LogLine("START", "/", 0, "bind_failed");
        m_impl.reset();
        if (outError != nullptr) *outError = ErrorCode::AiBridgeFailed;
        return false;
    }

    impl.running.store(true);
    Impl* raw = m_impl.get();
    impl.thread = std::thread([raw]() {
        raw->server->listen_after_bind();
        raw->running.store(false);
    });
    impl.server->wait_until_ready();
    GE_INFOF("ai", ErrorCode::Ok,
             "Agent bridge listening on http://127.0.0.1:%d (Bearer token file: %s)",
             impl.port, impl.tokenPath.c_str());
    return true;
}

void AgentBridgeServer::Stop() {
    if (!m_impl) return;
    if (m_impl->server) m_impl->server->stop();
    if (m_impl->thread.joinable()) m_impl->thread.join();
    m_impl->running.store(false);
    m_impl.reset();
}

bool AgentBridgeServer::IsRunning() const {
    return m_impl != nullptr && m_impl->running.load() && m_impl->server != nullptr &&
           m_impl->server->is_running();
}

int AgentBridgeServer::Port() const { return m_impl ? m_impl->port : 0; }
std::string AgentBridgeServer::Token() const { return m_impl ? m_impl->token : std::string(); }
std::string AgentBridgeServer::TokenPath() const {
    return m_impl ? m_impl->tokenPath : std::string();
}
std::string AgentBridgeServer::LogPath() const { return m_impl ? m_impl->logPath : std::string(); }

} // namespace ge::ai
