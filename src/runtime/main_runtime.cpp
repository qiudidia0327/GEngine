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
#include "platform/Process.h"
#include "platform/Window.h"
#include "scene/SceneModule.h"
#include "scripting/ScriptModule.h"
#include "nlohmann/json.hpp"

#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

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
    std::vector<std::string> utf8ArgStorage;
    std::vector<char*> utf8ArgPointers;
    ge::platform::ConvertCommandLineToUtf8(argc, argv, utf8ArgStorage, utf8ArgPointers);

    ge::AppOptions opts = ge::ParseCommandLine(argc, argv);
    // build_agent compiles with GE_AGENT_MODE=1 for unattended GEEditor testing. A packaged
    // game must still open a normal playable window when double-clicked; keep agent defaults
    // only when the caller explicitly passes --agent.
    bool explicitAgent = false;
    for (int i = 1; i < argc; ++i) {
        if (argv[i] != nullptr && std::strcmp(argv[i], "--agent") == 0) explicitAgent = true;
    }
    if (!explicitAgent) opts.agentMode = false;
    bool explicitRenderer = false;
    for (int i = 1; i < argc; ++i) {
        if (argv[i] != nullptr && std::strcmp(argv[i], "--renderer") == 0) explicitRenderer = true;
    }
    // Standalone games default to OpenGL so machines without a Vulkan-capable GPU driver can
    // still launch by double-click; pass --renderer vulkan explicitly to opt into Vulkan.
    if (!explicitRenderer) opts.renderer = "opengl";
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
        ge::ErrorCode err = ge::ErrorCode::Ok;
        size_t extracted = 0;
        bool didExtract = false;
        // Launch cache: skips re-extraction when <extractDir>/.gepak_stamp matches the pak.
        if (!ge::PakArchive::ExtractAllCached(pakPath, extractDir, &extracted, &didExtract, &err)) {
            // Fallback when the executable directory is read-only.
            ge::paths::Initialize(argv0, opts.projectDir);
            extractDir = ge::fs::JoinPath(ge::fs::JoinPath(ge::paths::BuildTmpDir(), "gepak_cache"), stem);
            if (!ge::PakArchive::ExtractAllCached(pakPath, extractDir, &extracted, &didExtract,
                                                  &err)) {
                std::fprintf(stderr, "GERuntime: failed to extract package '%s' (code %d)\n",
                             pakPath.c_str(), ge::ToInt(err));
                return 1;
            }
        }
        if (!didExtract) {
            GE_INFOF("runtime", ge::ErrorCode::Ok,
                     "Reusing cached extraction of '%s' -> %s", pakPath.c_str(), extractDir.c_str());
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

    // Godot-style game window: title mirrors the project name from project.geproj.
    if (ge::Window* window = app.GetWindow()) {
        std::string projectText;
        if (ge::fs::ReadTextFile(ge::fs::JoinPath(ge::paths::ProjectRoot(), "project.geproj"),
                                 projectText)) {
            const auto project = nlohmann::json::parse(projectText, nullptr, false);
            if (!project.is_discarded() && project.is_object() && project.contains("name") &&
                project["name"].is_string()) {
                window->SetTitle(project["name"].get<std::string>() + " - " + ge::kEngineName +
                                 " v" + ge::kEngineVersion);
            }
        }
    }

    GE_INFOF("runtime", ge::ErrorCode::Ok, "GERuntime ready (projectRoot='%s', pak='%s')",
             ge::paths::ProjectRoot().c_str(), pakPath.c_str());
    const int rc = app.Run();
    ge::log::Logger::Get().Shutdown();
    return rc;
}
