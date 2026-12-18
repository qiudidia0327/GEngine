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
    std::string type;         // "texture" | "model" | "audio" | "unknown"
    bool ok = false;          // true when there is no Error issue
    std::vector<ImportIssue> issues;
    nlohmann::json settings = nlohmann::json::object();
    nlohmann::json stats = nlohmann::json::object();

    bool HasErrors() const;
    int Count(ImportSeverity severity) const;
    nlohmann::json ToJson() const;
};

// Resource import validation wizard backend (16.1): inspects textures (.png/.jpg/.bmp/.tga),
// models (.obj) and audio (.wav/.ogg), grading issues as Error / Warn / Tip and producing
// `.geimport` settings files.
class AssetImport {
public:
    static ImportReport Inspect(const std::string& path, const std::string& projectRoot = "");
    // "<asset path>.geimport" (appended, normalized).
    static std::string SettingsPathFor(const std::string& assetPath);
    static bool SaveSettings(const ImportReport& report, std::string* outPath = nullptr,
                             ErrorCode* outError = nullptr);
    static bool LoadSettings(const std::string& geimportPath, nlohmann::json& outDoc,
                             ErrorCode* outError = nullptr);
};

} // namespace ge
