#pragma once

// GEngine-CLI: child-process runner + tiny network helpers.
// Owned by the GEngine-CLI module. The default runner is injectable so unit
// tests can verify command-line assembly without spawning real processes.

#include <functional>
#include <string>
#include <vector>

namespace ge::cli {

struct ProcessResult {
    bool launched = false;
    bool timedOut = false;
    int exitCode = -1;
    std::string output; // combined stdout + stderr
    std::string error;
};

// Runs a child process, merging stderr into stdout.
//  - args[0] is the executable (resolved through PATH when needed).
//  - onLine (optional) is invoked for every complete output line as it arrives.
//  - timeoutMs <= 0 means wait indefinitely.
ProcessResult RunProcess(const std::vector<std::string>& args,
                         const std::string& workDir,
                         int timeoutMs,
                         const std::function<void(const std::string&)>& onLine = nullptr);

// TCP connect check (used by `doctor` for the MCP HTTP port).
bool IsTcpPortOpen(const std::string& host, int port, int timeoutMs = 500);

// Minimal HTTP/1.0 GET; returns the response body (empty string on failure).
std::string HttpGet(const std::string& host, int port, const std::string& path,
                   int timeoutMs = 1000);

// Absolute path of the current executable (UTF-8 on Windows).
std::string CurrentExePath();

} // namespace ge::cli
