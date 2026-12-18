#pragma once

#include "ai/AiTypes.h"
#include "core/ErrorCode.h"
#include "nlohmann/json.hpp"

#include <string>
#include <vector>

namespace ge::ai {

// One AI provider entry in ai_config.local.json (never committed; key stored locally or in env).
struct AiProviderConfig {
    std::string id;        // unique id, e.g. "openai-compat"
    std::string type = "mock"; // "mock" | "openai_compat" (reserved: "anthropic", "cli_bridge")
    std::string name;      // display name
    std::string baseUrl;   // e.g. https://.../v1
    std::string apiKey;    // literal key (never logged)
    std::string apiKeyEnv; // env var name holding the key (preferred over api_key)
    std::string model;
};

struct AiBridgeConfig {
    bool enabled = false;
    int port = 0; // 0 = random free loopback port
};

// One-click provider preset shown in the AI connection wizard (stage 18). All presets use the
// OpenAI-compatible Chat Completions protocol (including local Ollama).
struct AiProviderPreset {
    std::string id;                                 // provider id, e.g. "deepseek"
    std::string type = "openai_compat";             // "openai_compat" or "mock"
    std::string baseUrl;
    std::string model;
    std::string apiKeyUrl;                          // where to create an API key (may be empty)
    bool requiresKey = true;
    std::string nameKey;                            // i18n key for display name
    std::string descKey;                            // i18n key for description
};

const std::vector<AiProviderPreset>& BuiltinAiPresets();
AiProviderConfig MakeProviderFromPreset(const AiProviderPreset& preset,
                                        const std::string& apiKey = "");
struct AiConfig;
// Inserts or replaces the provider with the same id (keeps provider order stable).
bool UpsertProvider(AiConfig& config, const AiProviderConfig& provider);

// Runtime configuration loaded from ai_config.local.json (gitignored).
struct AiConfig {
    static constexpr int kLatestFormatVersion = 1;

    std::vector<AiProviderConfig> providers;
    std::string activeProvider;
    AiBridgeConfig bridge;
    AiPermission permission = AiPermission::ConfirmEveryTime;
    bool sendContext = true;

    // Token budgets (stage 15.1): per request (input estimate + output reserve) / per day.
    int maxTokensPerRequest = 8000;
    int maxTokensPerDay = 200000;
    int requestTimeoutSec = 120;

    // Context chips (which sections ContextBuilder includes when sendContext is true).
    bool contextScene = true;
    bool contextSelection = true;
    bool contextScript = true;
    bool contextErrors = true;
    bool contextLuaApi = true;

    static AiConfig Default();
    const AiProviderConfig* FindProvider(const std::string& id) const;
    const AiProviderConfig* ActiveProvider() const;
    bool IsUsingMockProvider() const {
        const AiProviderConfig* active = ActiveProvider();
        return active == nullptr || active->type == "mock";
    }

    // includeSecrets=false masks api_key values (safe for logs/UI/diagnostics).
    nlohmann::json ToJson(bool includeSecrets = true) const;

    static bool LoadFromString(const std::string& text, AiConfig& out, ErrorCode* outError = nullptr);
    static bool LoadFromFile(const std::string& path, AiConfig& out, ErrorCode* outError = nullptr);
    static std::string SaveToString(const AiConfig& config);
    static bool SaveToFile(const AiConfig& config, const std::string& path,
                           ErrorCode* outError = nullptr);
};

// Resolves the effective API key: api_key_env (when set and non-empty in the environment),
// otherwise the literal api_key field.
std::string ResolveApiKey(const AiProviderConfig& provider);

// Masks a secret for UI/log display, e.g. "sk-...abcd" -> "sk-****abcd".
std::string MaskSecret(const std::string& secret);

// Default config path: <ProjectRoot>/ai_config.local.json.
std::string DefaultAiConfigPath();

} // namespace ge::ai
