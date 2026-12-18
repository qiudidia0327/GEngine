#include "ai/MockProvider.h"

#include "ai/AiSafety.h"

#include <algorithm>

namespace ge::ai {

namespace {

const AiChatMessage* LastUserMessage(const AiChatRequest& request) {
    for (auto it = request.messages.rbegin(); it != request.messages.rend(); ++it) {
        if (it->role == AiRole::User) return &(*it);
    }
    return nullptr;
}

std::string Shorten(const std::string& text, size_t maxChars) {
    if (text.size() <= maxChars) return text;
    return text.substr(0, maxChars) + "...";
}

} // namespace

AiChatResponse MockProvider::Chat(const AiChatRequest& request, std::atomic<bool>* cancel) {
    if (cancel != nullptr && cancel->load()) {
        AiChatResponse cancelled;
        cancelled.cancelled = true;
        cancelled.error = ErrorCode::AiNetworkFailed;
        cancelled.errorMessage = "cancelled";
        return cancelled;
    }

    std::lock_guard<std::mutex> lock(m_mutex);
    ++m_calls;

    AiChatResponse response;
    if (!m_queue.empty()) {
        response = m_queue.front();
        m_queue.pop_front();
    } else {
        response = AiChatResponse{};
        response.content = m_defaultReply;
        if (response.content.empty()) {
            const AiChatMessage* user = LastUserMessage(request);
            const std::string prompt = user != nullptr ? Shorten(user->content, 160) : std::string();
            response.content =
                "本地 Mock 回复（未配置在线 Provider）：已收到「" + prompt +
                "」。可在 AI 面板设置中配置 OpenAI 兼容端点，或通过外部 Agent Bridge 接入。";
        }
    }
    if (response.promptTokens <= 0) response.promptTokens = EstimateTokens(request.messages);
    int completion = 0;
    if (response.completionTokens <= 0) {
        completion = EstimateTokens(response.content);
        for (const auto& call : response.toolCalls) {
            completion += EstimateTokens(call.name) + EstimateTokens(call.arguments);
        }
        response.completionTokens = completion;
    }
    response.mock = true;
    response.ok = true;
    response.error = ErrorCode::Ok;
    return response;
}

bool MockProvider::TestConnection(std::string* outMessage) {
    if (outMessage != nullptr) *outMessage = "mock provider ready";
    return true;
}

void MockProvider::Enqueue(AiChatResponse response) {
    std::lock_guard<std::mutex> lock(m_mutex);
    m_queue.push_back(std::move(response));
}

void MockProvider::EnqueueText(const std::string& content) {
    AiChatResponse response;
    response.ok = true;
    response.content = content;
    Enqueue(std::move(response));
}

void MockProvider::EnqueueToolCalls(const std::string& content,
                                    const std::vector<AiToolCall>& calls) {
    AiChatResponse response;
    response.ok = true;
    response.content = content;
    response.toolCalls = calls;
    Enqueue(std::move(response));
}

void MockProvider::SetDefaultReply(const std::string& reply) {
    std::lock_guard<std::mutex> lock(m_mutex);
    m_defaultReply = reply;
}

void MockProvider::ResetScript() {
    std::lock_guard<std::mutex> lock(m_mutex);
    m_queue.clear();
    m_calls = 0;
}

int MockProvider::CallCount() const {
    std::lock_guard<std::mutex> lock(m_mutex);
    return m_calls;
}

} // namespace ge::ai
