#pragma once

#include <string>

namespace ge::editor {

// First-run 5-step onboarding guide state (16.1), persisted under the "onboarding" key of
// user_settings.json (other keys such as "shortcuts" are preserved when saving).
// Steps: 1 create project -> 2 drag a node -> 3 write one Lua line -> 4 connect a blueprint
// -> 5 press Play. Can be skipped and replayed from Help -> Getting Started Guide.
class Onboarding {
public:
    static constexpr int kStepCount = 5;

    static Onboarding& Get();

    void LoadFromFile(const std::string& path);
    bool SaveToFile(const std::string& path) const;

    int Step() const { return m_step; }
    bool IsCompleted() const { return m_completed; }
    bool IsSkipped() const { return m_skipped; }
    bool ShouldShowOnFirstRun() const { return !m_completed && !m_skipped; }

    void Next();
    void Back();
    void GoTo(int step);
    void Skip();
    void Complete();
    // Reopens the guide from step 1 (Help -> Getting Started Guide).
    void ResetForReplay();
    void Reset();

    static const char* StepTitleKey(int step); // i18n keys "guide.stepN.title"
    static const char* StepBodyKey(int step);  // i18n keys "guide.stepN.body"
    static std::string SettingsPath();         // <ProjectRoot>/user_settings.json

private:
    Onboarding() = default;

    int m_step = 0;
    bool m_completed = false;
    bool m_skipped = false;
};

} // namespace ge::editor
