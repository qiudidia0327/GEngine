#pragma once

#include "ai/AgentCore.h"
#include "ai/AiConfig.h"
#include "ai/AiSafety.h"
#include "ai/ContextBuilder.h"
#include "ai/McpMonitor.h"
#include "ai/ToolRegistry.h"
#include "core/ErrorCode.h"

#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <thread>

namespace ge {
class Scene;
}

namespace ge::ai {

class AgentBridgeServer;

// Asynchronous "Test connection" result for the AI connection wizard (stage 18).
enum class AiConnectionTestState { Idle, Running, Success, Failed };

// Context for a code-editor inline edit (Ctrl+K). All strings are UTF-8.
struct InlineEditContext {
    std::string file;
    std::string language;
    int line = 0; // 0-based target line
    std::string lineText;
    std::string selectionText;
    std::string beforeLines;
    std::string afterLines;
};

struct InlineEditResult {
    bool ok = false;
    bool cancelled = false;
    std::string reply;         // raw provider output (code block extracted by the editor)
    std::string errorMessage;
};

using InlineEditCallback = std::function<void(const InlineEditResult&)>;

// Facade of the stage-15 AI subsystem used by the editor: owns config, tool registry, token
// budget, audit log, agent core and the optional local bridge server. Everything except the
// network IO (worker thread inside AgentCore) runs on the main thread.
class AiRuntime {
public:
    AiRuntime();
    ~AiRuntime();
    AiRuntime(const AiRuntime&) = delete;
    AiRuntime& operator=(const AiRuntime&) = delete;

    bool Initialize(Scene* scene, EditorFacade* facade, const std::string& configPath = "",
                    const std::string& auditPath = "");
    void Shutdown();
    // Drives asynchronous turns; call once per frame on the main thread.
    void Update();

    AiConfig& Config() { return m_config; }
    const AiConfig& Config() const { return m_config; }
    bool SaveConfig(ErrorCode* outError = nullptr);
    void RebuildProvider();

    AgentCore& Core() { return m_core; }
    const AgentCore& Core() const { return m_core; }
    ToolRegistry& Tools() { return m_tools; }
    TokenBudget& Budget() { return m_budget; }
    AuditLog& Audit() { return m_audit; }
    EditorFacade* Facade() const { return m_facade; }
    void SetScene(Scene* scene);
    void SetFacade(EditorFacade* facade);

    // ---- config helpers (panel) ----
    void SetPermission(AiPermission permission);
    void SetActiveProvider(const std::string& providerId);
    void SetSendContext(bool enabled);
    ContextOptions MakeContextOptions() const;
    std::string BuildContextText() const;
    bool TestActiveProvider(std::string* outMessage = nullptr);
    // Runs provider->TestConnection on a worker thread (never blocks the UI). Poll with
    // ConnectionTestState()/ConnectionTestMessage(); call Update() once per frame.
    bool StartConnectionTest(const AiProviderConfig& provider);
    AiConnectionTestState ConnectionTestState() const;
    std::string ConnectionTestMessage() const;
    void ResetConnectionTest();

    // ---- bridge (disabled by default, loopback + Bearer token) ----
    bool SetBridgeEnabled(bool enabled, std::string* outMessage = nullptr);
    bool IsBridgeEnabled() const { return m_bridgeEnabled; }
    int BridgePort() const { return m_bridgePort; }
    std::string BridgeToken() const { return m_bridgeToken; }

    // ---- chat ----
    bool SendUserMessage(const std::string& text);
    void CancelTurn() { m_core.Cancel(); }
    bool IsTurnRunning() const { return m_core.IsTurnRunning(); }
    void SendErrorToChat(const std::string& logLine);
    const std::string& LastError() const { return m_lastError; }
    const std::string& ConfigPath() const { return m_configPath; }
    bool IsInitialized() const { return m_initialized; }

    // ---- MCP status / activity monitor (reads logs/mcp_status + jsonl) ----
    McpMonitor& Monitor() { return *m_mcpMonitor; }
    const McpMonitor& Monitor() const { return *m_mcpMonitor; }

    // ---- inline code edit (Ctrl+K) ----
    // Runs the active provider on a worker thread; the callback is invoked on the main
    // thread from Update(). Returns false when another inline request is running.
    bool RequestInlineEdit(const std::string& instruction, const InlineEditContext& context,
                           InlineEditCallback callback);
    void CancelInlineEdit();
    bool IsInlineEditRunning() const;
    // Queues a deterministic reply for the local mock provider (headless tests / demos).
    void EnqueueInlineMockReply(const std::string& reply);

private:
    AiConfig m_config;
    std::string m_configPath;
    ToolRegistry m_tools;
    TokenBudget m_budget;
    AuditLog m_audit;
    AgentCore m_core;
    std::shared_ptr<AIProvider> m_mock;
    std::unique_ptr<AgentBridgeServer> m_bridge;
    std::unique_ptr<McpMonitor> m_mcpMonitor;
    struct InlineJob;
    std::unique_ptr<InlineJob> m_inlineJob;
    EditorFacade* m_facade = nullptr;
    Scene* m_scene = nullptr;
    bool m_initialized = false;
    bool m_bridgeEnabled = false;
    int m_bridgePort = 0;
    std::string m_bridgeToken;
    std::string m_lastError;

    // Async connection test worker state (guarded by m_testMutex).
    mutable std::mutex m_testMutex;
    std::thread m_testThread;
    AiConnectionTestState m_testState = AiConnectionTestState::Idle;
    std::string m_testMessage;
};

} // namespace ge::ai
