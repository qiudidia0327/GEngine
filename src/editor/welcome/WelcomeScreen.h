#pragma once

#include <string>
#include <vector>

namespace ge::editor {

struct EditorContext;

// ---- recent project list persisted in user_settings.json ("recent_projects") ----
// Helpers are file-based so they can be unit-tested without touching the repo settings.
std::string RecentProjectsSettingsPath(); // <EngineRoot>/user_settings.json
std::vector<std::string> LoadRecentProjectsFromFile(const std::string& settingsPath);
bool AddRecentProjectToFile(const std::string& settingsPath, const std::string& projectDir,
                            size_t maxCount = 8);
std::vector<std::string> LoadRecentProjects();
void RememberRecentProject(const std::string& projectDir);

// Draws the full-window start screen (project hub): branding, "new project" flow with template
// cards, "open sample project", recent projects and open-from-folder. Sets showWelcome to false
// when the user enters the editor (or opens another project through ctx.openProject).
void DrawWelcomeScreen(EditorContext& ctx, bool& showWelcome);

// Local developer registration helpers (also unit-tested).
std::string MakeDeveloperPass(const std::string& email);
bool IsValidEmail(const std::string& email);
// Opens the welcome screen with the developer pass modal already visible.
void RequestOpenDeveloperRegistration();

// ---- personalization: welcome tagline typewriter (persisted in user_settings.json) ----
struct WelcomeTypewriterSettings {
    bool enabled = true;
    float speed = 1.0f; // 0.5 = slow .. 2.0 = fast
};
WelcomeTypewriterSettings GetWelcomeTypewriterSettings();
void SetWelcomeTypewriterSettings(bool enabled, float speed);
// Restarts the tagline typewriter from its first character (call when re-entering the hub).
void ResetWelcomeTypewriter();

} // namespace ge::editor
