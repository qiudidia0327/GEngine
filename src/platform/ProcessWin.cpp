#include "platform/Process.h"

#ifdef _WIN32

#include <windows.h>
#include <psapi.h>
#include <shellapi.h>

#include <mutex>
#include <thread>
#include <unordered_map>

namespace ge::platform {

namespace {

std::wstring Utf8ToWide(const std::string& s) {
    if (s.empty()) return std::wstring();
    const int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
    if (n <= 0) return std::wstring();
    std::wstring w(static_cast<size_t>(n), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), &w[0], n);
    return w;
}

std::string WideToUtf8(const std::wstring& w) {
    if (w.empty()) return std::string();
    const int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), nullptr, 0,
                                      nullptr, nullptr);
    if (n <= 0) return std::string();
    std::string s(static_cast<size_t>(n), '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), &s[0], n, nullptr, nullptr);
    return s;
}

std::string LastErrorText(const char* what) {
    const DWORD err = GetLastError();
    wchar_t* buffer = nullptr;
    const DWORD len = FormatMessageW(
        FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS,
        nullptr, err, MAKELANGID(LANG_NEUTRAL, SUBLANG_DEFAULT), reinterpret_cast<LPWSTR>(&buffer), 0,
        nullptr);
    std::string message = what;
    message += " (";
    message += std::to_string(static_cast<unsigned long>(err));
    if (len > 0 && buffer != nullptr) {
        std::string text = WideToUtf8(std::wstring(buffer, len));
        while (!text.empty() && (text.back() == '\r' || text.back() == '\n' || text.back() == ' ')) {
            text.pop_back();
        }
        LocalFree(buffer);
        if (!text.empty()) message += ": " + text;
    }
    message += ")";
    return message;
}

// Quotes one argument following the Windows command-line parsing rules.
std::wstring QuoteArgument(const std::wstring& arg) {
    if (!arg.empty() && arg.find_first_of(L" \t\n\v\"") == std::wstring::npos) return arg;
    std::wstring out = L"\"";
    for (auto it = arg.begin();; ++it) {
        size_t backslashes = 0;
        while (it != arg.end() && *it == L'\\') {
            ++it;
            ++backslashes;
        }
        if (it == arg.end()) {
            out.append(backslashes * 2, L'\\');
            break;
        }
        if (*it == L'"') {
            out.append(backslashes * 2 + 1, L'\\');
            out += L'"';
        } else {
            out.append(backslashes, L'\\');
            out += *it;
        }
    }
    out += L'"';
    return out;
}

} // namespace

int CurrentProcessId() { return static_cast<int>(GetCurrentProcessId()); }

void ConvertCommandLineToUtf8(int& argc, char**& argv, std::vector<std::string>& storage,
                              std::vector<char*>& pointers) {
    int wideCount = 0;
    LPWSTR* wideArgs = CommandLineToArgvW(GetCommandLineW(), &wideCount);
    if (wideArgs == nullptr || wideCount <= 0) return;
    storage.clear();
    storage.reserve(static_cast<size_t>(wideCount));
    for (int i = 0; i < wideCount; ++i) {
        const int bytes = WideCharToMultiByte(CP_UTF8, 0, wideArgs[i], -1, nullptr, 0, nullptr,
                                              nullptr);
        if (bytes <= 0) {
            storage.emplace_back();
            continue;
        }
        std::string utf8(static_cast<size_t>(bytes), '\0');
        WideCharToMultiByte(CP_UTF8, 0, wideArgs[i], -1, utf8.data(), bytes, nullptr, nullptr);
        utf8.resize(static_cast<size_t>(bytes - 1));
        storage.push_back(std::move(utf8));
    }
    LocalFree(wideArgs);
    pointers.clear();
    pointers.reserve(storage.size() + 1);
    for (auto& s : storage) pointers.push_back(s.data());
    pointers.push_back(nullptr);
    argc = wideCount;
    argv = pointers.data();
}

double PeakMemoryMb() {
    PROCESS_MEMORY_COUNTERS pmc{};
    if (GetProcessMemoryInfo(GetCurrentProcess(), &pmc, sizeof(pmc))) {
        return static_cast<double>(pmc.PeakWorkingSetSize) / (1024.0 * 1024.0);
    }
    return 0.0;
}

ProcessResult RunProcessHidden(const std::string& executable, const std::vector<std::string>& args,
                               const std::string& workingDir, int timeoutMs, bool captureOutput,
                               bool containInJob) {
    ProcessResult result;
    if (executable.empty()) {
        result.error = "empty executable path";
        return result;
    }

    std::wstring commandLine = QuoteArgument(Utf8ToWide(executable));
    for (const auto& arg : args) {
        commandLine += L' ';
        commandLine += QuoteArgument(Utf8ToWide(arg));
    }
    std::vector<wchar_t> cmdBuffer(commandLine.begin(), commandLine.end());
    cmdBuffer.push_back(L'\0');
    const std::wstring workingDirW = Utf8ToWide(workingDir);

    HANDLE readPipe = nullptr;
    HANDLE writePipe = nullptr;
    if (captureOutput) {
        SECURITY_ATTRIBUTES sa{};
        sa.nLength = sizeof(sa);
        sa.bInheritHandle = TRUE;
        if (!CreatePipe(&readPipe, &writePipe, &sa, 0)) {
            result.error = LastErrorText("CreatePipe failed");
            return result;
        }
        SetHandleInformation(readPipe, HANDLE_FLAG_INHERIT, 0);
    }

    STARTUPINFOW si{};
    si.cb = sizeof(si);
    if (captureOutput) {
        si.dwFlags |= STARTF_USESTDHANDLES;
        si.hStdOutput = writePipe;
        si.hStdError = writePipe;
        si.hStdInput = GetStdHandle(STD_INPUT_HANDLE);
    }

    PROCESS_INFORMATION pi{};
    const DWORD flags = CREATE_NO_WINDOW | CREATE_SUSPENDED | IDLE_PRIORITY_CLASS;
    const BOOL created = CreateProcessW(nullptr, cmdBuffer.data(), nullptr, nullptr,
                                        captureOutput ? TRUE : FALSE, flags, nullptr,
                                        workingDirW.empty() ? nullptr : workingDirW.c_str(), &si, &pi);
    if (captureOutput) {
        // Parent no longer needs the write end: readers see EOF when the child exits.
        CloseHandle(writePipe);
        writePipe = nullptr;
    }
    if (!created) {
        result.error = LastErrorText("CreateProcess failed");
        if (readPipe != nullptr) CloseHandle(readPipe);
        return result;
    }
    result.launched = true;

    // Job Object: kill-on-close, 1GB memory, 120s CPU per job. Skipped for launchers that
    // deliberately spawn detached background services (children inherit the job and would
    // otherwise be killed the moment the short-lived helper exits and the handle closes).
    HANDLE job = containInJob ? CreateJobObjectW(nullptr, nullptr) : nullptr;
    if (job != nullptr) {
        JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits{};
        limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE |
                                                  JOB_OBJECT_LIMIT_JOB_MEMORY |
                                                  JOB_OBJECT_LIMIT_JOB_TIME;
        limits.BasicLimitInformation.PerJobUserTimeLimit.QuadPart = 120LL * 10000000LL; // 120 seconds (100ns units)
        limits.JobMemoryLimit = 1024ull * 1024ull * 1024ull;      // 1 GiB
        SetInformationJobObject(job, JobObjectExtendedLimitInformation, &limits, sizeof(limits));
        AssignProcessToJobObject(job, pi.hProcess);
    }

    std::thread reader;
    std::string captured;
    if (captureOutput && readPipe != nullptr) {
        reader = std::thread([readPipe, &captured]() {
            char buffer[4096];
            DWORD read = 0;
            while (ReadFile(readPipe, buffer, sizeof(buffer), &read, nullptr) && read > 0) {
                captured.append(buffer, read);
            }
        });
    }

    ResumeThread(pi.hThread);

    const int waitMs = timeoutMs > 0 ? timeoutMs : 30000;
    const DWORD wait = WaitForSingleObject(pi.hProcess, static_cast<DWORD>(waitMs));
    if (wait == WAIT_TIMEOUT) {
        result.timedOut = true;
        if (job != nullptr) TerminateJobObject(job, 124);
        else TerminateProcess(pi.hProcess, 124);
        WaitForSingleObject(pi.hProcess, 2000);
    }
    DWORD exitCode = 0;
    if (GetExitCodeProcess(pi.hProcess, &exitCode) != FALSE) {
        result.exitCode = static_cast<int>(exitCode);
        result.exited = !result.timedOut;
    }

    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    if (job != nullptr) CloseHandle(job);
    if (reader.joinable()) reader.join();
    if (readPipe != nullptr) CloseHandle(readPipe);
    if (result.timedOut) result.exitCode = 124;
    result.output = std::move(captured);
    return result;
}

// ---- Visible child process (separate game window) ----

namespace {

struct VisibleProcessEntry {
    HANDLE process = nullptr;
    HANDLE job = nullptr;
};

std::mutex g_visibleProcessMutex;
std::unordered_map<VisibleProcessHandle, VisibleProcessEntry> g_visibleProcesses;
VisibleProcessHandle g_nextVisibleProcessHandle = 1;

} // namespace

VisibleProcessHandle LaunchVisibleProcess(const std::string& executable,
                                          const std::vector<std::string>& args,
                                          const std::string& workingDir, std::string* error) {
    auto fail = [&](const std::string& message) -> VisibleProcessHandle {
        if (error != nullptr) *error = message;
        return 0;
    };
    if (executable.empty()) return fail("empty executable path");

    std::wstring commandLine = QuoteArgument(Utf8ToWide(executable));
    for (const auto& arg : args) {
        commandLine += L' ';
        commandLine += QuoteArgument(Utf8ToWide(arg));
    }
    std::vector<wchar_t> cmdBuffer(commandLine.begin(), commandLine.end());
    cmdBuffer.push_back(L'\0');
    const std::wstring workingDirW = Utf8ToWide(workingDir);

    STARTUPINFOW si{};
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi{};
    // Visible game window: normal priority, no CREATE_NO_WINDOW, no IDLE_PRIORITY_CLASS.
    const BOOL created = CreateProcessW(nullptr, cmdBuffer.data(), nullptr, nullptr, FALSE,
                                        CREATE_SUSPENDED, nullptr,
                                        workingDirW.empty() ? nullptr : workingDirW.c_str(), &si,
                                        &pi);
    if (!created) return fail(LastErrorText("CreateProcess failed"));

    // Kill-on-close job: closing the handle (Stop / editor exit) also kills the game window.
    HANDLE job = CreateJobObjectW(nullptr, nullptr);
    if (job != nullptr) {
        JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits{};
        limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
        SetInformationJobObject(job, JobObjectExtendedLimitInformation, &limits, sizeof(limits));
        AssignProcessToJobObject(job, pi.hProcess);
    }
    ResumeThread(pi.hThread);
    CloseHandle(pi.hThread);

    std::lock_guard<std::mutex> lock(g_visibleProcessMutex);
    const VisibleProcessHandle handle = g_nextVisibleProcessHandle++;
    VisibleProcessEntry entry;
    entry.process = pi.hProcess;
    entry.job = job;
    g_visibleProcesses[handle] = entry;
    return handle;
}

bool IsVisibleProcessRunning(VisibleProcessHandle handle) {
    if (handle == 0) return false;
    std::lock_guard<std::mutex> lock(g_visibleProcessMutex);
    auto it = g_visibleProcesses.find(handle);
    if (it == g_visibleProcesses.end() || it->second.process == nullptr) return false;
    return WaitForSingleObject(it->second.process, 0) == WAIT_TIMEOUT;
}

void TerminateVisibleProcess(VisibleProcessHandle handle) {
    if (handle == 0) return;
    HANDLE process = nullptr;
    HANDLE job = nullptr;
    {
        std::lock_guard<std::mutex> lock(g_visibleProcessMutex);
        auto it = g_visibleProcesses.find(handle);
        if (it == g_visibleProcesses.end()) return;
        process = it->second.process;
        job = it->second.job;
        g_visibleProcesses.erase(it);
    }
    if (job != nullptr) {
        TerminateJobObject(job, 0);
    } else if (process != nullptr) {
        TerminateProcess(process, 0);
    }
    if (process != nullptr) {
        WaitForSingleObject(process, 2000);
        CloseHandle(process);
    }
    if (job != nullptr) CloseHandle(job);
}

} // namespace ge::platform

#else

namespace ge::platform {

int CurrentProcessId() { return 0; }
double PeakMemoryMb() { return 0.0; }

ProcessResult RunProcessHidden(const std::string&, const std::vector<std::string>&,
                               const std::string&, int, bool) {
    ProcessResult result;
    result.error = "RunProcessHidden is not implemented on this platform (reserved)";
    return result;
}

VisibleProcessHandle LaunchVisibleProcess(const std::string&, const std::vector<std::string>&,
                                          const std::string&, std::string* error) {
    if (error != nullptr) *error = "LaunchVisibleProcess is not implemented on this platform (reserved)";
    return 0;
}
bool IsVisibleProcessRunning(VisibleProcessHandle) { return false; }
void TerminateVisibleProcess(VisibleProcessHandle) {}

} // namespace ge::platform

#endif
