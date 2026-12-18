#include "ai/AgentCore.h"

#include "ai/ContextBuilder.h"
#include "log/Logger.h"
#include "platform/Paths.h"

#include <exception>

namespace ge::ai {

namespace {

std::string TruncateText(const std::string& s, size_t maxChars) {
    if (s.size() <= maxChars) return s;
    return s.substr(0, maxChars) + "...";
}

std::string ProviderId(const std::shared_ptr<AIProvider>& provider) {
    return provider ? provider->Id() : std::string("none");
}

} // namespace

AgentCore::AgentCore() = default;

AgentCore::~AgentCore() { WaitForIdle(); }

void AgentCore::SetProvider(std::shared_ptr<AIProvider> provider) {
    std::lock_guard<std::mutex> lock(m_providerMutex);
    m_provider = std::move(provider);
}

std::shared_ptr<AIProvider> AgentCore::Provider() const {
    std::lock_guard<std::mutex> lock(m_providerMutex);
    return m_provider;
}

void AgentCore::SetFallbackProvider(std::shared_ptr<AIProvider> fallback) {
    std::lock_guard<std::mutex> lock(m_providerMutex);
    m_fallback = std::move(fallback);
}

void AgentCore::Audit(const std::string& event, const nlohmann::json& fields) {
    if (m_audit != nullptr) m_audit->Log(event, fields);
}

std::string AgentCore::ActiveModel() const {
    if (m_config == nullptr) return std::string();
    if (const AiProviderConfig* provider = m_config->ActiveProvider()) return provider->model;
    return std::string();
}

ToolCallContext AgentCore::MakeToolContext() const {
    ToolCallContext ctx;
    ctx.scene = m_scene;
    ctx.facade = m_facade;
    ctx.permission = m_config != nullptr ? m_config->permission : AiPermission::ConfirmEveryTime;
    ctx.projectRoot = m_projectRoot.empty() ? paths::ProjectRoot() : m_projectRoot;
    ctx.proposalCounter = m_proposalCounter;
    return ctx;
}

std::vector<AiChatMessage> AgentCore::BuildRequestMessages() const {
    std::vector<AiChatMessage> messages;
    AiChatMessage system;
    system.role = AiRole::System;
    std::string prompt = ContextBuilder::SystemPrompt();
    if (m_contextProvider) {
        const std::string context = m_contextProvider();
        if (!context.empty()) prompt += "\n\n# Context (clipped summary)\n" + context;
    }
    system.content = std::move(prompt);
    messages.push_back(std::move(system));
    for (const auto& message : m_history) messages.push_back(message);
    return messages;
}

bool AgentCore::CheckBudget(const std::vector<AiChatMessage>& messages, const nlohmann::json& tools,
                            std::string* outReason) const {
    if (m_budget == nullptr) return true;
    int estimate = EstimateTokens(messages) + kOutputReserveTokens;
    if (!tools.empty()) estimate += EstimateTokens(tools.dump());
    return m_budget->CanSpend(estimate, outReason);
}

AiChatResponse AgentCore::ChatWithFallback(const AiChatRequest& request, std::atomic<bool>* cancel,
                                           bool* outDegraded, std::string* outOriginalError) {
    if (outDegraded != nullptr) *outDegraded = false;
    if (outOriginalError != nullptr) outOriginalError->clear();

    std::shared_ptr<AIProvider> primary;
    std::shared_ptr<AIProvider> fallback;
    {
        std::lock_guard<std::mutex> lock(m_providerMutex);
        primary = m_provider ? m_provider : m_fallback;
        fallback = m_fallback;
    }
    if (!primary) {
        AiChatResponse response;
        response.error = ErrorCode::AiConfigInvalid;
        response.errorMessage = "no AI provider configured";
        return response;
    }

    AiChatResponse response;
    try {
        response = primary->Chat(request, cancel);
    } catch (const std::exception& e) {
        response = AiChatResponse{};
        response.error = ErrorCode::AiProviderError;
        response.errorMessage = e.what();
    } catch (...) {
        response = AiChatResponse{};
        response.error = ErrorCode::AiProviderError;
        response.errorMessage = "unknown provider exception";
    }

    const bool cancelRequested = cancel != nullptr && cancel->load();
    if (response.cancelled || cancelRequested) {
        response.cancelled = true;
        return response;
    }
    if (!response.ok && primary->Type() != "mock" && fallback && fallback != primary) {
        if (outDegraded != nullptr) *outDegraded = true;
        if (outOriginalError != nullptr) *outOriginalError = response.errorMessage;
        AiChatResponse fallbackResponse;
        try {
            fallbackResponse = fallback->Chat(request, cancel);
            fallbackResponse.mock = true;
        } catch (const std::exception& e) {
            fallbackResponse = AiChatResponse{};
            fallbackResponse.error = ErrorCode::AiProviderError;
            fallbackResponse.errorMessage = e.what();
        } catch (...) {
            fallbackResponse = AiChatResponse{};
            fallbackResponse.error = ErrorCode::AiProviderError;
            fallbackResponse.errorMessage = "unknown fallback provider exception";
        }
        return fallbackResponse;
    }
    return response;
}

void AgentCore::AppendHistory(const AiChatMessage& message) { m_history.push_back(message); }

void AgentCore::TrimHistory() {
    while (m_history.size() > kMaxHistoryMessages) m_history.erase(m_history.begin());
    while (!m_history.empty() && m_history.front().role == AiRole::Tool) {
        m_history.erase(m_history.begin());
    }
}

void AgentCore::ClearHistory() { m_history.clear(); }

void AgentCore::ExecuteToolCalls(const std::vector<AiToolCall>& calls,
                                 std::vector<AiChatMessage>& messages, ToolCallContext& toolCtx,
                                 AgentTurnResult& result) {
    for (const auto& call : calls) {
        AiChatMessage toolMsg;
        toolMsg.role = AiRole::Tool;
        toolMsg.toolCallId = call.id;
        toolMsg.toolName = call.name;

        nlohmann::json args = nlohmann::json::parse(
            call.arguments.empty() ? "{}" : call.arguments, nullptr, false);
        if (args.is_discarded() || !args.is_object()) {
            toolMsg.isError = true;
            toolMsg.content = "Error: tool arguments are not a valid JSON object";
            messages.push_back(toolMsg);
            AppendHistory(toolMsg);
            Audit("tool_call", {{"tool", call.name},
                                {"args", TruncateText(call.arguments, 200)},
                                {"ok", false},
                                {"error", "invalid arguments"}});
            continue;
        }

        const ToolRegistry::ToolEntry* entry = m_tools != nullptr ? m_tools->Find(call.name) : nullptr;
        if (entry == nullptr) {
            toolMsg.isError = true;
            toolMsg.content = "Error: unknown tool '" + call.name + "'";
            messages.push_back(toolMsg);
            AppendHistory(toolMsg);
            Audit("tool_call", {{"tool", call.name}, {"ok", false}, {"error", "unknown tool"}});
            continue;
        }
        if (entry->write && m_config != nullptr && m_config->permission == AiPermission::ReadOnly) {
            toolMsg.isError = true;
            toolMsg.content = "Error: read-only permission mode disables write tool '" + call.name +
                              "'. Describe the suggested change instead.";
            messages.push_back(toolMsg);
            AppendHistory(toolMsg);
            Audit("blocked", {{"reason", "permission"}, {"tool", call.name}});
            continue;
        }

        ToolExecutionResult tr = m_tools->Call(call.name, args, toolCtx);
        Audit("tool_call", {{"tool", call.name},
                            {"args", TruncateText(call.arguments, 240)},
                            {"ok", tr.ok},
                            {"blocked", tr.blocked},
                            {"proposal_id", tr.producedProposal ? tr.proposal.id : std::string()}});
        if (tr.blocked) {
            Audit("blocked",
                  {{"reason", "sensitive"}, {"tool", call.name}, {"message", tr.errorMessage}});
        }

        std::string toolText = tr.text;
        if (tr.producedProposal) {
            const size_t index = m_proposals.size();
            m_proposals.push_back(tr.proposal);
            bool autoApplied = false;
            std::string applyMessage;
            if (m_config != nullptr && m_config->permission == AiPermission::AutoApproveLowRisk &&
                !tr.proposal.highRisk) {
                autoApplied = ApplyProposalInternal(index, true, &applyMessage);
            }
            Audit("proposal", {{"proposal_id", m_proposals[index].id},
                               {"tool", m_proposals[index].tool},
                               {"target", m_proposals[index].target},
                               {"high_risk", m_proposals[index].highRisk},
                               {"summary", m_proposals[index].summary},
                               {"status", m_proposals[index].status}});
            result.proposals.push_back(m_proposals[index]);
            if (autoApplied) {
                toolText = "Proposal " + m_proposals[index].id +
                           " was auto-approved (low risk) and applied: " +
                           m_proposals[index].resultMessage;
            } else if (m_proposals[index].status == "pending" && autoApplied == false &&
                       m_config != nullptr &&
                       m_config->permission == AiPermission::AutoApproveLowRisk &&
                       !m_proposals[index].highRisk) {
                toolText = "Proposal " + m_proposals[index].id + " created (" +
                           m_proposals[index].summary +
                           ") but auto-apply failed: " + m_proposals[index].resultMessage +
                           ". Awaiting user confirmation.";
            } else {
                toolText = "Proposal " + m_proposals[index].id + " created (" +
                           m_proposals[index].summary +
                           "). Awaiting user confirmation; do not assume it is applied.";
            }
            toolMsg.isError = !tr.ok;
        } else {
            toolMsg.isError = !tr.ok;
            if (toolText.empty()) {
                toolText = tr.ok ? tr.output.dump() : ("Error: " + tr.errorMessage);
            }
        }
        toolMsg.content = toolText;
        messages.push_back(toolMsg);
        AppendHistory(toolMsg);
    }
}

bool AgentCore::ApplyProposalInternal(size_t index, bool automatic, std::string* outMessage) {
    if (index >= m_proposals.size()) {
        if (outMessage != nullptr) *outMessage = "invalid proposal index";
        return false;
    }
    AiProposal& proposal = m_proposals[index];
    if (proposal.status != "pending") {
        if (outMessage != nullptr) *outMessage = "proposal is not pending";
        return false;
    }
    if (automatic && proposal.highRisk) {
        if (outMessage != nullptr) *outMessage = "high-risk proposals always require confirmation";
        return false;
    }
    if (m_config != nullptr && m_config->permission == AiPermission::ReadOnly) {
        Audit("blocked", {{"reason", "permission"}, {"proposal_id", proposal.id}});
        if (outMessage != nullptr) *outMessage = "read-only permission mode";
        return false;
    }
    if (m_facade == nullptr) {
        if (outMessage != nullptr) *outMessage = "editor facade is not available";
        return false;
    }
    std::string message;
    bool ok = false;
    try {
        ok = m_facade->ApplyProposal(proposal, &message);
    } catch (const std::exception& e) {
        message = e.what();
        ok = false;
    } catch (...) {
        message = "unknown exception while applying proposal";
        ok = false;
    }
    if (ok) {
        proposal.status = "applied";
        proposal.resultMessage = message.empty() ? "applied" : message;
        Audit("apply", {{"proposal_id", proposal.id},
                        {"tool", proposal.tool},
                        {"target", proposal.target},
                        {"automatic", automatic}});
        if (outMessage != nullptr) *outMessage = proposal.resultMessage;
        return true;
    }
    proposal.resultMessage = message;
    Audit("apply_failed", {{"proposal_id", proposal.id}, {"tool", proposal.tool}, {"error", message}});
    if (outMessage != nullptr) *outMessage = message.empty() ? "apply failed" : message;
    return false;
}

bool AgentCore::RejectProposalInternal(size_t index, std::string* outMessage) {
    if (index >= m_proposals.size()) {
        if (outMessage != nullptr) *outMessage = "invalid proposal index";
        return false;
    }
    AiProposal& proposal = m_proposals[index];
    if (proposal.status != "pending") {
        if (outMessage != nullptr) *outMessage = "proposal is not pending";
        return false;
    }
    std::string message = "rejected";
    if (m_facade != nullptr) {
        try {
            m_facade->RejectProposal(proposal, &message);
        } catch (...) {
        }
    }
    proposal.status = "rejected";
    proposal.resultMessage = message;
    Audit("reject", {{"proposal_id", proposal.id}, {"tool", proposal.tool}, {"target", proposal.target}});
    if (outMessage != nullptr) *outMessage = proposal.resultMessage;
    return true;
}

int AgentCore::FindProposalIndex(const std::string& id) const {
    for (size_t i = 0; i < m_proposals.size(); ++i) {
        if (m_proposals[i].id == id) return static_cast<int>(i);
    }
    return -1;
}

bool AgentCore::ApplyProposal(size_t index, std::string* outMessage) {
    const bool ok = ApplyProposalInternal(index, false, outMessage);
    if (ok) SetLastResult(m_lastResult); // keep last result in sync (proposals snapshot not authoritative)
    return ok;
}

bool AgentCore::RejectProposal(size_t index, std::string* outMessage) {
    return RejectProposalInternal(index, outMessage);
}

bool AgentCore::ApplyProposalById(const std::string& id, std::string* outMessage) {
    const int index = FindProposalIndex(id);
    if (index < 0) {
        if (outMessage != nullptr) *outMessage = "proposal not found: " + id;
        return false;
    }
    return ApplyProposal(static_cast<size_t>(index), outMessage);
}

bool AgentCore::RejectProposalById(const std::string& id, std::string* outMessage) {
    const int index = FindProposalIndex(id);
    if (index < 0) {
        if (outMessage != nullptr) *outMessage = "proposal not found: " + id;
        return false;
    }
    return RejectProposal(static_cast<size_t>(index), outMessage);
}

AgentTurnResult AgentCore::RunTurn(const std::string& userMessage, std::atomic<bool>* cancel) {
    AgentTurnResult result;
    m_cancelRequested.store(false);
    m_lastError.clear();

    AiChatMessage userMsg;
    userMsg.role = AiRole::User;
    userMsg.content = userMessage;
    AppendHistory(userMsg);
    TrimHistory();

    std::vector<AiChatMessage> messages = BuildRequestMessages();
    ToolCallContext toolCtx = MakeToolContext();
    const nlohmann::json tools =
        m_tools != nullptr ? m_tools->ToOpenAiTools() : nlohmann::json::array();
    const std::string model = ActiveModel();
    const std::string providerId = ProviderId(Provider());
    std::atomic<bool>* cancelPtr = cancel != nullptr ? cancel : &m_cancelRequested;
    const auto isCancelled = [&]() {
        return (cancel != nullptr && cancel->load()) || m_cancelRequested.load();
    };

    for (int round = 1; round <= kMaxToolRounds; ++round) {
        if (isCancelled()) {
            result.cancelled = true;
            result.error = ErrorCode::AiNetworkFailed;
            result.errorMessage = "cancelled";
            break;
        }
        std::string budgetReason;
        if (!CheckBudget(messages, tools, &budgetReason)) {
            result.ok = false;
            result.error = ErrorCode::AiBudgetExceeded;
            result.errorMessage = budgetReason;
            Audit("blocked", {{"reason", "budget"}, {"round", round}, {"message", budgetReason}});
            GE_WARN("ai", ErrorCode::AiBudgetExceeded, budgetReason);
            m_lastError = budgetReason;
            break;
        }

        AiChatRequest request;
        request.model = model;
        request.messages = messages;
        request.tools = tools;
        bool degraded = false;
        std::string originalError;
        AiChatResponse response = ChatWithFallback(request, cancelPtr, &degraded, &originalError);
        if (degraded) {
            result.degraded = true;
            Audit("fallback", {{"provider", providerId}, {"error", originalError}});
            GE_WARNF("ai", ErrorCode::AiNetworkFailed,
                     "AI provider unavailable (%s); degraded to local mock", originalError.c_str());
        }
        if (response.cancelled || isCancelled()) {
            result.cancelled = true;
            result.error = ErrorCode::AiNetworkFailed;
            result.errorMessage = "cancelled";
            break;
        }
        if (!response.ok) {
            result.ok = false;
            result.error = response.error;
            result.errorMessage = response.errorMessage;
            Audit("chat", {{"ok", false},
                           {"provider", providerId},
                           {"model", model},
                           {"error", response.errorMessage}});
            GE_ERROR("ai", response.error, "AI request failed: " + response.errorMessage);
            m_lastError = response.errorMessage;
            break;
        }

        result.rounds = round;
        result.promptTokens += response.promptTokens;
        result.completionTokens += response.completionTokens;
        if (m_budget != nullptr) m_budget->RecordUsage(response.promptTokens, response.completionTokens);
        Audit("chat", {{"ok", true},
                       {"provider", providerId},
                       {"model", model},
                       {"prompt_tokens", response.promptTokens},
                       {"completion_tokens", response.completionTokens},
                       {"round", round},
                       {"degraded", degraded},
                       {"mock", response.mock}});

        if (!response.toolCalls.empty()) {
            AiChatMessage assistant;
            assistant.role = AiRole::Assistant;
            assistant.content = response.content;
            assistant.toolCalls = response.toolCalls;
            messages.push_back(assistant);
            AppendHistory(assistant);
            ExecuteToolCalls(response.toolCalls, messages, toolCtx, result);
            if (isCancelled()) {
                result.cancelled = true;
                result.error = ErrorCode::AiNetworkFailed;
                result.errorMessage = "cancelled";
                break;
            }
            if (round == kMaxToolRounds) {
                result.ok = true;
                result.reply = response.content.empty() ? "(reached max tool rounds)" : response.content;
                Audit("max_rounds", {{"rounds", round}});
                break;
            }
            continue;
        }

        AiChatMessage assistant;
        assistant.role = AiRole::Assistant;
        assistant.content = response.content;
        messages.push_back(assistant);
        AppendHistory(assistant);
        result.ok = true;
        result.reply = response.content;
        break;
    }

    m_proposalCounter = toolCtx.proposalCounter;
    TrimHistory();
    SetLastResult(result);
    if (!result.ok && !result.cancelled && !result.errorMessage.empty()) {
        m_lastError = result.errorMessage;
    }
    return result;
}

void AgentCore::StartAsyncJob(const std::vector<AiChatMessage>& messages, const nlohmann::json& tools) {
    AiChatRequest request;
    request.model = ActiveModel();
    request.messages = messages;
    request.tools = tools;

    std::shared_ptr<AIProvider> primary;
    std::shared_ptr<AIProvider> fallback;
    {
        std::lock_guard<std::mutex> lock(m_providerMutex);
        primary = m_provider ? m_provider : m_fallback;
        fallback = m_fallback;
    }

    m_job = std::make_unique<AsyncJob>();
    AsyncJob* job = m_job.get();
    job->thread = std::thread([job, request, primary, fallback]() {
        AiChatResponse response;
        try {
            if (!primary) {
                response.error = ErrorCode::AiConfigInvalid;
                response.errorMessage = "no AI provider configured";
            } else {
                response = primary->Chat(request, &job->cancel);
                if (!response.cancelled && !job->cancel.load() && !response.ok &&
                    primary->Type() != "mock" && fallback && fallback != primary) {
                    job->usedFallback = true;
                    job->originalError = response.errorMessage;
                    try {
                        AiChatResponse fallbackResponse = fallback->Chat(request, &job->cancel);
                        fallbackResponse.mock = true;
                        response = std::move(fallbackResponse);
                    } catch (const std::exception& e) {
                        response = AiChatResponse{};
                        response.error = ErrorCode::AiProviderError;
                        response.errorMessage = e.what();
                    } catch (...) {
                        response = AiChatResponse{};
                        response.error = ErrorCode::AiProviderError;
                        response.errorMessage = "unknown fallback provider exception";
                    }
                }
            }
        } catch (const std::exception& e) {
            response = AiChatResponse{};
            response.error = ErrorCode::AiProviderError;
            response.errorMessage = e.what();
        } catch (...) {
            response = AiChatResponse{};
            response.error = ErrorCode::AiProviderError;
            response.errorMessage = "unknown provider exception";
        }
        job->response = std::move(response);
        job->done.store(true);
    });
}

bool AgentCore::StartTurn(const std::string& userMessage) {
    if (m_async.running) return false;
    WaitForIdle();
    m_cancelRequested.store(false);
    m_lastError.clear();
    m_async = AsyncTurn{};
    m_async.running = true;
    m_async.finished = false;
    m_async.toolCtx = MakeToolContext();

    AiChatMessage userMsg;
    userMsg.role = AiRole::User;
    userMsg.content = userMessage;
    AppendHistory(userMsg);
    TrimHistory();
    m_async.messages = BuildRequestMessages();

    const nlohmann::json tools =
        m_tools != nullptr ? m_tools->ToOpenAiTools() : nlohmann::json::array();
    std::string reason;
    if (!CheckBudget(m_async.messages, tools, &reason)) {
        AgentTurnResult result;
        result.error = ErrorCode::AiBudgetExceeded;
        result.errorMessage = reason;
        Audit("blocked", {{"reason", "budget"}, {"round", 0}, {"message", reason}});
        GE_WARN("ai", ErrorCode::AiBudgetExceeded, reason);
        m_lastError = reason;
        m_async.result = result;
        m_async.finished = true;
        m_async.toolCtx.proposalCounter = m_proposalCounter;
        return true;
    }
    StartAsyncJob(m_async.messages, tools);
    return true;
}

bool AgentCore::PollTurn(AgentTurnResult& outResult) {
    if (!m_async.running) return false;
    if (!m_async.finished) {
        if (m_job == nullptr || !m_job->done.load()) return false;
        if (m_job->thread.joinable()) m_job->thread.join();
        AiChatResponse response = std::move(m_job->response);
        const bool usedFallback = m_job->usedFallback;
        const std::string originalError = m_job->originalError;
        m_job.reset();

        AgentTurnResult& result = m_async.result;
        const std::string providerId = ProviderId(Provider());
        if (usedFallback) {
            result.degraded = true;
            Audit("fallback", {{"provider", providerId}, {"error", originalError}});
            GE_WARNF("ai", ErrorCode::AiNetworkFailed,
                     "AI provider unavailable (%s); degraded to local mock", originalError.c_str());
        }
        if (m_cancelRequested.load()) response.cancelled = true;
        if (response.cancelled) {
            result.ok = false;
            result.cancelled = true;
            result.error = ErrorCode::AiNetworkFailed;
            result.errorMessage = "cancelled";
            m_async.finished = true;
        } else if (!response.ok) {
            result.ok = false;
            result.error = response.error;
            result.errorMessage = response.errorMessage;
            Audit("chat", {{"ok", false},
                           {"provider", providerId},
                           {"error", response.errorMessage},
                           {"round", result.rounds + 1}});
            GE_ERROR("ai", response.error, "AI request failed: " + response.errorMessage);
            m_lastError = response.errorMessage;
            m_async.finished = true;
        } else {
            result.rounds++;
            result.promptTokens += response.promptTokens;
            result.completionTokens += response.completionTokens;
            if (m_budget != nullptr) {
                m_budget->RecordUsage(response.promptTokens, response.completionTokens);
            }
            Audit("chat", {{"ok", true},
                           {"provider", providerId},
                           {"prompt_tokens", response.promptTokens},
                           {"completion_tokens", response.completionTokens},
                           {"round", result.rounds},
                           {"degraded", usedFallback},
                           {"mock", response.mock}});
            if (!response.toolCalls.empty()) {
                AiChatMessage assistant;
                assistant.role = AiRole::Assistant;
                assistant.content = response.content;
                assistant.toolCalls = response.toolCalls;
                m_async.messages.push_back(assistant);
                AppendHistory(assistant);
                ExecuteToolCalls(response.toolCalls, m_async.messages, m_async.toolCtx, result);
                m_proposalCounter = m_async.toolCtx.proposalCounter;
                if (result.rounds >= kMaxToolRounds) {
                    result.ok = true;
                    result.reply =
                        response.content.empty() ? "(reached max tool rounds)" : response.content;
                    Audit("max_rounds", {{"rounds", result.rounds}});
                    m_async.finished = true;
                } else {
                    const nlohmann::json tools =
                        m_tools != nullptr ? m_tools->ToOpenAiTools() : nlohmann::json::array();
                    std::string reason;
                    if (!CheckBudget(m_async.messages, tools, &reason)) {
                        result.ok = false;
                        result.error = ErrorCode::AiBudgetExceeded;
                        result.errorMessage = reason;
                        Audit("blocked",
                              {{"reason", "budget"}, {"round", result.rounds}, {"message", reason}});
                        GE_WARN("ai", ErrorCode::AiBudgetExceeded, reason);
                        m_lastError = reason;
                        m_async.finished = true;
                    } else {
                        StartAsyncJob(m_async.messages, tools);
                    }
                }
            } else {
                AiChatMessage assistant;
                assistant.role = AiRole::Assistant;
                assistant.content = response.content;
                m_async.messages.push_back(assistant);
                AppendHistory(assistant);
                result.ok = true;
                result.reply = response.content;
                m_async.finished = true;
            }
        }
    }
    if (!m_async.finished) return false;

    TrimHistory();
    m_proposalCounter = m_async.toolCtx.proposalCounter;
    outResult = m_async.result;
    SetLastResult(outResult);
    if (!outResult.ok && !outResult.cancelled && !outResult.errorMessage.empty()) {
        m_lastError = outResult.errorMessage;
    }
    m_async.running = false;
    m_async.finished = false;
    return true;
}

void AgentCore::Cancel() {
    m_cancelRequested.store(true);
    if (m_job) m_job->cancel.store(true);
}

void AgentCore::WaitForIdle() {
    m_cancelRequested.store(true);
    if (m_job) {
        m_job->cancel.store(true);
        if (m_job->thread.joinable()) m_job->thread.join();
        m_job.reset();
    }
    m_async = AsyncTurn{};
}

} // namespace ge::ai
