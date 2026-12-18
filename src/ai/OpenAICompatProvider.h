#pragma once

#include "ai/AIProvider.h"

#include <string>

namespace ge::ai {

struct OpenAICompatOptions {
    std::string id = "openai-compat";
    std::string baseUrl; // e.g. "https://api.example.com/v1" (or ".../v1/chat/completions")
    std::string apiKey;
    std::string model;
    int timeoutSec = 120; // total request timeout (connect timeout is 10s)
    bool stream = true;   // request SSE streaming; plain JSON responses are also accepted
};

// OpenAI-compatible chat completions provider. Works with any endpoint exposing
// POST <base_url>/chat/completions (OpenAI, DeepSeek, OpenRouter, local Ollama, ...).
// Transport goes through ge::platform::HttpSend (WinHTTP on Windows) and must be called
// from a worker thread.
class OpenAICompatProvider : public AIProvider {
public:
    explicit OpenAICompatProvider(OpenAICompatOptions options);

    std::string Id() const override { return m_options.id; }
    std::string Type() const override { return "openai_compat"; }
    AiChatResponse Chat(const AiChatRequest& request,
                        std::atomic<bool>* cancel = nullptr) override;

    const OpenAICompatOptions& Options() const { return m_options; }

    // ---- pure helpers (unit-testable without a network server) ----
    static std::string BuildChatCompletionsUrl(const std::string& baseUrl);
    static nlohmann::json BuildRequestBody(const AiChatRequest& request, const std::string& model,
                                           bool stream);
    static AiChatResponse ParseJsonResponse(const std::string& body);

private:
    OpenAICompatOptions m_options;
};

} // namespace ge::ai
