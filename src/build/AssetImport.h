#pragma once

#include "core/ErrorCode.h"
#include "nlohmann/json.hpp"

#include <string>
#include <vector>

namespace ge {

enum class ImportSeverity : int {
    Tip = 0,
    Warn = 1,
    Error = 2,
};

const char* ImportSeverityName(ImportSeverity severity); // "tip" | "warn" | "error"
ImportSeverity ImportSeverityFromName(const std::string& name);

struct ImportIssue {
    ImportSeverity severity = ImportSeverity::Tip;
    std::string code;
    std::string message;
    std::string suggestion;
};

struct ImportReport {
    std::string assetPath;    // project-relative (or original when outside the project)
    std::string absolutePath;
    std::string type;         // "texture" | "model" | "audio" | "font" | "shader" | "tilemap" | "unknown"
    bool ok = false;          // true when there is no Error issue
    std::vector<ImportIssue> issues;
    nlohmann::json settings = nlohmann::json::object();
    nlohmann::json stats = nlohmann::json::object();
    // Import(): project-relative destination of the copied/imported asset (e.g.
    // "assets/textures/ok.png"); empty when the import failed or Inspect was used.
    std::string importedTo;

    bool HasErrors() const;
    int Count(ImportSeverity severity) const;
    nlohmann::json ToJson() const;
};

// Resource import validation wizard backend (16.1): inspects textures (.png/.jpg/.jpeg/.bmp/.tga),
// models (.obj/.gltf/.glb), audio (.wav/.ogg/.mp3/.flac), fonts (.ttf/.otf), shaders
// (.vert/.frag/.glsl/.shader) and Tiled maps (.tmx/.tsx/.tmj/.json), grading issues as
// Error / Warn / Tip and producing `.geimport` settings files.
class AssetImport {
public:
    // Validation-only inspection (no files are copied). Kept compatible with v2.8.1.
    static ImportReport Inspect(const std::string& path, const std::string& projectRoot = "");

    // Real import: validate/decode first, then copy into <projectRoot>/assets/<subdir>/<file>
    // (default subdirs: textures/models/sounds/fonts/shaders/maps; options["dest"] overrides the
    // relative subdirectory). options:
    //   "dest":      relative subdirectory under assets/ (e.g. "textures/ui");
    //   "overwrite": bool, default true; false -> append "_1","_2",... to avoid clobbering;
    //   "slice":     {"tileWidth":W,"tileHeight":H,"margin":M,"spacing":S} atlas slicing for
    //                textures (also read from an existing .geimport when omitted).
    // On validation failure no destination file is written. Returns a report with importedTo.
    static ImportReport Import(const std::string& sourcePath, const std::string& projectRoot,
                               const nlohmann::json& options = {});

    // "<asset path>.geimport" (appended, normalized).
    static std::string SettingsPathFor(const std::string& assetPath);
    static bool SaveSettings(const ImportReport& report, std::string* outPath = nullptr,
                             ErrorCode* outError = nullptr);
    static bool LoadSettings(const std::string& geimportPath, nlohmann::json& outDoc,
                             ErrorCode* outError = nullptr);
};

} // namespace ge
