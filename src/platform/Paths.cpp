#include "platform/Paths.h"

#include "platform/FileSystem.h"

#include <filesystem>

namespace ge::paths {

namespace {
std::string g_exeDir;
std::string g_engineRoot;
std::string g_projectRoot;
bool g_initialized = false;

bool LooksLikeEngineRoot(const std::string& dir) {
    return fs::Exists(fs::JoinPath(dir, "CMakeLists.txt")) &&
           (fs::Exists(fs::JoinPath(dir, "ROADMAP.md")) || fs::Exists(fs::JoinPath(dir, "assets")) ||
            fs::Exists(fs::JoinPath(dir, "cmake")));
}
} // namespace

void Initialize(const std::string& executablePath, const std::string& projectDir) {
    std::string absExe = fs::Absolute(executablePath.empty() ? fs::CurrentWorkingDir() : executablePath);
    g_exeDir = fs::ParentPath(absExe);

    // Walk up from the executable directory looking for the engine root marker.
    std::string dir = g_exeDir;
    g_engineRoot.clear();
    for (int i = 0; i < 8; ++i) {
        if (!dir.empty() && LooksLikeEngineRoot(dir)) {
            g_engineRoot = dir;
            break;
        }
        const std::string parent = fs::ParentPath(dir);
        if (parent.empty() || parent == dir) break;
        dir = parent;
    }
    if (g_engineRoot.empty()) {
        // Fallback: current working directory (then its parent).
        std::string cwd = fs::Normalize(fs::Absolute(fs::CurrentWorkingDir()));
        if (LooksLikeEngineRoot(cwd)) {
            g_engineRoot = cwd;
        } else {
            const std::string parent = fs::ParentPath(cwd);
            g_engineRoot = (!parent.empty() && LooksLikeEngineRoot(parent)) ? parent : cwd;
        }
    }
    g_projectRoot = projectDir.empty() ? g_engineRoot : fs::Normalize(fs::Absolute(projectDir));
    g_initialized = true;
}

const std::string& ExecutableDir() {
    if (!g_initialized) Initialize(".");
    return g_exeDir;
}

const std::string& EngineRoot() {
    if (!g_initialized) Initialize(".");
    return g_engineRoot;
}

const std::string& ProjectRoot() {
    if (!g_initialized) Initialize(".");
    return g_projectRoot;
}

void SetProjectRoot(const std::string& dir) {
    g_projectRoot = fs::Normalize(fs::Absolute(dir));
}

std::string LogsDir() { return fs::JoinPath(EngineRoot(), "logs"); }
std::string AssetsDir() { return fs::JoinPath(EngineRoot(), "assets"); }
std::string TemplatesDir() { return fs::JoinPath(EngineRoot(), "templates"); }
std::string DocsDir() { return fs::JoinPath(EngineRoot(), "docs"); }

std::string BuildTmpDir() {
    const std::string dir = fs::JoinPath(EngineRoot(), "build_agent/_tmp");
    fs::CreateDirectories(dir);
    return dir;
}

std::string EnsureDir(const std::string& dir) {
    fs::CreateDirectories(dir);
    return dir;
}

} // namespace ge::paths
