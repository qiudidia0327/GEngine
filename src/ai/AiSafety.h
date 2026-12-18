#pragma once

#include "ai/AiTypes.h"
#include "core/ErrorCode.h"
#include "nlohmann/json.hpp"

#include <mutex>
#include <string>
#include <vector>

namespace ge::ai {

// ---- 15.1 sensitive file guard ----
// Blocks sending/reading: .git/ (any segment), ai_config.local.json, *.key, *.pem, *.dmp,
// logs/ (any segment), agent_bridge_token.
bool IsSensitivePath(const std::string& path);

// Rough token estimator (~4 chars per token; used for budgets when providers omit usage).
int EstimateTokens(const std::string& text);
int EstimateTokens(const std::vector<AiChatMessage>& messages);

// Local day key "YYYY-MM-DD" (used for daily budget rollover).
std::string LocalDayKey();

// Configurable token budget (per request / per day). Thread-safe.
class TokenBudget {
public:
    void Configure(int maxPerRequest, int maxPerDay);
    int MaxPerRequest() const;
    int MaxPerDay() const;

    // Returns false (with a human readable reason) when spending `estimatedTokens` would
    // exceed the per-request or per-day limit. Rolls over the daily counter on a new day.
    bool CanSpend(int estimatedTokens, std::string* outReason = nullptr);
    // Adds prompt+completion tokens to today's usage.
    void RecordUsage(int promptTokens, int completionTokens);
    int UsedToday() const;
    int RemainingToday() const;
    void Reset();

private:
    void RollDayLocked() const;

    mutable std::mutex m_mutex;
    int m_maxPerRequest = 8000;
    int m_maxPerDay = 200000;
    mutable std::string m_day;
    mutable int m_used = 0;
};

// JSON-lines audit log (logs/ai_audit.log by default): records every tool call, proposal,
// apply/reject decision, chat usage, blocked request and provider fallback.
class AuditLog {
public:
    void SetPath(const std::string& path);
    const std::string& Path() const { return m_path; }

    void Log(const std::string& event, const nlohmann::json& fields = nlohmann::json::object());

    // Test/diagnostic helpers.
    void Clear();
    std::vector<nlohmann::json> ReadAll() const;

private:
    mutable std::mutex m_mutex;
    std::string m_path;
};

// Local timestamp "YYYY-MM-DD HH:MM:SS" for audit entries.
std::string LocalTimestamp();

} // namespace ge::ai
