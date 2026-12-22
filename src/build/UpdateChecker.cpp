#include "build/UpdateChecker.h"

#include "core/ErrorCode.h"
#include "log/Logger.h"
#include "nlohmann/json.hpp"
#include "platform/FileSystem.h"
#include "platform/HttpClient.h"

#include <vector>

namespace ge {

namespace {

std::string Trim(const std::string& s) {
    size_t start = 0;
    while (start < s.size() && (s[start] == ' ' || s[start] == '\t' || s[start] == '\r' ||
                                s[start] == '\n')) {
        ++start;
    }
    size_t end = s.size();
    while (end > start && (s[end - 1] == ' ' || s[end - 1] == '\t' || s[end - 1] == '\r' ||
                           s[end - 1] == '\n')) {
        --end;
    }
    return s.substr(start, end - start);
}

std::vector<int> ParseVersionParts(const std::string& version) {
    std::string v = Trim(version);
    if (!v.empty() && (v[0] == 'v' || v[0] == 'V')) v.erase(0, 1);
    const size_t cut = v.find_first_of("-+");
    if (cut != std::string::npos) v = v.substr(0, cut);
    std::vector<int> parts;
    size_t start = 0;
    while (start <= v.size()) {
        const size_t dot = v.find('.', start);
        const std::string token =
            dot == std::string::npos ? v.substr(start) : v.substr(start, dot - start);
        int value = 0;
        bool any = false;
        for (char c : token) {
            if (c >= '0' && c <= '9') {
                value = value * 10 + (c - '0');
                any = true;
            } else {
                break;
            }
        }
        parts.push_back(any ? value : 0);
        if (dot == std::string::npos) break;
        start = dot + 1;
    }
    if (parts.empty()) parts.push_back(0);
    return parts;
}

std::string JsonString(const nlohmann::json& doc, const char* key) {
    if (doc.contains(key) && doc[key].is_string()) return doc[key].get<std::string>();
    return std::string();
}

} // namespace

std::string UpdateChecker::DefaultFeedUrl() {
    return "https://api.github.com/repos/qiudidia0327/GEngine/releases/latest";
}

int UpdateChecker::CompareVersions(const std::string& a, const std::string& b) {
    const std::vector<int> pa = ParseVersionParts(a);
    const std::vector<int> pb = ParseVersionParts(b);
    const size_t count = pa.size() > pb.size() ? pa.size() : pb.size();
    for (size_t i = 0; i < count; ++i) {
        const int va = i < pa.size() ? pa[i] : 0;
        const int vb = i < pb.size() ? pb[i] : 0;
        if (va < vb) return -1;
        if (va > vb) return 1;
    }
    return 0;
}

UpdateCheckResult UpdateChecker::ParseVersionList(const std::string& jsonText,
                                                  const std::string& currentVersion) {
    UpdateCheckResult result;
    result.currentVersion = currentVersion;
    nlohmann::json doc = nlohmann::json::parse(jsonText, nullptr, false);
    if (doc.is_discarded() || !doc.is_object()) {
        result.status = UpdateStatus::Failed;
        result.message = "invalid version manifest JSON";
        return result;
    }
    result.latestVersion = JsonString(doc, "version");
    if (result.latestVersion.empty()) result.latestVersion = JsonString(doc, "latest_version");
    // GitHub Releases API payload: { "tag_name": "v4.2.0", "html_url": "...", "body": "...",
    // "assets": [{ "name": "GEngine-Setup-4.2.0.exe", "browser_download_url": "..." }] }
    if (result.latestVersion.empty()) result.latestVersion = JsonString(doc, "tag_name");
    if (result.latestVersion.empty()) {
        result.status = UpdateStatus::Failed;
        result.message = "version manifest has no version field";
        return result;
    }
    result.downloadUrl = JsonString(doc, "url");
    if (result.downloadUrl.empty()) result.downloadUrl = JsonString(doc, "download_url");
    if (result.downloadUrl.empty()) result.downloadUrl = JsonString(doc, "html_url");
    if (doc.contains("assets") && doc["assets"].is_array()) {
        std::string fallbackAsset;
        for (const auto& asset : doc["assets"]) {
            if (!asset.is_object()) continue;
            const std::string dl = JsonString(asset, "browser_download_url");
            if (dl.empty()) continue;
            const std::string name = JsonString(asset, "name");
            if (fallbackAsset.empty()) fallbackAsset = dl;
            const std::string lower = [&name]() {
                std::string s = name;
                for (char& c : s) {
                    if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
                }
                return s;
            }();
            if (lower.find(".exe") != std::string::npos &&
                (lower.find("setup") != std::string::npos ||
                 lower.find("installer") != std::string::npos)) {
                result.downloadUrl = dl;
                break;
            }
        }
        if (result.downloadUrl.empty() || result.downloadUrl.find(".exe") == std::string::npos) {
            if (!fallbackAsset.empty()) result.downloadUrl = fallbackAsset;
        }
    }
    result.notes = JsonString(doc, "notes");
    if (result.notes.empty()) result.notes = JsonString(doc, "body");
    if (CompareVersions(result.latestVersion, currentVersion) > 0) {
        result.status = UpdateStatus::UpdateAvailable;
        result.message = "update available: " + result.latestVersion;
    } else {
        result.status = UpdateStatus::UpToDate;
        result.message = "up to date (" + currentVersion + ")";
    }
    return result;
}

UpdateCheckResult UpdateChecker::CheckForUpdates(const std::string& url,
                                                 const std::string& currentVersion,
                                                 int timeoutMs) {
    UpdateCheckResult result;
    result.currentVersion = currentVersion;
    const std::string trimmed = Trim(url);
    if (trimmed.empty()) {
        result.status = UpdateStatus::Disabled;
        result.message = "update check is not configured (update_url is empty)";
        return result;
    }
    if (!platform::HttpAvailable()) {
        result.status = UpdateStatus::Failed;
        result.message = "HTTP backend unavailable";
        GE_WARN("updater", ErrorCode::AiNetworkFailed, "Update check skipped: HTTP backend unavailable");
        return result;
    }
    platform::HttpRequest request;
    request.method = "GET";
    request.url = trimmed;
    request.headers["Accept"] = "application/json";
    request.headers["User-Agent"] = "GEngine/4.2.0 (UpdateChecker)";
    request.headers["X-GitHub-Api-Version"] = "2022-11-28";
    request.connectTimeoutMs = 3500;
    request.sendTimeoutMs = 5000;
    request.receiveTimeoutMs = 6000;
    request.totalTimeoutMs = timeoutMs > 0 ? timeoutMs : 8000;
    const platform::HttpResponse response = platform::HttpSend(request);
    if (!response.ok || response.status != 200) {
        result.status = UpdateStatus::Failed;
        result.message = !response.ok ? ("request failed: " + response.error)
                                      : ("HTTP " + std::to_string(response.status));
        // Silent Warn only: never show modal dialogs / never block the editor.
        GE_WARNF("updater", ErrorCode::AiNetworkFailed, "Update check failed (silent): %s",
                 result.message.c_str());
        return result;
    }
    result = ParseVersionList(response.body, currentVersion);
    if (result.status == UpdateStatus::Failed) {
        GE_WARNF("updater", ErrorCode::AiNetworkFailed, "Update check failed (silent): %s",
                 result.message.c_str());
    } else {
        GE_INFOF("updater", ErrorCode::Ok, "Update check finished: %s", result.message.c_str());
    }
    return result;
}

std::string UpdateChecker::LoadUrlFromSettings(const std::string& settingsPath) {
    std::string text;
    if (!fs::ReadTextFile(settingsPath, text)) return std::string();
    const nlohmann::json doc = nlohmann::json::parse(text, nullptr, false);
    if (doc.is_discarded() || !doc.is_object()) return std::string();
    return JsonString(doc, "update_url");
}

bool UpdateChecker::SaveUrlToSettings(const std::string& settingsPath, const std::string& url) {
    nlohmann::json doc = nlohmann::json::object();
    std::string existing;
    if (fs::Exists(settingsPath) && fs::ReadTextFile(settingsPath, existing)) {
        nlohmann::json parsed = nlohmann::json::parse(existing, nullptr, false);
        if (!parsed.is_discarded() && parsed.is_object()) doc = parsed;
    }
    doc["update_url"] = Trim(url);
    return fs::WriteTextFile(settingsPath, doc.dump(2) + "\n");
}

} // namespace ge
