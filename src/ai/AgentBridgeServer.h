#pragma once

#include "ai/ToolRegistry.h"
#include "core/ErrorCode.h"

#include <memory>
#include <string>

namespace ge::ai {

struct BridgeServerOptions {
    std::string tokenPath; // default logs/agent_bridge_token
    std::string logPath;   // default logs/ai_bridge.log
    int port = 0;          // 0 = random free loopback port
};

// Local MCP-style agent bridge (cpp-httplib). Binds only 127.0.0.1 (random port by default),
// requires a Bearer token stored in logs/agent_bridge_token, is disabled by default and
// exposes read tools plus proposal-only write tools (never modifies the project itself).
// Endpoints:
//   GET  /mcp/tools        (alias GET  /tools)          -> {"tools":[...]}
//   POST /mcp              JSON-RPC: initialize | tools/list | tools/call
//   POST /mcp/tools/call   (alias POST /tools/call)     -> {"name","arguments"} -> result
class AgentBridgeServer {
public:
    AgentBridgeServer();
    ~AgentBridgeServer();
    AgentBridgeServer(const AgentBridgeServer&) = delete;
    AgentBridgeServer& operator=(const AgentBridgeServer&) = delete;

    bool Start(ToolRegistry* tools, const ToolCallContext& baseContext,
               const BridgeServerOptions& options, ErrorCode* outError = nullptr);
    void Stop();
    bool IsRunning() const;

    int Port() const;
    std::string Token() const;
    std::string TokenPath() const;
    std::string LogPath() const;

    // 32 lowercase hex characters from a random 64-bit seed.
    static std::string GenerateToken();

private:
    struct Impl;
    std::unique_ptr<Impl> m_impl;
};

} // namespace ge::ai
