// GERuntime entry point: standalone packaged game runtime.
// Contains no editor, no ImGui and no AI modules. Assets come either from a .gepak package
// next to the executable (extracted to a local cache and remapped as ProjectRoot) or from a
// loose project folder next to the executable.
#define SDL_MAIN_HANDLED
#include <SDL.h>

#include "blueprint/BlueprintModule.h"
#include "build/PakArchive.h"
#include "core/Application.h"
#include "core/CommandLine.h"
#include "core/ErrorCode.h"
#include "core/Version.h"
#include "log/Logger.h"
#include "platform/FileSystem.h"
#include "platform/Paths.h"
#include "scene/SceneModule.h"
#include "scripting/ScriptModule.h"

#include <cstdio>
#include <string>

namespace {

std::string FindPakInDirectory(const std::string& dir, const std::string& preferredStem) {
    if (!dir.empty() && !preferredStem.empty()) {
        const std::string preferred = ge::fs::JoinPath(dir, preferredStem + ".gepak");
        if (ge::fs::IsRegularFile(preferred)) return ge::fs::Normalize(ge::fs::Absolute(preferred));
    }
    if (!ge::fs::IsDirectory(dir)) return std::string();
    for (const auto& file : ge::fs::ListDirectory(dir, false, ".gepak")) {
        if (ge::fs::IsRegularFile(file)) return ge::fs::Normalize(ge::fs::Absolute(file));
    }
    return std::string();
}

} // namespace

int main(int argc, char** argv) {
    SDL_SetMainReady();

    const ge::AppOptions opts = ge::ParseCommandLine(argc, argv);
    const char* argv0 = argc > 0 && argv[0] != nullptr ? argv[0] : ".";
    if (opts.showHelp) {
        std::printf("%s\n", ge::UsageText().c_str());
        return 0;
    }
    if (opts.showVersion) {
        std::printf("%s v%s - %s\n", ge::kEngineName, ge::kEngineVersion, ge::kEngineTagline);
        return 0;
    }

    ge::AppOptions effective = opts;
    effective.noEditor = true; // runtime: no editor UI, 3D scene renders directly to the window
    const std::string exeAbs = ge::fs::Normalize(ge::fs::Absolute(argv0));
    const std::string exeDir = ge::fs::ParentPath(exeAbs);
    const std::string exeStem = ge::fs::Stem(ge::fs::FileName(exeAbs));

    // ---- resolve the package: explicit --pak, else <exe>.gepak or any .gepak next to the exe ----
    std::string pakPath;
    if (!opts.pakPath.empty()) {
        const std::string direct = ge::fs::Normalize(ge::fs::Absolute(opts.pakPath));
        if (ge::fs::Exists(direct)) {
            pakPath = direct;
        } else {
            const std::string besideExe = ge::fs::Normalize(ge::fs::JoinPath(exeDir, opts.pakPath));
            pakPath = ge::fs::Exists(besideExe) ? besideExe : direct;
        }
    } else {
        pakPath = FindPakInDirectory(exeDir, exeStem);
    }

    if (!pakPath.empty()) {
        if (!ge::fs::IsRegularFile(pakPath)) {
            std::fprintf(stderr, "GERuntime: package not found: %s\n", pakPath.c_str());
            return 1;
        }
        const std::string stem = ge::fs::Stem(ge::fs::FileName(pakPath));
        std::string extractDir = ge::fs::JoinPath(ge::fs::JoinPath(exeDir, ".gepak_cache"), stem);
        ge::fs::RemoveDirectoryRecursive(extractDir);
        ge::ErrorCode err = ge::ErrorCode::Ok;
        size_t extracted = 0;
        if (!ge::PakArchive::ExtractAll(pakPath, extractDir, &extracted, &err)) {
            // Fallback when the executable directory is read-only.
            ge::paths::Initialize(argv0, opts.projectDir);
            extractDir = ge::fs::JoinPath(ge::fs::JoinPath(ge::paths::BuildTmpDir(), "gepak_cache"), stem);
            ge::fs::RemoveDirectoryRecursive(extractDir);
            if (!ge::PakArchive::ExtractAll(pakPath, extractDir, &extracted, &err)) {
                std::fprintf(stderr, "GERuntime: failed to extract package '%s' (code %d)\n",
                             pakPath.c_str(), ge::ToInt(err));
                return 1;
            }
        }
        // Path remap: extracted package root becomes the project root for scenes/scripts/assets.
        effective.projectDir = extractDir;
    } else if (effective.projectDir.empty()) {
        if (ge::fs::IsRegularFile(ge::fs::JoinPath(exeDir, "project.geproj"))) {
            effective.projectDir = exeDir;
        }
    }

    ge::Application app(effective);
    ge::RegisterDefaultEngineModules(app);
    ge::RegisterScriptingModule(app);
    ge::RegisterBlueprintModule(app);
    if (!app.Initialize(argv0)) return 1;

    GE_INFOF("runtime", ge::ErrorCode::Ok, "GERuntime ready (projectRoot='%s', pak='%s')",
             ge::paths::ProjectRoot().c_str(), pakPath.c_str());
    const int rc = app.Run();
    ge::log::Logger::Get().Shutdown();
    return rc;
}
