#include "ai/OpenAICompatProvider.h"

#include "ai/AiSafety.h"
#include "ai/MockProvider.h"
#include "log/Logger.h"
#include "platform/HttpClient.h"

#include <atomic>
#include <cctype>
#include <map>
#include <string>
#include <vector>

namespace ge::ai {

namespace {

std::string Trim(std::string s) {
    size_t start = 0;
    while (start < s.size() && std::isspace(static_cast<unsigned char>(s[start]))) ++start;
    size_t end = s.size();
    while (end > start && std::isspace(static_cast<unsigned char>(s[end - 1]))) --end;
    return s.substr(start, end - start);
}

std::string Shorten(const std::string& text, size_t maxChars) {
    if (text.size() <= maxChars) return text;
    return text.substr(0, maxChars) + "...";
}

// Incremental SSE accumulator for OpenAI-style chat completion streams.
// Handles fragmented chunks, "data: {...}" JSON deltas, "[DONE]" and optional usage.
class SseAccumulator {
public:
    void Feed(const char* data, size_t size) {
        m_buffer.append(data, size);
        size_t pos = 0;
        while ((pos = m_buffer.find('\n')) != std::string::npos) {
            std::string line = m_buffer.substr(0, pos);
            m_buffer.erase(0, pos + 1);
            if (!line.empty() && line.back() == '\r') line.pop_back();
            HandleLine(line);
        }
    }

    bool HasData() const { return m_sawData; }
    const std::string& Error() const { return m_error; }
    int PromptTokens() const { return m_promptTokens; }
    int CompletionTokens() const { return m_completionTokens; }

    AiChatResponse Build() const {
        AiChatResponse response;
        response.ok = m_error.empty();
        response.error = response.ok ? ErrorCode::Ok : ErrorCode::AiProviderError;
        response.errorMessage = m_error;
        response.content = m_content;
        response.promptTokens = m_promptTokens;
        response.completionTokens = m_completionTokens;
        for (const auto& slot : m_toolSlots) {
            if (slot.name.empty() && slot.arguments.empty()) continue;
            AiToolCall call;
            call.id = slot.id.empty() ? ("call_" + std::to_string(slot.index)) : slot.id;
            call.name = slot.name;
            call.arguments = slot.arguments;
            response.toolCalls.push_back(std::move(call));
        }
        return response;
    }

private:
    struct ToolSlot {
        int index = 0;
        std::string id;
        std::string name;
        std::string arguments;
    };

    void HandleLine(const std::string& line) {
        if (line.empty()) return;
        if (line.compare(0, 5, "data:") != 0) return; // comments / event: lines ignored
        const std::string payload = Trim(line.substr(5));
        if (payload.empty()) return;
        if (payload == "[DONE]") return;
        m_sawData = true;
        nlohmann::json chunk = nlohmann::json::parse(payload, nullptr, false);
        if (chunk.is_discarded() || !chunk.is_object()) return;
        MergeChunk(chunk);
    }

    ToolSlot& SlotFor(int index) {
        for (auto& slot : m_toolSlots) {
            if (slot.index == index) return slot;
        }
        ToolSlot slot;
        slot.index = index;
        m_toolSlots.push_back(slot);
        return m_toolSlots.back();
    }

    void MergeToolCallJson(const nlohmann::json& tc, bool delta) {
        if (!tc.is_object()) return;
        const int index = tc.value("index", static_cast<int>(m_toolSlots.size()));
        ToolSlot& slot = SlotFor(index);
        if (tc.contains("id") && tc["id"].is_string()) {
            const std::string id = tc["id"].get<std::string>();
            if (!id.empty() && !delta) slot.id = id;
            else if (!id.empty() && slot.id.empty()) slot.id = id;
        }
        if (tc.contains("function") && tc["function"].is_object()) {
            const auto& fn = tc["function"];
            if (fn.contains("name") && fn["name"].is_string()) {
                const std::string name = fn["name"].get<std::string>();
                if (!name.empty()) {
                    if (!delta) slot.name = name;
                    else if (slot.name.empty()) slot.name = name;
                    else if (slot.name != name) slot.name += name;
                }
            }
            if (fn.contains("arguments") && fn["arguments"].is_string()) {
                const std::string args = fn["arguments"].get<std::string>();
                if (!delta) slot.arguments = args;
                else slot.arguments += args;
            }
        }
    }

    void MergeChunk(const nlohmann::json& chunk) {
        if (chunk.contains("error")) {
            const auto& err = chunk["error"];
            m_error = err.is_object() ? err.value("message", err.dump()) : err.dump();
            return;
        }
        if (chunk.contains("usage") && chunk["usage"].is_object()) {
            m_promptTokens = chunk["usage"].value("prompt_tokens", m_promptTokens);
            m_completionTokens = chunk["usage"].value("completion_tokens", m_completionTokens);
        }
        if (!chunk.contains("choices") || !chunk["choices"].is_array() || chunk["choices"].empty()) {
            return;
        }
        const auto& choice = chunk["choices"][0];
        if (!choice.is_object()) return;
        if (choice.contains("delta") && choice["delta"].is_object()) {
            const auto& delta = choice["delta"];
            if (delta.contains("content") && delta["content"].is_string()) {
                m_content += delta["content"].get<std::string>();
            }
            if (delta.contains("tool_calls") && delta["tool_calls"].is_array()) {
                for (const auto& tc : delta["tool_calls"]) MergeToolCallJson(tc, true);
            }
        }
        if (choice.contains("message") && choice["message"].is_object()) {
            const auto& message = choice["message"];
            if (message.contains("content") && message["content"].is_string()) {
                m_content += message["content"].get<std::string>();
            }
            if (message.contains("tool_calls") && message["tool_calls"].is_array()) {
                for (const auto& tc : message["tool_calls"]) MergeToolCallJson(tc, false);
            }
        }
    }

    std::string m_buffer;
    std::string m_content;
    std::string m_error;
    std::vector<ToolSlot> m_toolSlots;
    int m_promptTokens = 0;
    int m_completionTokens = 0;
    bool m_sawData = false;
};

const char* ToolCallsKey() { return "tool_calls"; }

} // namespace

OpenAICompatProvider::OpenAICompatProvider(OpenAICompatOptions options) : m_options(std::move(options)) {}

std::string OpenAICompatProvider::BuildChatCompletionsUrl(const std::string& baseUrl) {
    std::string url = Trim(baseUrl);
    while (!url.empty() && url.back() == '/') url.pop_back();
    if (url.empty()) return url;
    const std::string suffix = "/chat/completions";
    if (url.size() >= suffix.size() &&
        url.compare(url.size() - suffix.size(), suffix.size(), suffix) == 0) {
        return url;
    }
    return url + suffix;
}

nlohmann::json OpenAICompatProvider::BuildRequestBody(const AiChatRequest& request,
                                                      const std::string& model, bool stream) {
    nlohmann::json body = nlohmann::json::object();
    body["model"] = model.empty() ? request.model : model;
    body["stream"] = stream;

    nlohmann::json messages = nlohmann::json::array();
    for (const auto& message : request.messages) {
        nlohmann::json item = nlohmann::json::object();
        item["role"] = RoleName(message.role);
        if (message.role == AiRole::Tool) {
            item["tool_call_id"] = message.toolCallId;
            item["content"] = message.content;
        } else if (message.role == AiRole::Assistant && !message.toolCalls.empty()) {
            item["content"] = message.content.empty() ? nlohmann::json(nullptr) : nlohmann::json(message.content);
            nlohmann::json calls = nlohmann::json::array();
            for (const auto& call : message.toolCalls) {
                nlohmann::json c = nlohmann::json::object();
                c["id"] = call.id;
                c["type"] = "function";
                c["function"] = {{"name", call.name}, {"arguments", call.arguments}};
                calls.push_back(std::move(c));
            }
            item[ToolCallsKey()] = std::move(calls);
        } else {
            item["content"] = message.content;
        }
        messages.push_back(std::move(item));
    }
    body["messages"] = std::move(messages);
    if (request.tools.is_array() && !request.tools.empty()) {
        body["tools"] = request.tools;
    }
    return body;
}

AiChatResponse OpenAICompatProvider::ParseJsonResponse(const std::string& body) {
    AiChatResponse response;
    nlohmann::json doc = nlohmann::json::parse(body, nullptr, false);
    if (doc.is_discarded() || !doc.is_object()) {
        response.ok = false;
        response.error = ErrorCode::AiProviderError;
        response.errorMessage = "provider returned invalid JSON";
        return response;
    }
    if (doc.contains("error")) {
        const auto& err = doc["error"];
        response.ok = false;
        response.error = ErrorCode::AiProviderError;
        response.errorMessage =
            err.is_object() ? err.value("message", err.dump()) : err.dump();
        return response;
    }
    if (doc.contains("usage") && doc["usage"].is_object()) {
        response.promptTokens = doc["usage"].value("prompt_tokens", 0);
        response.completionTokens = doc["usage"].value("completion_tokens", 0);
    }
    if (!doc.contains("choices") || !doc["choices"].is_array() || doc["choices"].empty()) {
        response.ok = false;
        response.error = ErrorCode::AiProviderError;
        response.errorMessage = "provider response has no choices";
        return response;
    }
    const auto& choice = doc["choices"][0];
    if (!choice.is_object() || !choice.contains("message") || !choice["message"].is_object()) {
        response.ok = false;
        response.error = ErrorCode::AiProviderError;
        response.errorMessage = "provider response missing message";
        return response;
    }
    const auto& message = choice["message"];
    if (message.contains("content") && message["content"].is_string()) {
        response.content = message["content"].get<std::string>();
    }
    if (message.contains("tool_calls") && message["tool_calls"].is_array()) {
        for (const auto& item : message["tool_calls"]) {
            if (!item.is_object() || !item.contains("function")) continue;
            AiToolCall call;
            call.id = item.value("id", "");
            const auto& fn = item["function"];
            if (fn.is_object()) {
                call.name = fn.value("name", "");
                if (fn.contains("arguments")) {
                    if (fn["arguments"].is_string()) call.arguments = fn["arguments"].get<std::string>();
                    else call.arguments = fn["arguments"].dump();
                }
            }
            if (call.id.empty()) call.id = "call_" + std::to_string(response.toolCalls.size());
            response.toolCalls.push_back(std::move(call));
        }
    }
    response.ok = true;
    response.error = ErrorCode::Ok;
    return response;
}

AiChatResponse OpenAICompatProvider::Chat(const AiChatRequest& request, std::atomic<bool>* cancel) {
    AiChatResponse result;
    if (m_options.baseUrl.empty()) {
        result.error = ErrorCode::AiConfigInvalid;
        result.errorMessage = "provider base_url is empty";
        return result;
    }
    const std::string model = m_options.model.empty() ? request.model : m_options.model;
    if (model.empty()) {
        result.error = ErrorCode::AiConfigInvalid;
        result.errorMessage = "provider model is empty";
        return result;
    }
    if (!platform::HttpAvailable()) {
        result.error = ErrorCode::AiNetworkFailed;
        result.errorMessage = "HTTP backend is not available on this platform";
        return result;
    }

    platform::HttpRequest http;
    http.method = "POST";
    http.url = BuildChatCompletionsUrl(m_options.baseUrl);
    http.headers["Content-Type"] = "application/json";
    http.headers["Accept"] = m_options.stream ? "text/event-stream" : "application/json";
    if (!m_options.apiKey.empty()) http.headers["Authorization"] = "Bearer " + m_options.apiKey;
    http.body = BuildRequestBody(request, model, m_options.stream).dump();
    http.connectTimeoutMs = 10000;
    http.sendTimeoutMs = 30000;
    http.receiveTimeoutMs = 30000;
    http.totalTimeoutMs = (m_options.timeoutSec > 0 ? m_options.timeoutSec : 120) * 1000;

    SseAccumulator sse;
    const platform::HttpResponse httpResponse = platform::HttpSend(
        http, cancel, [&sse](const char* data, size_t size) { sse.Feed(data, size); });

    if (httpResponse.cancelled) {
        result.cancelled = true;
        result.error = ErrorCode::AiNetworkFailed;
        result.errorMessage = "request cancelled";
        return result;
    }
    if (!httpResponse.ok) {
        result.error = ErrorCode::AiNetworkFailed;
        result.errorMessage = httpResponse.error;
        return result;
    }
    if (httpResponse.status < 200 || httpResponse.status >= 300) {
        result.error = ErrorCode::AiProviderError;
        result.errorMessage = "HTTP " + std::to_string(httpResponse.status) + ": " +
                              Shorten(httpResponse.body, 300);
        return result;
    }

    if (sse.HasData() || !sse.Error().empty()) {
        result = sse.Build();
        if (!result.ok) {
            GE_WARNF("ai", ErrorCode::AiProviderError, "Provider SSE error: %s",
                     result.errorMessage.c_str());
        }
    } else {
        result = ParseJsonResponse(httpResponse.body);
    }

    if (result.ok) {
        if (result.promptTokens <= 0) result.promptTokens = EstimateTokens(request.messages);
        if (result.completionTokens <= 0) {
            int completion = EstimateTokens(result.content);
            for (const auto& call : result.toolCalls) {
                completion += EstimateTokens(call.name) + EstimateTokens(call.arguments);
            }
            result.completionTokens = completion;
        }
    }
    return result;
}

std::unique_ptr<AIProvider> CreateProvider(const AiProviderConfig& config) {
    if (config.type == "openai_compat") {
        OpenAICompatOptions options;
        options.id = config.id.empty() ? "openai-compat" : config.id;
        options.baseUrl = config.baseUrl;
        options.apiKey = ResolveApiKey(config);
        options.model = config.model;
        return std::make_unique<OpenAICompatProvider>(std::move(options));
    }
    if (!config.type.empty() && config.type != "mock") {
        GE_WARNF("ai", ErrorCode::AiConfigInvalid,
                 "Unknown AI provider type '%s' for '%s'; falling back to local mock",
                 config.type.c_str(), config.id.c_str());
    }
    return std::make_unique<MockProvider>();
}

} // namespace ge::ai
