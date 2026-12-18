#pragma once

#include <string>

namespace ge::paths {

// Initialize path roots. Call once at startup before any other path query.
// executablePath: argv[0] (may be relative); projectDir: optional --project argument.
void Initialize(const std::string& executablePath, const std::string& projectDir = "");

// Directory containing the running executable.
const std::string& ExecutableDir();

// Engine repository / install root (contains assets/, templates/, docs/, CMakeLists.txt).
const std::string& EngineRoot();

// Current project root (equals EngineRoot unless --project was provided).
const std::string& ProjectRoot();
void SetProjectRoot(const std::string& dir);

// Common directories (absolute, forward slashes).
std::string LogsDir();      // <root>/logs
std::string AssetsDir();    // <root>/assets
std::string TemplatesDir(); // <root>/templates
std::string DocsDir();      // <root>/docs
std::string BuildTmpDir();  // build_agent/_tmp or <logs>/tmp for temp files

// Ensures the directory exists and returns it.
std::string EnsureDir(const std::string& dir);

} // namespace ge::paths
