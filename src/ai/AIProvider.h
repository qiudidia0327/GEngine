#pragma once

#include "ai/AiConfig.h"
#include "ai/AiTypes.h"

#include <atomic>
#include <memory>
#include <string>
#include <vector>

namespace ge::ai {

// Pluggable AI provider abstraction (no engine state, must be safe to call from worker
// threads; Chat() is blocking synchronous network/IO and honors *cancel between reads).
class AIProvider {
public:
    virtual ~AIProvider() = default;
    virtual std::string Id() const = 0;
    // "mock" | "openai_compat" (reserved: "anthropic", "cli_bridge")
    virtual std::string Type() const = 0;
    virtual AiChatResponse Chat(const AiChatRequest& request,
                                std::atomic<bool>* cancel = nullptr) = 0;
    virtual bool TestConnection(std::string* outMessage = nullptr) {
        AiChatRequest probe;
        probe.messages.push_back({AiRole::User, "ping"});
        const AiChatResponse response = Chat(probe);
        if (response.ok) {
            if (outMessage != nullptr) *outMessage = "ok";
            return true;
        }
        if (outMessage != nullptr) *outMessage = response.errorMessage;
        return false;
    }
    virtual std::vector<std::string> ListModels() { return {}; }
};

// Creates the provider described by `config`. Unknown types fall back to a mock provider
// (with a warning) so the editor never hard-fails on a bad config entry.
std::unique_ptr<AIProvider> CreateProvider(const AiProviderConfig& config);

} // namespace ge::ai
