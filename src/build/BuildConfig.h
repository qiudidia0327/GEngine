#pragma once

#include "core/ErrorCode.h"
#include "nlohmann/json.hpp"

#include <string>

namespace ge {

// .gebuild export configuration (format_version 1):
// {
//   "format_version": 1,
//   "name": "MyGame",
//   "start_scene": "assets/scenes/main.gescene",
//   "output_dir": "dist/MyGame",
//   "executable_name": "MyGame",
//   "verify_run": true,
//   "hide_console": false
// }
struct BuildConfig {
    static constexpr int kLatestFormatVersion = 1;

    std::string name = "MyGame";
    std::string startScene = "assets/scenes/main.gescene"; // project-relative
    std::string outputDir = "dist/MyGame";                  // project-relative or absolute
    std::string executableName;                             // sanitized from name when empty
    bool verifyRun = true; // run the exported exe --headless --smoke after packaging
    bool compressPak = true; // zstd-compress .gepak entries when the build has zstd support
    // Windows only: patch the copied exe's PE subsystem from CONSOLE (3) to
    // WINDOWS_GUI (2) so double-clicking the shipped game does not open a CMD
    // window. Defaults to false so development debugging keeps its console.
    // Only the exported copy is modified; the development GERuntime.exe is untouched.
    bool hideConsole = false;

    static BuildConfig Default(const std::string& gameName = "");
    // Keeps [A-Za-z0-9_.-], replaces everything else with '_', falls back to "Game".
    static std::string SanitizeExecutableName(const std::string& name);
    // Fills executableName from name and validates required fields. Returns false with message.
    bool NormalizeAndValidate(std::string* outMessage = nullptr);
    bool Validate(std::string* outMessage = nullptr) const;

    nlohmann::json ToJson() const;
    static bool FromJson(const nlohmann::json& doc, BuildConfig& out, std::string* outMessage = nullptr);
    static bool LoadFromString(const std::string& text, BuildConfig& out,
                               ErrorCode* outError = nullptr, std::string* outMessage = nullptr);
    static bool LoadFromFile(const std::string& path, BuildConfig& out, ErrorCode* outError = nullptr,
                             std::string* outMessage = nullptr);
    static std::string SaveToString(const BuildConfig& config);
    static bool SaveToFile(const BuildConfig& config, const std::string& path,
                           ErrorCode* outError = nullptr);
};

} // namespace ge
