#include "ai/AiSafety.h"

#include "log/Logger.h"
#include "platform/FileSystem.h"

#include <algorithm>
#include <chrono>
#include <cctype>
#include <cstdio>
#include <ctime>
#include <fstream>

namespace ge::ai {

namespace {

std::string ToLowerAscii(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return s;
}

std::vector<std::string> SplitPathSegments(const std::string& path) {
    std::string norm = ToLowerAscii(fs::Normalize(path));
    std::vector<std::string> segments;
    size_t start = 0;
    while (start <= norm.size()) {
        const size_t pos = norm.find('/', start);
        if (pos == std::string::npos) {
            if (start < norm.size()) segments.push_back(norm.substr(start));
            break;
        }
        if (pos > start) segments.push_back(norm.substr(start, pos - start));
        start = pos + 1;
    }
    return segments;
}

bool EndsWith(const std::string& s, const std::string& suffix) {
    return s.size() >= suffix.size() && s.compare(s.size() - suffix.size(), suffix.size(), suffix) == 0;
}

} // namespace

bool IsSensitivePath(const std::string& path) {
    if (path.empty()) return false;
    const std::string lower = ToLowerAscii(fs::Normalize(path));
    const std::vector<std::string> segments = SplitPathSegments(lower);
    for (const auto& seg : segments) {
        if (seg == ".git") return true;
        if (seg == "logs") return true;
        if (seg == "ai_config.local.json" || seg == "agent_bridge_token") return true;
    }
    const std::string file = segments.empty() ? lower : segments.back();
    if (EndsWith(file, ".key") || EndsWith(file, ".pem") || EndsWith(file, ".dmp")) return true;
    // Also guard direct name matches (e.g. "ai_config.local.json" passed as a single token).
    if (lower == "ai_config.local.json" || lower == "agent_bridge_token") return true;
    return false;
}

int EstimateTokens(const std::string& text) {
    if (text.empty()) return 0;
    // ~4 UTF-8 bytes per token; non-ASCII (CJK) characters count as ~1 token per 3 bytes.
    int ascii = 0;
    int nonAscii = 0;
    for (unsigned char c : text) {
        if (c < 0x80) ++ascii;
        else if ((c & 0xC0) != 0x80) ++nonAscii; // count code points once (lead bytes)
    }
    const int tokens = (ascii + 3) / 4 + nonAscii * 2;
    return std::max(1, tokens);
}

int EstimateTokens(const std::vector<AiChatMessage>& messages) {
    int total = 0;
    for (const auto& m : messages) {
        total += 4; // per-message overhead
        total += EstimateTokens(m.content);
        for (const auto& call : m.toolCalls) {
            total += EstimateTokens(call.name) + EstimateTokens(call.arguments);
        }
    }
    return total;
}

std::string LocalDayKey() {
    const std::time_t now = std::time(nullptr);
    std::tm tmNow{};
#if defined(_WIN32)
    localtime_s(&tmNow, &now);
#else
    localtime_r(&now, &tmNow);
#endif
    char buf[16];
    std::snprintf(buf, sizeof(buf), "%04d-%02d-%02d", tmNow.tm_year + 1900, tmNow.tm_mon + 1,
                  tmNow.tm_mday);
    return std::string(buf);
}

std::string LocalTimestamp() {
    const std::time_t now = std::time(nullptr);
    std::tm tmNow{};
#if defined(_WIN32)
    localtime_s(&tmNow, &now);
#else
    localtime_r(&now, &tmNow);
#endif
    char buf[32];
    std::snprintf(buf, sizeof(buf), "%04d-%02d-%02d %02d:%02d:%02d", tmNow.tm_year + 1900,
                  tmNow.tm_mon + 1, tmNow.tm_mday, tmNow.tm_hour, tmNow.tm_min, tmNow.tm_sec);
    return std::string(buf);
}

// ---- TokenBudget ----

void TokenBudget::Configure(int maxPerRequest, int maxPerDay) {
    std::lock_guard<std::mutex> lock(m_mutex);
    m_maxPerRequest = maxPerRequest > 0 ? maxPerRequest : 8000;
    m_maxPerDay = maxPerDay > 0 ? maxPerDay : 200000;
}

int TokenBudget::MaxPerRequest() const {
    std::lock_guard<std::mutex> lock(m_mutex);
    return m_maxPerRequest;
}

int TokenBudget::MaxPerDay() const {
    std::lock_guard<std::mutex> lock(m_mutex);
    return m_maxPerDay;
}

void TokenBudget::RollDayLocked() const {
    const std::string today = LocalDayKey();
    if (m_day != today) {
        m_day = today;
        m_used = 0;
    }
}

bool TokenBudget::CanSpend(int estimatedTokens, std::string* outReason) {
    std::lock_guard<std::mutex> lock(m_mutex);
    RollDayLocked();
    const int estimated = std::max(0, estimatedTokens);
    if (estimated > m_maxPerRequest) {
        if (outReason != nullptr) {
            *outReason = "request estimate " + std::to_string(estimated) +
                         " tokens exceeds per-request budget " + std::to_string(m_maxPerRequest);
        }
        return false;
    }
    if (m_used + estimated > m_maxPerDay) {
        if (outReason != nullptr) {
            *outReason = "daily token budget exceeded (" + std::to_string(m_used) + " + " +
                         std::to_string(estimated) + " > " + std::to_string(m_maxPerDay) + ")";
        }
        return false;
    }
    return true;
}

void TokenBudget::RecordUsage(int promptTokens, int completionTokens) {
    std::lock_guard<std::mutex> lock(m_mutex);
    RollDayLocked();
    m_used += std::max(0, promptTokens) + std::max(0, completionTokens);
}

int TokenBudget::UsedToday() const {
    std::lock_guard<std::mutex> lock(m_mutex);
    RollDayLocked();
    return m_used;
}

int TokenBudget::RemainingToday() const {
    std::lock_guard<std::mutex> lock(m_mutex);
    RollDayLocked();
    return std::max(0, m_maxPerDay - m_used);
}

void TokenBudget::Reset() {
    std::lock_guard<std::mutex> lock(m_mutex);
    m_used = 0;
    m_day = LocalDayKey();
}

// ---- AuditLog ----

void AuditLog::SetPath(const std::string& path) {
    std::lock_guard<std::mutex> lock(m_mutex);
    m_path = path;
}

void AuditLog::Log(const std::string& event, const nlohmann::json& fields) {
    std::lock_guard<std::mutex> lock(m_mutex);
    if (m_path.empty()) return;
    nlohmann::json entry = fields.is_object() ? fields : nlohmann::json::object();
    entry["time"] = LocalTimestamp();
    entry["event"] = event;
    fs::CreateParentDirectories(m_path);
    std::ofstream out(m_path, std::ios::app | std::ios::binary);
    if (!out) {
        GE_WARNF("ai", ErrorCode::FileWriteFailed, "Cannot append AI audit log '%s'", m_path.c_str());
        return;
    }
    out << entry.dump() << "\n";
}

void AuditLog::Clear() {
    std::lock_guard<std::mutex> lock(m_mutex);
    if (m_path.empty()) return;
    fs::CreateParentDirectories(m_path);
    std::ofstream out(m_path, std::ios::trunc | std::ios::binary);
}

std::vector<nlohmann::json> AuditLog::ReadAll() const {
    std::lock_guard<std::mutex> lock(m_mutex);
    std::vector<nlohmann::json> entries;
    if (m_path.empty()) return entries;
    std::ifstream in(m_path, std::ios::binary);
    std::string line;
    while (std::getline(in, line)) {
        if (line.empty()) continue;
        nlohmann::json j = nlohmann::json::parse(line, nullptr, false);
        if (!j.is_discarded() && j.is_object()) entries.push_back(std::move(j));
    }
    return entries;
}

} // namespace ge::ai
