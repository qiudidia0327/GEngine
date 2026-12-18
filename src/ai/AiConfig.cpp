#include "ai/AiConfig.h"

#include "log/Logger.h"
#include "platform/FileSystem.h"
#include "platform/Paths.h"

#include <cstdlib>

namespace ge::ai {

namespace {

std::string GetEnvString(const char* name) {
    if (name == nullptr || *name == '\0') return std::string();
    const char* value = std::getenv(name);
    return value != nullptr ? std::string(value) : std::string();
}

} // namespace

const std::vector<AiProviderPreset>& BuiltinAiPresets() {
    static const std::vector<AiProviderPreset> presets = {
        {"deepseek", "openai_compat", "https://api.deepseek.com/v1", "deepseek-chat",
         "https://platform.deepseek.com/api_keys", true, "ai.preset.deepseek.name",
         "ai.preset.deepseek.desc"},
        {"qwen", "openai_compat", "https://dashscope.aliyuncs.com/compatible-mode/v1",
         "qwen-plus", "https://bailian.console.aliyun.com/", true, "ai.preset.qwen.name",
         "ai.preset.qwen.desc"},
        {"glm", "openai_compat", "https://open.bigmodel.cn/api/paas/v4", "glm-4-flash",
         "https://open.bigmodel.cn/usercenter/apikeys", true, "ai.preset.glm.name",
         "ai.preset.glm.desc"},
        {"kimi", "openai_compat", "https://api.moonshot.cn/v1", "moonshot-v1-8k",
         "https://platform.moonshot.cn/console/api-keys", true, "ai.preset.kimi.name",
         "ai.preset.kimi.desc"},
        {"siliconflow", "openai_compat", "https://api.siliconflow.cn/v1",
         "Qwen/Qwen2.5-7B-Instruct", "https://cloud.siliconflow.cn/account/ak", true,
         "ai.preset.siliconflow.name", "ai.preset.siliconflow.desc"},
        {"openai", "openai_compat", "https://api.openai.com/v1", "gpt-4o-mini",
         "https://platform.openai.com/api-keys", true, "ai.preset.openai.name",
         "ai.preset.openai.desc"},
        {"ollama", "openai_compat", "http://127.0.0.1:11434/v1", "qwen2.5-coder:7b", "", false,
         "ai.preset.ollama.name", "ai.preset.ollama.desc"},
        {"custom", "openai_compat", "", "", "", true, "ai.preset.custom.name",
         "ai.preset.custom.desc"},
    };
    return presets;
}

AiProviderConfig MakeProviderFromPreset(const AiProviderPreset& preset, const std::string& apiKey) {
    AiProviderConfig provider;
    provider.id = preset.id;
    provider.type = preset.type;
    provider.name = preset.id;
    provider.baseUrl = preset.baseUrl;
    provider.model = preset.model;
    provider.apiKey = apiKey;
    return provider;
}

bool UpsertProvider(AiConfig& config, const AiProviderConfig& provider) {
    if (provider.id.empty()) return false;
    for (auto& existing : config.providers) {
        if (existing.id == provider.id) {
            existing = provider;
            return true;
        }
    }
    config.providers.push_back(provider);
    return true;
}

AiConfig AiConfig::Default() {
    AiConfig config;
    AiProviderConfig mock;
    mock.id = "mock";
    mock.type = "mock";
    mock.name = "本地 Mock（离线可用）";
    mock.model = "mock-agent";
    config.providers.push_back(mock);
    config.activeProvider = "mock";
    config.bridge.enabled = false;
    config.bridge.port = 0;
    config.permission = AiPermission::ConfirmEveryTime;
    config.sendContext = true;
    config.maxTokensPerRequest = 8000;
    config.maxTokensPerDay = 200000;
    config.requestTimeoutSec = 120;
    return config;
}

const AiProviderConfig* AiConfig::FindProvider(const std::string& id) const {
    for (const auto& provider : providers) {
        if (provider.id == id) return &provider;
    }
    return nullptr;
}

const AiProviderConfig* AiConfig::ActiveProvider() const {
    if (const AiProviderConfig* p = FindProvider(activeProvider)) return p;
    if (!providers.empty()) return &providers.front();
    return nullptr;
}

nlohmann::json AiConfig::ToJson(bool includeSecrets) const {
    nlohmann::json doc = nlohmann::json::object();
    doc["format_version"] = kLatestFormatVersion;
    nlohmann::json providerArray = nlohmann::json::array();
    for (const auto& provider : providers) {
        nlohmann::json p = nlohmann::json::object();
        p["id"] = provider.id;
        p["type"] = provider.type;
        p["name"] = provider.name;
        p["base_url"] = provider.baseUrl;
        p["api_key"] = includeSecrets ? provider.apiKey : MaskSecret(provider.apiKey);
        p["api_key_env"] = provider.apiKeyEnv;
        p["model"] = provider.model;
        providerArray.push_back(std::move(p));
    }
    doc["providers"] = std::move(providerArray);
    doc["active_provider"] = activeProvider;
    doc["bridge"] = {{"enabled", bridge.enabled}, {"port", bridge.port}};
    doc["permission"] = PermissionName(permission);
    doc["send_context"] = sendContext;
    doc["budget"] = {{"max_tokens_per_request", maxTokensPerRequest},
                     {"max_tokens_per_day", maxTokensPerDay}};
    doc["request_timeout_sec"] = requestTimeoutSec;
    doc["context"] = {{"scene", contextScene},
                      {"selection", contextSelection},
                      {"script", contextScript},
                      {"errors", contextErrors},
                      {"lua_api", contextLuaApi}};
    return doc;
}

bool AiConfig::LoadFromString(const std::string& text, AiConfig& out, ErrorCode* outError) {
    if (outError != nullptr) *outError = ErrorCode::Ok;
    nlohmann::json doc;
    try {
        doc = nlohmann::json::parse(text);
    } catch (const std::exception& e) {
        GE_ERRORF("ai", ErrorCode::AiConfigInvalid, "ai_config JSON parse failed: %s", e.what());
        if (outError != nullptr) *outError = ErrorCode::AiConfigInvalid;
        return false;
    }
    if (!doc.is_object()) {
        GE_ERROR("ai", ErrorCode::AiConfigInvalid, "ai_config root must be a JSON object");
        if (outError != nullptr) *outError = ErrorCode::AiConfigInvalid;
        return false;
    }
    const int version = doc.value("format_version", kLatestFormatVersion);
    if (version > kLatestFormatVersion) {
        GE_ERRORF("ai", ErrorCode::AiConfigInvalid,
                  "ai_config format_version %d is newer than supported version %d", version,
                  kLatestFormatVersion);
        if (outError != nullptr) *outError = ErrorCode::AiConfigInvalid;
        return false;
    }

    AiConfig parsed;
    parsed.providers.clear();
    if (doc.contains("providers") && doc["providers"].is_array()) {
        for (const auto& item : doc["providers"]) {
            if (!item.is_object()) continue;
            AiProviderConfig p;
            p.id = item.value("id", "");
            p.type = item.value("type", "mock");
            if (p.id.empty()) continue;
            p.name = item.value("name", p.id);
            p.baseUrl = item.value("base_url", "");
            p.apiKey = item.value("api_key", "");
            p.apiKeyEnv = item.value("api_key_env", "");
            p.model = item.value("model", "");
            parsed.providers.push_back(std::move(p));
        }
    }
    if (parsed.providers.empty()) {
        AiProviderConfig mock;
        mock.id = "mock";
        mock.type = "mock";
        mock.name = "本地 Mock（离线可用）";
        mock.model = "mock-agent";
        parsed.providers.push_back(mock);
    }
    parsed.activeProvider = doc.value("active_provider", parsed.providers.front().id);
    if (parsed.FindProvider(parsed.activeProvider) == nullptr) {
        parsed.activeProvider = parsed.providers.front().id;
    }
    if (doc.contains("bridge") && doc["bridge"].is_object()) {
        parsed.bridge.enabled = doc["bridge"].value("enabled", false);
        parsed.bridge.port = doc["bridge"].value("port", 0);
    }
    bool permOk = true;
    parsed.permission = PermissionFromName(doc.value("permission", "confirm_every_time"), &permOk);
    if (!permOk) {
        GE_WARNF("ai", ErrorCode::AiConfigInvalid,
                 "ai_config permission '%s' unknown; using confirm_every_time",
                 doc.value("permission", "").c_str());
        parsed.permission = AiPermission::ConfirmEveryTime;
    }
    parsed.sendContext = doc.value("send_context", true);
    if (doc.contains("budget") && doc["budget"].is_object()) {
        parsed.maxTokensPerRequest = doc["budget"].value("max_tokens_per_request", 8000);
        parsed.maxTokensPerDay = doc["budget"].value("max_tokens_per_day", 200000);
    }
    parsed.requestTimeoutSec = doc.value("request_timeout_sec", 120);
    if (parsed.maxTokensPerRequest <= 0) parsed.maxTokensPerRequest = 8000;
    if (parsed.maxTokensPerDay <= 0) parsed.maxTokensPerDay = 200000;
    if (parsed.requestTimeoutSec <= 0) parsed.requestTimeoutSec = 120;
    if (doc.contains("context") && doc["context"].is_object()) {
        const auto& ctx = doc["context"];
        parsed.contextScene = ctx.value("scene", true);
        parsed.contextSelection = ctx.value("selection", true);
        parsed.contextScript = ctx.value("script", true);
        parsed.contextErrors = ctx.value("errors", true);
        parsed.contextLuaApi = ctx.value("lua_api", true);
    }
    out = std::move(parsed);
    return true;
}

bool AiConfig::LoadFromFile(const std::string& path, AiConfig& out, ErrorCode* outError) {
    std::string text;
    if (!fs::ReadTextFile(path, text)) {
        if (outError != nullptr) *outError = ErrorCode::ResourceNotFound;
        return false;
    }
    return LoadFromString(text, out, outError);
}

std::string AiConfig::SaveToString(const AiConfig& config) {
    return config.ToJson(true).dump(2);
}

bool AiConfig::SaveToFile(const AiConfig& config, const std::string& path, ErrorCode* outError) {
    if (outError != nullptr) *outError = ErrorCode::Ok;
    if (!fs::WriteTextFile(path, SaveToString(config) + "\n")) {
        GE_ERRORF("ai", ErrorCode::FileWriteFailed, "Failed to write AI config '%s'", path.c_str());
        if (outError != nullptr) *outError = ErrorCode::FileWriteFailed;
        return false;
    }
    return true;
}

std::string ResolveApiKey(const AiProviderConfig& provider) {
    if (!provider.apiKeyEnv.empty()) {
        const std::string env = GetEnvString(provider.apiKeyEnv.c_str());
        if (!env.empty()) return env;
    }
    return provider.apiKey;
}

std::string MaskSecret(const std::string& secret) {
    if (secret.empty()) return std::string();
    if (secret.size() <= 8) return "****";
    return secret.substr(0, 3) + "****" + secret.substr(secret.size() - 4);
}

std::string DefaultAiConfigPath() {
    return fs::JoinPath(paths::ProjectRoot(), "ai_config.local.json");
}

} // namespace ge::ai
