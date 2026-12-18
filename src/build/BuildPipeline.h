#pragma once

#include "build/BuildConfig.h"
#include "build/PakArchive.h"
#include "core/ErrorCode.h"
#include "nlohmann/json.hpp"

#include <cstdint>
#include <string>
#include <vector>

namespace ge {

struct BuildResult {
    bool ok = false;
    ErrorCode error = ErrorCode::Ok;
    std::string message;
    std::string outputDir;
    std::string executablePath;
    std::string pakPath;
    std::string logPath;
    int fileCount = 0;
    uint64_t pakBytes = 0;
    bool runtimeVerified = false;
    int runtimeExitCode = -1;
    std::string runtimeOutput; // captured stdout/stderr of the verification smoke run
    std::vector<std::string> runtimeDlls; // MinGW runtime DLLs bundled next to the exported exe
    std::vector<std::string> stages;

    nlohmann::json ToJson() const;
};

// Stage 16 packaging pipeline:
//   .gebuild config -> validate start scene -> collect project.geproj + assets/**
//   -> write .gepak -> copy GERuntime executable -> optional hidden smoke run (log check).
// Path remap: all pak entries are project-relative; the runtime extracts the pak next to the
// executable and sets ProjectRoot to the extracted directory, so every engine subsystem
// (scenes, scripts, resources) resolves identically to the editor project.
class BuildPipeline {
public:
    static BuildConfig DefaultConfigForProject(const std::string& projectRoot,
                                               const std::string& gameName = "");
    // Project files to package (relative paths): "project.geproj" + files below assets/.
    static std::vector<std::string> CollectAssetFiles(const std::string& projectRoot);
    // Project-relative .gescene files under assets/ (sorted, used by the export wizard).
    static std::vector<std::string> ListProjectScenes(const std::string& projectRoot);
    // Path of the built GERuntime executable next to the current executable (empty if missing).
    static std::string FindRuntimeExecutable();
    static std::string ExecutableFileName(const BuildConfig& config);
    static std::string PakFileName(const BuildConfig& config);
    static std::string DefaultBuildLogPath(const std::string& name);

    static bool Export(const BuildConfig& inputConfig, const std::string& projectRoot,
                       BuildResult& outResult);

    // Runs the exported executable hidden with "--headless --smoke", capturing its log output
    // and requiring exit code 0 plus the "SMOKE PASS" marker.
    static bool VerifyExportedRuntime(const std::string& exePath, const std::string& workingDir,
                                      int timeoutMs, std::string* outOutput, int* outExitCode,
                                      bool* outTimedOut = nullptr);

    // Resolves a CLI --export argument: "path.gebuild", "<root>/<arg>.gebuild" or
    // "<root>/build/<arg>.gebuild". Returns "" when nothing matches.
    static std::string ResolveConfigPath(const std::string& projectRoot, const std::string& arg);
};

} // namespace ge
