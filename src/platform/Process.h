#pragma once

#include <string>
#include <vector>

namespace ge::platform {

// Process id of the current process (platform abstraction; core never includes <windows.h>).
int CurrentProcessId();

// Converts process argv to UTF-8 in-place. On Windows argv is ANSI/GBK while engine paths are
// UTF-8, so re-reads GetCommandLineW() and stores the converted strings/pointers in the vectors.
// No-op on POSIX platforms (argv is already UTF-8).
void ConvertCommandLineToUtf8(int& argc, char**& argv, std::vector<std::string>& storage,
                              std::vector<char*>& pointers);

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
// Set containInJob=false for launchers that intentionally start a detached background
// service (e.g. the MCP HTTP server) which must outlive the helper process.
// Windows: CreateProcessW (CREATE_NO_WINDOW + IDLE_PRIORITY_CLASS). Other platforms:
// reserved stub (not implemented).
ProcessResult RunProcessHidden(const std::string& executable, const std::vector<std::string>& args,
                               const std::string& workingDir, int timeoutMs,
                               bool captureOutput = true, bool containInJob = true);

// ---- Visible child process (separate game window, Godot-style "Play in new window") ----
// Launches a normally-prioritised child with its own OS window on the desktop (no hidden
// console, no idle priority). The child is placed in a Job Object with KILL_ON_JOB_CLOSE so
// it is terminated when the handle is released or the parent editor exits.
// Returns a non-zero handle on success; 0 on failure with *error filled in.
using VisibleProcessHandle = unsigned long long;

VisibleProcessHandle LaunchVisibleProcess(const std::string& executable,
                                          const std::vector<std::string>& args,
                                          const std::string& workingDir,
                                          std::string* error = nullptr);
// True while the process is still alive (handle 0 or unknown handle -> false).
bool IsVisibleProcessRunning(VisibleProcessHandle handle);
// Terminates the process tree if still running and releases the handle. Safe on 0 / stale handles.
void TerminateVisibleProcess(VisibleProcessHandle handle);

} // namespace ge::platform
