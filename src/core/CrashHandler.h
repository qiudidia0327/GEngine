#pragma once

#include <string>

namespace ge {

// Platform-agnostic crash handling facade.
// Windows implementation lives in platform/CrashHandlerWin.cpp (SEH + MiniDumpWriteDump).
class CrashHandler {
public:
    struct Options {
        std::string logDir;      // directory for crash dumps / logs (e.g. <root>/logs)
        bool headless = true;    // headless/agent: never show dialogs, just write artifacts and exit
        bool enabled = true;
    };

    // Installs the unhandled-exception filter. Returns true on success.
    static bool Install(const Options& options);
    static void Uninstall();
    static bool IsInstalled();

    // Deliberately dereference null to verify crash handling (test fixture only).
    // Never returns.
    static void TriggerTestCrash();

    // Writes crash artifacts (minidump + tail log). Returns dmp path or empty on failure.
    // On Windows `exceptionPointers` is an EXCEPTION_POINTERS* (may be null).
    static std::string WriteCrashArtifacts(void* exceptionPointers, const char* reason);
};

} // namespace ge
