// Non-Windows stub for crash handling (Linux build reservation).
// Windows implementation lives in CrashHandlerWin.cpp.
#include "core/CrashHandler.h"

#if !defined(_WIN32)

#include <cstdlib>
#include <string>

namespace ge {

namespace {
bool g_installed = false;
}

bool CrashHandler::Install(const Options&) {
    g_installed = true;
    return true;
}

void CrashHandler::Uninstall() { g_installed = false; }

bool CrashHandler::IsInstalled() { return g_installed; }

void CrashHandler::TriggerTestCrash() { std::abort(); }

std::string CrashHandler::WriteCrashArtifacts(void*, const char*) { return std::string(); }

} // namespace ge

#endif
