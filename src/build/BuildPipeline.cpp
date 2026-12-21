#include "build/BuildPipeline.h"

#include "build/PeSubsystem.h"
#include "log/Logger.h"
#include "platform/FileSystem.h"
#include "platform/Paths.h"
#include "platform/Process.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <map>
#include <sstream>

namespace ge {

namespace {

std::string ToLower(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return s;
}

bool EndsWithIgnoreCase(const std::string& s, const std::string& suffix) {
    if (s.size() < suffix.size()) return false;
    return ToLower(s.substr(s.size() - suffix.size())) == ToLower(suffix);
}

bool IsAbsPath(const std::string& p) {
    return (p.size() >= 2 && p[1] == ':') || (!p.empty() && (p[0] == '/' || p[0] == '\\'));
}

std::string StripExeSuffix(std::string name) {
    if (EndsWithIgnoreCase(name, ".exe") && name.size() > 4) name.resize(name.size() - 4);
    return name;
}

bool ReadBinary(const std::string& absPath, std::string& out) {
    std::vector<uint8_t> bytes;
    if (!fs::ReadBinaryFile(absPath, bytes)) return false;
    out.assign(reinterpret_cast<const char*>(bytes.data()), bytes.size());
    return true;
}

// Directories that may contain the MinGW runtime DLLs required by the runtime executable.
std::vector<std::string> RuntimeDllDirs() {
    std::vector<std::string> dirs;
#ifdef GE_MINGW_RUNTIME_DIR
    dirs.push_back(fs::Normalize(GE_MINGW_RUNTIME_DIR));
#endif
#if defined(_WIN32)
    const char* pathEnv = std::getenv("PATH");
    if (pathEnv != nullptr) {
        std::string path = pathEnv;
        size_t start = 0;
        while (start <= path.size()) {
            const size_t sep = path.find(';', start);
            const std::string dir =
                sep == std::string::npos ? path.substr(start) : path.substr(start, sep - start);
            if (!dir.empty()) dirs.push_back(fs::Normalize(dir));
            if (sep == std::string::npos) break;
            start = sep + 1;
        }
    }
#endif
    return dirs;
}

void WriteBuildLog(const BuildResult& result) {
    if (result.logPath.empty()) return;
    std::ostringstream os;
    for (const auto& stage : result.stages) os << stage << "\n";
    os << "RESULT: " << (result.ok ? "OK" : "FAILED") << "\n";
    if (!result.message.empty()) os << "MESSAGE: " << result.message << "\n";
    fs::CreateParentDirectories(result.logPath);
    fs::WriteTextFile(result.logPath, os.str());
}

} // namespace

nlohmann::json BuildResult::ToJson() const {
    nlohmann::json j = nlohmann::json::object();
    j["ok"] = ok;
    j["error"] = ToInt(error);
    j["message"] = message;
    j["output_dir"] = outputDir;
    j["executable"] = executablePath;
    j["pak"] = pakPath;
    j["log"] = logPath;
    j["file_count"] = fileCount;
    j["pak_bytes"] = pakBytes;
    j["runtime_verified"] = runtimeVerified;
    j["runtime_exit_code"] = runtimeExitCode;
    j["runtime_dlls"] = runtimeDlls;
    return j;
}

BuildConfig BuildPipeline::DefaultConfigForProject(const std::string& projectRoot,
                                                   const std::string& gameName) {
    std::string projectName = gameName;
    std::string startScene;
    const std::string projectFile = fs::JoinPath(projectRoot, "project.geproj");
    std::string text;
    if (fs::ReadTextFile(projectFile, text)) {
        const nlohmann::json doc = nlohmann::json::parse(text, nullptr, false);
        if (!doc.is_discarded() && doc.is_object()) {
            if (projectName.empty() && doc.contains("name") && doc["name"].is_string()) {
                projectName = doc["name"].get<std::string>();
            }
            if (doc.contains("start_scene") && doc["start_scene"].is_string()) {
                startScene = doc["start_scene"].get<std::string>();
            }
        }
    }
    BuildConfig config = BuildConfig::Default(projectName);
    if (!startScene.empty() && fs::IsRegularFile(fs::JoinPath(projectRoot, startScene))) {
        config.startScene = startScene;
    } else {
        const std::vector<std::string> scenes = ListProjectScenes(projectRoot);
        if (!scenes.empty()) config.startScene = scenes.front();
    }
    return config;
}

std::vector<std::string> BuildPipeline::ListProjectScenes(const std::string& projectRoot) {
    const std::string root = fs::Normalize(fs::Absolute(projectRoot));
    std::vector<std::string> scenes;
    const std::string assetsDir = fs::JoinPath(root, "assets");
    if (!fs::IsDirectory(assetsDir)) return scenes;
    for (const auto& file : fs::ListDirectory(assetsDir, true, ".gescene")) {
        const std::string abs = fs::Normalize(fs::Absolute(file));
        if (abs.size() <= root.size() + 1) continue;
        scenes.push_back(abs.substr(root.size() + 1));
    }
    std::sort(scenes.begin(), scenes.end());
    scenes.erase(std::unique(scenes.begin(), scenes.end()), scenes.end());
    return scenes;
}

std::vector<std::string> BuildPipeline::CollectAssetFiles(const std::string& projectRoot) {
    const std::string root = fs::Normalize(fs::Absolute(projectRoot));
    std::vector<std::string> files;
    if (fs::IsRegularFile(fs::JoinPath(root, "project.geproj"))) files.push_back("project.geproj");
    const std::string assetsDir = fs::JoinPath(root, "assets");
    if (fs::IsDirectory(assetsDir)) {
        for (const auto& file : fs::ListDirectory(assetsDir, true)) {
            const std::string abs = fs::Normalize(fs::Absolute(file));
            if (abs.size() <= root.size() + 1) continue;
            const std::string rel = abs.substr(root.size() + 1);
            if (rel.empty() || rel.find("..") != std::string::npos) continue;
            files.push_back(rel);
        }
    }
    std::sort(files.begin(), files.end());
    files.erase(std::unique(files.begin(), files.end()), files.end());
    return files;
}

std::string BuildPipeline::FindRuntimeExecutable() {
    const std::string name =
#if defined(_WIN32)
        "GERuntime.exe";
#else
        "GERuntime";
#endif
    const std::string exeDir = paths::ExecutableDir();
    const std::string candidates[] = {
        fs::JoinPath(exeDir, name),
        fs::JoinPath(paths::EngineRoot(), "build_agent/bin/" + name),
        fs::JoinPath(paths::EngineRoot(), "build/bin/" + name),
    };
    for (const auto& candidate : candidates) {
        if (!candidate.empty() && fs::IsRegularFile(candidate)) return fs::Normalize(fs::Absolute(candidate));
    }
    return std::string();
}

std::string BuildPipeline::ExecutableFileName(const BuildConfig& config) {
    const std::string base = StripExeSuffix(config.executableName.empty()
                                                ? BuildConfig::SanitizeExecutableName(config.name)
                                                : config.executableName);
#if defined(_WIN32)
    return base + ".exe";
#else
    return base;
#endif
}

std::string BuildPipeline::PakFileName(const BuildConfig& config) {
    const std::string base = StripExeSuffix(config.executableName.empty()
                                                ? BuildConfig::SanitizeExecutableName(config.name)
                                                : config.executableName);
    return base + ".gepak";
}

std::string BuildPipeline::DefaultBuildLogPath(const std::string& name) {
    return fs::JoinPath(paths::LogsDir(), "build_" + BuildConfig::SanitizeExecutableName(name) + ".log");
}

std::string BuildPipeline::ResolveConfigPath(const std::string& projectRoot, const std::string& arg) {
    if (arg.empty()) return std::string();
    if (EndsWithIgnoreCase(arg, ".gebuild")) {
        const std::string candidate =
            IsAbsPath(arg) ? fs::Normalize(arg) : fs::JoinPath(projectRoot, arg);
        if (fs::IsRegularFile(candidate)) return candidate;
        return std::string();
    }
    const std::string direct = fs::JoinPath(projectRoot, arg + ".gebuild");
    if (fs::IsRegularFile(direct)) return direct;
    const std::string underBuild = fs::JoinPath(fs::JoinPath(projectRoot, "build"), arg + ".gebuild");
    if (fs::IsRegularFile(underBuild)) return underBuild;
    return std::string();
}

bool BuildPipeline::VerifyExportedRuntime(const std::string& exePath, const std::string& workingDir,
                                          int timeoutMs, std::string* outOutput,
                                          int* outExitCode, bool* outTimedOut) {
    if (outOutput != nullptr) outOutput->clear();
    if (outExitCode != nullptr) *outExitCode = -1;
    if (outTimedOut != nullptr) *outTimedOut = false;
    if (!fs::IsRegularFile(exePath)) return false;
    const platform::ProcessResult run = platform::RunProcessHidden(
        exePath, {"--headless", "--smoke"}, workingDir, timeoutMs > 0 ? timeoutMs : 30000, true);
    if (outExitCode != nullptr) *outExitCode = run.exitCode;
    if (outTimedOut != nullptr) *outTimedOut = run.timedOut;
    std::string output = run.output;
    if (!run.error.empty()) {
        if (!output.empty()) output += "\n";
        output += run.error;
    }
    if (outOutput != nullptr) *outOutput = output;
    if (!run.launched || run.timedOut || !run.exited || run.exitCode != 0) return false;
    return output.find("SMOKE PASS") != std::string::npos;
}

bool BuildPipeline::Export(const BuildConfig& inputConfig, const std::string& projectRoot,
                           BuildResult& outResult) {
    outResult = BuildResult{};
    BuildConfig config = inputConfig;
    const std::string root =
        fs::Normalize(fs::Absolute(projectRoot.empty() ? paths::ProjectRoot() : projectRoot));
    outResult.outputDir = "";
    outResult.message.clear();
    outResult.error = ErrorCode::Ok;

    const auto finish = [&outResult](bool ok) -> bool {
        outResult.ok = ok;
        WriteBuildLog(outResult);
        return ok;
    };
    const auto fail = [&](ErrorCode code, const std::string& message) -> bool {
        outResult.ok = false;
        outResult.error = code;
        outResult.message = message;
        outResult.stages.push_back("FAILED: " + message);
        GE_ERRORF("build", code, "%s", message.c_str());
        return finish(false);
    };

    outResult.logPath = DefaultBuildLogPath(inputConfig.name.empty() ? "Game" : inputConfig.name);
    outResult.stages.push_back("Export started (project root: " + root + ")");

    std::string message;
    if (!config.NormalizeAndValidate(&message)) {
        return fail(ErrorCode::BuildConfigInvalid, message);
    }
    outResult.logPath = DefaultBuildLogPath(config.executableName);
    outResult.stages.push_back("Config: name='" + config.name + "' executable='" +
                               config.executableName + "' start_scene='" + config.startScene + "'");

    // ---- validate start scene ----
    std::string startRel = fs::Normalize(config.startScene);
    const std::string startAbs =
        fs::Normalize(fs::Absolute(IsAbsPath(startRel) ? startRel : fs::JoinPath(root, startRel)));
    const std::string rootLower = ToLower(root);
    const std::string startLower = ToLower(startAbs);
    if (startLower.size() <= rootLower.size() + 1 ||
        startLower.compare(0, rootLower.size(), rootLower) != 0 || startLower[rootLower.size()] != '/') {
        return fail(ErrorCode::BuildStageFailed,
                    "start scene must be inside the project: '" + config.startScene + "'");
    }
    startRel = startAbs.substr(root.size() + 1);
    if (!fs::IsRegularFile(startAbs)) {
        return fail(ErrorCode::BuildStageFailed, "start scene not found: '" + startRel + "'");
    }

    // ---- locate runtime executable ----
    const std::string runtimeExe = FindRuntimeExecutable();
    if (runtimeExe.empty()) {
        return fail(ErrorCode::BuildStageFailed,
                    "GERuntime executable not found (build the GERuntime target first)");
    }
    outResult.stages.push_back("Runtime executable: " + runtimeExe);

    // ---- collect files (project.geproj + assets/** + start scene) ----
    std::map<std::string, std::string> fileMap; // rel path -> content
    const std::string projectFileAbs = fs::JoinPath(root, "project.geproj");
    std::string projectText;
    if (fs::IsRegularFile(projectFileAbs) && fs::ReadTextFile(projectFileAbs, projectText)) {
        fileMap["project.geproj"] = projectText;
    } else {
        const nlohmann::json synthetic = {{"format_version", 1},
                                          {"name", config.name},
                                          {"start_scene", startRel},
                                          {"template", "export"}};
        fileMap["project.geproj"] = synthetic.dump(2);
        outResult.stages.push_back("project.geproj missing; generated a manifest for the package");
    }

    for (const auto& rel : CollectAssetFiles(root)) {
        if (rel == "project.geproj") continue;
        const std::string abs = fs::JoinPath(root, rel);
        std::string data;
        if (!ReadBinary(abs, data)) {
            return fail(ErrorCode::BuildStageFailed, "cannot read asset: " + rel);
        }
        fileMap[rel] = std::move(data);
    }
    if (fileMap.find(startRel) == fileMap.end()) {
        std::string data;
        if (!ReadBinary(startAbs, data)) {
            return fail(ErrorCode::BuildStageFailed, "cannot read start scene: " + startRel);
        }
        fileMap[startRel] = std::move(data);
    }
    std::vector<PakArchive::FileData> files;
    files.reserve(fileMap.size());
    for (auto& kv : fileMap) files.push_back({kv.first, std::move(kv.second)});
    outResult.fileCount = static_cast<int>(files.size());
    outResult.stages.push_back("Collected " + std::to_string(files.size()) + " project file(s)");

    // ---- output directory / copy executable / write pak ----
    const std::string outDir = fs::Normalize(fs::Absolute(IsAbsPath(config.outputDir)
                                                             ? config.outputDir
                                                             : fs::JoinPath(root, config.outputDir)));
    fs::CreateDirectories(outDir);
    outResult.outputDir = outDir;
    const std::string exeDest = fs::JoinPath(outDir, ExecutableFileName(config));
    const std::string pakDest = fs::JoinPath(outDir, PakFileName(config));
    outResult.executablePath = exeDest;
    outResult.pakPath = pakDest;

    bool exeCopied = false;
    if (ToLower(runtimeExe) != ToLower(exeDest)) {
        if (!fs::CopyFile(runtimeExe, exeDest, true)) {
            return fail(ErrorCode::BuildStageFailed, "failed to copy runtime executable to " + exeDest);
        }
        exeCopied = true;
    }
    outResult.stages.push_back("Copied runtime executable -> " + exeDest);

    // MinGW builds need their runtime DLLs next to the executable for a standalone folder.
#if defined(_WIN32)
    if (!runtimeExe.empty()) {
        const std::vector<std::string> dllNames = {"libstdc++-6.dll", "libgcc_s_seh-1.dll",
                                                   "libwinpthread-1.dll"};
        const std::vector<std::string> dllDirs = RuntimeDllDirs();
        for (const auto& dll : dllNames) {
            std::string source;
            for (const auto& dir : dllDirs) {
                const std::string candidate = fs::JoinPath(dir, dll);
                if (fs::IsRegularFile(candidate)) {
                    source = candidate;
                    break;
                }
            }
            if (source.empty()) continue; // static runtime or not present on this machine
            const std::string dllDest = fs::JoinPath(outDir, dll);
            if (fs::CopyFile(source, dllDest, true)) {
                outResult.runtimeDlls.push_back(dll);
            }
        }
        if (!outResult.runtimeDlls.empty()) {
            outResult.stages.push_back("Bundled " + std::to_string(outResult.runtimeDlls.size()) +
                                       " runtime DLL(s)");
        }
    }
#endif

    // Optional: hide the CMD console window for the shipped game. The PE
    // subsystem is patched ONLY on the copied export; the development runtime
    // (GERuntime.exe) is never modified.
    if (config.hideConsole) {
#if defined(_WIN32)
        if (exeCopied) {
            std::string peError;
            if (!PatchPeSubsystemFile(exeDest, kPeSubsystemWindowsGui, &peError)) {
                return fail(ErrorCode::BuildStageFailed, "hide console failed: " + peError);
            }
            outResult.stages.push_back("Patched PE subsystem to WINDOWS_GUI (hidden console)");
        } else {
            outResult.stages.push_back(
                "Warning: hide_console skipped because output executable is the development "
                "runtime itself; it was not modified");
        }
#else
        outResult.stages.push_back("hide_console ignored: PE subsystem patching is Windows-only");
#endif
    }


    ErrorCode pakError = ErrorCode::Ok;
    PakArchive::WriteOptions pakOptions;
    pakOptions.compress = config.compressPak && PakArchive::CompressSupported();
    if (!PakArchive::Write(pakDest, files, pakOptions, &pakError)) {
        return fail(ErrorCode::BuildPackageFailed, "failed to write .gepak archive: " + pakDest);
    }
    outResult.pakBytes = fs::FileSize(pakDest);
    outResult.stages.push_back("Wrote package archive -> " + pakDest + " (" +
                               std::to_string(outResult.pakBytes) + " bytes)");

    // ---- verify: hidden smoke run + log validation ----
    if (config.verifyRun) {
        std::string runOutput;
        int exitCode = -1;
        bool timedOut = false;
        const bool verified =
            VerifyExportedRuntime(exeDest, outDir, 30000, &runOutput, &exitCode, &timedOut);
        outResult.runtimeVerified = verified;
        outResult.runtimeExitCode = exitCode;
        outResult.runtimeOutput = runOutput;
        if (!verified) {
            const std::string tail = runOutput.size() > 600 ? runOutput.substr(runOutput.size() - 600)
                                                            : runOutput;
            return fail(ErrorCode::BuildPackageFailed,
                        "exported runtime smoke verification failed (exit=" +
                            std::to_string(exitCode) + (timedOut ? ", timed out" : "") +
                            ", expected 'SMOKE PASS'): " + tail);
        }
        outResult.stages.push_back("Runtime smoke verified: exit=0, log contains 'SMOKE PASS'");
    } else {
        outResult.stages.push_back("Runtime smoke verification skipped (verify_run=false)");
    }

    outResult.error = ErrorCode::Ok;
    outResult.message = "Export OK: " + exeDest + " + " + fs::FileName(pakDest) + " (" +
                        std::to_string(outResult.fileCount) + " files, " +
                        std::to_string(outResult.pakBytes) + " bytes)";
    outResult.stages.push_back(outResult.message);
    GE_INFOF("build", ErrorCode::Ok, "%s", outResult.message.c_str());
    return finish(true);
}

} // namespace ge
