#pragma once

#include "ai/AIProvider.h"

#include <deque>
#include <mutex>
#include <string>
#include <vector>

namespace ge::ai {

// Local mock provider: used for tests, offline development and as the automatic fallback
// when a remote provider fails. Scripted responses can be queued to drive deterministic
// tool-call conversations; without scripts it replies with a simple summary text.
class MockProvider : public AIProvider {
public:
    MockProvider() = default;

    std::string Id() const override { return "mock"; }
    std::string Type() const override { return "mock"; }
    AiChatResponse Chat(const AiChatRequest& request,
                        std::atomic<bool>* cancel = nullptr) override;
    bool TestConnection(std::string* outMessage = nullptr) override;

    // ---- scripted replies (tests / demos) ----
    void Enqueue(AiChatResponse response);
    void EnqueueText(const std::string& content);
    void EnqueueToolCalls(const std::string& content, const std::vector<AiToolCall>& calls);
    void SetDefaultReply(const std::string& reply);
    void ResetScript();

    int CallCount() const;

private:
    mutable std::mutex m_mutex;
    std::deque<AiChatResponse> m_queue;
    std::string m_defaultReply;
    int m_calls = 0;
};

} // namespace ge::ai
