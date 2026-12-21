#pragma once

// GEngine-CLI core: argument parsing, repo-root discovery, command dispatch and
// pure logic helpers. CliCore.cpp is compiled into ge_build so that
// tests/unit/TestCli.cpp (linked into GEEditor) can call it directly, while the
// GEngine-CLI executable links the same object code.

#include "cli/CliProcess.h"
#include "nlohmann/json.hpp"

#include <functional>
#include <iosfwd>
#include <map>
#include <string>
#include <vector>

namespace ge::cli {

// ---------------------------------------------------------------------------
// Argument parsing
// ---------------------------------------------------------------------------

struct ParsedArgs {
    bool ok = true;
    std::string error;
    std::string command;                       // first non-flag token ("" => no command)
    std::vector<std::string> positional;      // tokens after the command
    std::map<std::string, std::string> options; // "--key" -> value ("1" for booleans)
    std::vector<std::string> extra;            // tokens after "--"
    bool json = false;
    bool help = false;
    bool version = false;

    bool flag(const std::string& key) const;
    std::string opt(const std::string& key, const std::string& fallback = "") const;
};

ParsedArgs ParseArgs(int argc, char** argv);
ParsedArgs ParseArgs(const std::vector<std::string>& argv);

// ---------------------------------------------------------------------------
// Path / environment helpers
// ---------------------------------------------------------------------------

std::string ExeDir(const std::string& exePath);

// GE_ENGINE_ROOT > exe path walk-up (build_agent/bin -> repo root) > cwd walk-up.
std::string LocateRepoRoot(const std::string& exePath, const std::string& envRoot,
                           const std::string& cwd);

bool LooksLikeRepoRoot(const std::string& dir);

std::vector<std::string> ListTemplates(const std::string& root);

// Searches exeDir, exeDir/.., <root>/build_agent/bin, <root>/build/bin, <root>/dist.
std::string FindEngineExe(const std::string& root, const std::string& exeDir,
                          const std::string& exeName);

std::string FindPython();

// ---------------------------------------------------------------------------
// Trace aggregation
// ---------------------------------------------------------------------------

struct TraceHotspot {
    std::string name;
    std::string file;
    std::string line;
    long long totalUs = 0;
    long long count = 0;
    long long maxUs = 0;
};

struct TraceThread {
    std::string tid;
    std::string name;
    long long events = 0;
    long long totalUs = 0;
};

struct TraceAggregate {
    bool ok = false;
    std::string error;
    std::string file;
    long long eventCount = 0;
    long long spanUs = 0;
    std::vector<TraceThread> threads;
    std::vector<TraceHotspot> top;

    nlohmann::json ToJson() const;
};

TraceAggregate AggregateTraceJson(const nlohmann::json& doc, int topN, bool includeThreads);
TraceAggregate LoadTraceFile(const std::string& path, int topN, bool includeThreads);

// ---------------------------------------------------------------------------
// Command-line builders (pure; unit tested)
// ---------------------------------------------------------------------------

std::vector<std::string> BuildRunArgs(const ParsedArgs& args);
std::vector<std::string> BuildTestArgs(const ParsedArgs& args);
std::vector<std::string> BuildExportArgs(const ParsedArgs& args);
std::vector<std::string> BuildLuaArgs(const ParsedArgs& args);
std::vector<std::string> BuildMcpStatusArgs(const ParsedArgs& args);
std::vector<std::string> BuildMcpInstallArgs(const ParsedArgs& args, const std::string& root,
                                             const std::string& scriptPath);
std::vector<std::string> BuildMcpStartArgs(const ParsedArgs& args, const std::string& scriptPath);
std::vector<std::string> BuildMcpStopArgs(const std::string& scriptPath);
std::vector<std::string> BuildMcpListClientsArgs(const std::string& scriptPath);

// ---------------------------------------------------------------------------
// Doctor
// ---------------------------------------------------------------------------

struct DoctorCheck {
    std::string name;
    std::string status; // "OK" | "WARN" | "FAIL"
    std::string detail;
};

struct DoctorReport {
    std::vector<DoctorCheck> checks;
    bool hasFail = false;
    int okCount = 0;
    int warnCount = 0;
    int failCount = 0;
    nlohmann::json ToJson() const;
};

DoctorReport RunDoctor(const std::string& root, const std::string& exeDir,
                       const std::string& cwd,
                       const std::function<ProcessResult(const std::vector<std::string>&,
                                                         const std::string&, int,
                                                         const std::function<void(const std::string&)>&)>& runner);

// ---------------------------------------------------------------------------
// Project init
// ---------------------------------------------------------------------------

struct InitResult {
    bool ok = false;
    std::string error;
    std::string target;
    std::string templateName;
};

InitResult InitProject(const std::string& root, const std::string& targetDir,
                        const std::string& templateName, bool force);

// ---------------------------------------------------------------------------
// Context / dispatch
// ---------------------------------------------------------------------------

struct CliContext {
    std::string exePath;
    std::string exeDir;
    std::string cwd;
    std::string repoRoot;
    std::function<ProcessResult(const std::vector<std::string>&, const std::string&, int,
                                 const std::function<void(const std::string&)>&)> runner;
    std::ostream* out = nullptr;
    std::ostream* err = nullptr;
    int timeoutMs = 600000;
};

int Dispatch(const ParsedArgs& args, CliContext& ctx);
int CliMain(int argc, char** argv);

// Individual command entry points (also callable from tests).
int CmdVersion(const ParsedArgs& args, CliContext& ctx);
int CmdHelp(const ParsedArgs& args, CliContext& ctx);
int CmdDoctor(const ParsedArgs& args, CliContext& ctx);
int CmdInit(const ParsedArgs& args, CliContext& ctx);
int CmdTemplate(const ParsedArgs& args, CliContext& ctx);
int CmdRun(const ParsedArgs& args, CliContext& ctx);
int CmdTest(const ParsedArgs& args, CliContext& ctx);
int CmdExport(const ParsedArgs& args, CliContext& ctx);
int CmdLua(const ParsedArgs& args, CliContext& ctx);
int CmdImport(const ParsedArgs& args, CliContext& ctx);
int CmdMcp(const ParsedArgs& args, CliContext& ctx);
int CmdTrace(const ParsedArgs& args, CliContext& ctx);

// Full help text (command may be empty for the general help).
std::string HelpText(const std::string& command);

} // namespace ge::cli
