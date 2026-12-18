#pragma once

#include <string>
#include <vector>

namespace ge::platform {

// Process id of the current process (platform abstraction; core never includes <windows.h>).
int CurrentProcessId();

// Peak working-set memory of the current process in MiB (0 when unavailable).
double PeakMemoryMb();

struct ProcessResult {
    bool launched = false;
    bool timedOut = false;
    bool exited = false;
    int exitCode = -1;
    std::string output; // combined stdout + stderr when captureOutput is true
    std::string error;
};

// Runs a child process hidden and at idle priority, inside a Job Object (kill-on-close,
// 1GB memory limit, 120s CPU limit) with a timeout that terminates the whole job tree.
// Windows: CreateProcessW (CREATE_NO_WINDOW + IDLE_PRIORITY_CLASS). Other platforms:
// reserved stub (not implemented).
ProcessResult RunProcessHidden(const std::string& executable, const std::vector<std::string>& args,
                               const std::string& workingDir, int timeoutMs,
                               bool captureOutput = true);

} // namespace ge::platform
