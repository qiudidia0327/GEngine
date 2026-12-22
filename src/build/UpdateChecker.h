#pragma once

#include <string>

namespace ge {

enum class UpdateStatus : int {
    Disabled = 0,        // no update_url configured
    UpToDate = 1,
    UpdateAvailable = 2,
    Failed = 3,          // network/parse failure (silent Warn, never blocks/installs)
};

struct UpdateCheckResult {
    UpdateStatus status = UpdateStatus::Disabled;
    std::string currentVersion;
    std::string latestVersion;
    std::string downloadUrl;
    std::string notes;
    std::string message;
};

// Read-only update checker (16.1): GETs a version manifest JSON
//   { "version": "x.y.z", "url": "...", "notes": "..." } (also accepts latest_version/download_url)
// and compares it with the current version. Never downloads or installs anything; failures are
// reported silently (Warn log only).
class UpdateChecker {
public:
    // Default release feed: the project's latest GitHub Release (API JSON).
    static std::string DefaultFeedUrl();
    // Numeric semver comparison (leading 'v' and pre-release/build suffixes are ignored).
    // Returns -1 when a < b, 0 when equal, 1 when a > b.
    static int CompareVersions(const std::string& a, const std::string& b);
    static UpdateCheckResult ParseVersionList(const std::string& jsonText,
                                              const std::string& currentVersion);
    static UpdateCheckResult CheckForUpdates(const std::string& url,
                                             const std::string& currentVersion,
                                             int timeoutMs = 8000);
    // Read-only URL configuration stored in user_settings.json ("update_url").
    static std::string LoadUrlFromSettings(const std::string& settingsPath);
    static bool SaveUrlToSettings(const std::string& settingsPath, const std::string& url);
};

} // namespace ge
