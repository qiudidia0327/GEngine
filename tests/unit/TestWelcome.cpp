#include "GE_Test.h"

#include "editor/welcome/WelcomeScreen.h"
#include "platform/FileSystem.h"
#include "platform/Paths.h"

#include "nlohmann/json.hpp"

#include <string>
#include <vector>

using namespace ge;
using namespace ge::editor;

GE_TEST(welcome, recent_projects_merge_preserves_settings) {
    const std::string dir = fs::JoinPath(paths::BuildTmpDir(), "unit_welcome");
    fs::RemoveDirectoryRecursive(dir);
    const std::string settingsPath = fs::JoinPath(dir, "user_settings.json");

    // Seed unrelated settings (shortcuts/language) that must survive recent-project updates.
    const std::string seed =
        "{\n  \"language\": \"en-US\",\n  \"shortcuts\": {\"save\": \"Ctrl+S\"}\n}\n";
    GE_CHECK(fs::WriteTextFile(settingsPath, seed));
    GE_CHECK(AddRecentProjectToFile(settingsPath, "projects/Alpha", 4));
    GE_CHECK(AddRecentProjectToFile(settingsPath, "projects/Beta", 4));

    std::vector<std::string> recent = LoadRecentProjectsFromFile(settingsPath);
    GE_CHECK_EQ(static_cast<int>(recent.size()), 2);
    GE_CHECK_EQ(recent[0], fs::Normalize(fs::Absolute("projects/Beta")));
    GE_CHECK_EQ(recent[1], fs::Normalize(fs::Absolute("projects/Alpha")));

    // Re-adding an existing project moves it to the front without duplicating.
    GE_CHECK(AddRecentProjectToFile(settingsPath, "projects/Alpha", 4));
    recent = LoadRecentProjectsFromFile(settingsPath);
    GE_CHECK_EQ(static_cast<int>(recent.size()), 2);
    GE_CHECK_EQ(recent[0], fs::Normalize(fs::Absolute("projects/Alpha")));

    // The max count is honoured and unrelated keys are preserved.
    GE_CHECK(AddRecentProjectToFile(settingsPath, "projects/Gamma", 2));
    GE_CHECK(AddRecentProjectToFile(settingsPath, "projects/Delta", 2));
    recent = LoadRecentProjectsFromFile(settingsPath);
    GE_CHECK_EQ(static_cast<int>(recent.size()), 2);
    GE_CHECK_EQ(recent[0], fs::Normalize(fs::Absolute("projects/Delta")));
    GE_CHECK_EQ(recent[1], fs::Normalize(fs::Absolute("projects/Gamma")));

    std::string text;
    GE_CHECK(fs::ReadTextFile(settingsPath, text));
    const nlohmann::json doc = nlohmann::json::parse(text, nullptr, false);
    GE_CHECK(!doc.is_discarded());
    GE_CHECK(doc.is_object());
    GE_CHECK_EQ(doc.value("language", std::string()), std::string("en-US"));
    GE_CHECK(doc.contains("shortcuts"));
    GE_CHECK_EQ(doc["shortcuts"].value("save", std::string()), std::string("Ctrl+S"));

    // Missing/invalid files degrade to an empty list instead of throwing.
    GE_CHECK(LoadRecentProjectsFromFile(fs::JoinPath(dir, "missing.json")).empty());
    GE_CHECK(fs::WriteTextFile(settingsPath, "{ not json"));
    GE_CHECK(LoadRecentProjectsFromFile(settingsPath).empty());
    GE_CHECK(AddRecentProjectToFile(settingsPath, "projects/Fresh", 4));
    recent = LoadRecentProjectsFromFile(settingsPath);
    GE_CHECK_EQ(static_cast<int>(recent.size()), 1);

    fs::RemoveDirectoryRecursive(dir);
}
