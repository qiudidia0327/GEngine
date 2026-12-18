#pragma once

#include "ai/AIProvider.h"
#include "ai/AiConfig.h"
#include "ai/AiSafety.h"
#include "ai/AiTypes.h"
#include "ai/EditorFacade.h"
#include "ai/ToolRegistry.h"

#include <atomic>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace ge {
class Scene;
}

namespace ge::ai {

struct AgentTurnResult {
    bool ok = false;
    bool cancelled = false;
    bool degraded = false; // a failed remote provider was replaced by the local mock
    ErrorCode error = ErrorCode::Ok;
    std::string errorMessage;
    std::string reply;
    std::vector<AiProposal> proposals;
    int rounds = 0;
    int promptTokens = 0;
    int completionTokens = 0;
};

// Tool-calling agent loop (max 5 rounds):
//   budget check -> provider chat (worker thread for async) -> execute read tools / collect
//   write proposals -> feed tool results back -> final reply.
// Sync RunTurn() is used by tests/headless; StartTurn()/PollTurn() drive the editor panel:
// network IO runs on a worker thread and results return through the main-thread poll, while
// tool execution, proposal application and the UndoStack stay on the main thread.
class AgentCore {
public:
    static constexpr int kMaxToolRounds = 5;
    static constexpr int kOutputReserveTokens = 512;
    static constexpr size_t kMaxHistoryMessages = 60;

    AgentCore();
    ~AgentCore();
    AgentCore(const AgentCore&) = delete;
    AgentCore& operator=(const AgentCore&) = delete;

    // ---- service wiring (main thread) ----
    void SetProvider(std::shared_ptr<AIProvider> provider);
    std::shared_ptr<AIProvider> Provider() const;
    void SetFallbackProvider(std::shared_ptr<AIProvider> fallback);
    void SetToolRegistry(ToolRegistry* registry) { m_tools = registry; }
    void SetEditorFacade(EditorFacade* facade) { m_facade = facade; }
    void SetScene(Scene* scene) { m_scene = scene; }
    void SetConfig(AiConfig* config) { m_config = config; }
    void SetBudget(TokenBudget* budget) { m_budget = budget; }
    void SetAudit(AuditLog* audit) { m_audit = audit; }
    void SetProjectRoot(const std::string& root) { m_projectRoot = root; }
    void SetContextProvider(std::function<std::string()> provider) {
        m_contextProvider = std::move(provider);
    }

    // ---- synchronous turn (tests / headless) ----
    AgentTurnResult RunTurn(const std::string& userMessage, std::atomic<bool>* cancel = nullptr);

    // ---- asynchronous turn (editor main loop polls) ----
    bool StartTurn(const std::string& userMessage);
    // Returns true once when the turn has finished; `outResult` receives the final result.
    bool PollTurn(AgentTurnResult& outResult);
    bool IsTurnRunning() const { return m_async.running && !m_async.finished; }
    void Cancel();
    void WaitForIdle();

    // ---- history / proposals ----
    const std::vector<AiChatMessage>& History() const { return m_history; }
    void ClearHistory();
    const std::vector<AiProposal>& Proposals() const { return m_proposals; }
    int FindProposalIndex(const std::string& id) const;
    bool ApplyProposal(size_t index, std::string* outMessage = nullptr);
    bool RejectProposal(size_t index, std::string* outMessage = nullptr);
    bool ApplyProposalById(const std::string& id, std::string* outMessage = nullptr);
    bool RejectProposalById(const std::string& id, std::string* outMessage = nullptr);

    const AgentTurnResult& LastResult() const { return m_lastResult; }
    const std::string& LastError() const { return m_lastError; }

private:
    struct AsyncJob {
        std::thread thread;
        std::atomic<bool> done{false};
        std::atomic<bool> cancel{false};
        AiChatResponse response;
        bool usedFallback = false;
        std::string originalError;
    };
    struct AsyncTurn {
        bool running = false;
        bool finished = false;
        AgentTurnResult result;
        std::vector<AiChatMessage> messages;
        ToolCallContext toolCtx;
    };

    std::string ActiveModel() const;
    std::vector<AiChatMessage> BuildRequestMessages() const;
    ToolCallContext MakeToolContext() const;
    bool CheckBudget(const std::vector<AiChatMessage>& messages, const nlohmann::json& tools,
                     std::string* outReason) const;
    AiChatResponse ChatWithFallback(const AiChatRequest& request, std::atomic<bool>* cancel,
                                    bool* outDegraded, std::string* outOriginalError);
    void ExecuteToolCalls(const std::vector<AiToolCall>& calls,
                          std::vector<AiChatMessage>& messages, ToolCallContext& toolCtx,
                          AgentTurnResult& result);
    bool ApplyProposalInternal(size_t index, bool automatic, std::string* outMessage);
    bool RejectProposalInternal(size_t index, std::string* outMessage);
    void AppendHistory(const AiChatMessage& message);
    void TrimHistory();
    void StartAsyncJob(const std::vector<AiChatMessage>& messages, const nlohmann::json& tools);
    void Audit(const std::string& event, const nlohmann::json& fields = nlohmann::json::object());
    void SetLastResult(const AgentTurnResult& result) { m_lastResult = result; }

    mutable std::mutex m_providerMutex;
    std::shared_ptr<AIProvider> m_provider;
    std::shared_ptr<AIProvider> m_fallback;
    ToolRegistry* m_tools = nullptr;
    EditorFacade* m_facade = nullptr;
    Scene* m_scene = nullptr;
    AiConfig* m_config = nullptr;
    TokenBudget* m_budget = nullptr;
    AuditLog* m_audit = nullptr;
    std::string m_projectRoot;
    std::function<std::string()> m_contextProvider;

    std::vector<AiChatMessage> m_history;
    std::vector<AiProposal> m_proposals;
    int m_proposalCounter = 0;
    std::atomic<bool> m_cancelRequested{false};
    AgentTurnResult m_lastResult;
    std::string m_lastError;

    AsyncTurn m_async;
    std::unique_ptr<AsyncJob> m_job;
};

} // namespace ge::ai
