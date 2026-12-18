// Windows crash handling: SetUnhandledExceptionFilter + MiniDumpWriteDump.
// This is the only place (together with Window/Input/FileSystem platform helpers)
// that talks to Win32 directly for crash handling.
#include "core/CrashHandler.h"

#if defined(_WIN32)

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <dbghelp.h>

#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "log/Logger.h"
#include "platform/FileSystem.h"
#include "platform/Time.h"

namespace ge {

namespace {

std::string g_logDir;
bool g_headless = true;
bool g_installed = false;

std::string BuildStampPath(const char* prefix, const char* ext) {
    std::string ts = Time::NowFileStamp();
    std::string path = g_logDir;
    if (!path.empty() && path.back() != '/' && path.back() != '\\') path += "/";
    path += prefix;
    path += ts;
    path += ext;
    return path;
}

std::string ExceptionName(DWORD code) {
    switch (code) {
        case EXCEPTION_ACCESS_VIOLATION: return "EXCEPTION_ACCESS_VIOLATION";
        case EXCEPTION_ARRAY_BOUNDS_EXCEEDED: return "EXCEPTION_ARRAY_BOUNDS_EXCEEDED";
        case EXCEPTION_BREAKPOINT: return "EXCEPTION_BREAKPOINT";
        case EXCEPTION_DATATYPE_MISALIGNMENT: return "EXCEPTION_DATATYPE_MISALIGNMENT";
        case EXCEPTION_FLT_DIVIDE_BY_ZERO: return "EXCEPTION_FLT_DIVIDE_BY_ZERO";
        case EXCEPTION_ILLEGAL_INSTRUCTION: return "EXCEPTION_ILLEGAL_INSTRUCTION";
        case EXCEPTION_INT_DIVIDE_BY_ZERO: return "EXCEPTION_INT_DIVIDE_BY_ZERO";
        case EXCEPTION_PRIV_INSTRUCTION: return "EXCEPTION_PRIV_INSTRUCTION";
        case EXCEPTION_STACK_OVERFLOW: return "EXCEPTION_STACK_OVERFLOW";
        default: return "EXCEPTION_UNKNOWN";
    }
}

// Final crash log write: only raw Win32 file IO, no allocation-heavy code.
void WriteTailLog(const std::string& path, DWORD exceptionCode, void* address, const char* reason) {
    HANDLE h = CreateFileA(path.c_str(), GENERIC_WRITE, FILE_SHARE_READ, nullptr, CREATE_ALWAYS,
                           FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return;

    char header[512];
    const int n = std::snprintf(header, sizeof(header),
                                "=== GEngine crash log ===\r\n"
                                "time: %s\r\n"
                                "exception: 0x%08lX (%s)\r\n"
                                "address: %p\r\n"
                                "reason: %s\r\n"
                                "=== last log lines ===\r\n",
                                Time::NowLocalTimestamp(true).c_str(),
                                static_cast<unsigned long>(exceptionCode),
                                ExceptionName(exceptionCode).c_str(), address,
                                (reason != nullptr ? reason : "unhandled exception"));
    DWORD written = 0;
    if (n > 0) WriteFile(h, header, static_cast<DWORD>(n), &written, nullptr);

    static char tail[200 * 520];
    const size_t tailLen = log::CopyRecentLines(tail, sizeof(tail), 200);
    if (tailLen > 0) {
        WriteFile(h, tail, static_cast<DWORD>(tailLen), &written, nullptr);
    }
    CloseHandle(h);
}

LONG WINAPI UnhandledExceptionFilterImpl(EXCEPTION_POINTERS* exceptionPointers) {
    DWORD code = 0;
    void* address = nullptr;
    if (exceptionPointers != nullptr && exceptionPointers->ExceptionRecord != nullptr) {
        code = exceptionPointers->ExceptionRecord->ExceptionCode;
        address = exceptionPointers->ExceptionRecord->ExceptionAddress;
    }

    std::string dmpPath = BuildStampPath("crash_", ".dmp");
    std::string logPath = BuildStampPath("crash_", ".log");

    HANDLE hDump = CreateFileA(dmpPath.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
                               FILE_ATTRIBUTE_NORMAL, nullptr);
    if (hDump != INVALID_HANDLE_VALUE) {
        MINIDUMP_EXCEPTION_INFORMATION mei{};
        mei.ThreadId = GetCurrentThreadId();
        mei.ExceptionPointers = exceptionPointers;
        mei.ClientPointers = FALSE;
        MiniDumpWriteDump(GetCurrentProcess(), GetCurrentProcessId(), hDump,
                          static_cast<MINIDUMP_TYPE>(MiniDumpNormal |
                                                     MiniDumpWithIndirectlyReferencedMemory |
                                                     MiniDumpWithThreadInfo),
                          exceptionPointers != nullptr ? &mei : nullptr, nullptr, nullptr);
        CloseHandle(hDump);
    }
    WriteTailLog(logPath, code, address, "unhandled exception");

    if (!g_headless) {
        // GUI manual mode only. Headless/agent never reaches this branch.
        MessageBoxA(nullptr,
                    "GEngine crashed. A minidump and crash log were written to the logs directory.",
                    "GEngine Crash", MB_OK | MB_ICONERROR);
    }
    // Exit code mirrors the exception code (e.g. 0xC0000005).
    TerminateProcess(GetCurrentProcess(), code != 0 ? code : 0xC0000409u);
    return EXCEPTION_EXECUTE_HANDLER;
}

} // namespace

bool CrashHandler::Install(const Options& options) {
    if (!options.enabled) return false;
    g_logDir = options.logDir;
    g_headless = options.headless;
    if (!g_logDir.empty()) {
        fs::CreateDirectories(g_logDir);
    }
    SetUnhandledExceptionFilter(&UnhandledExceptionFilterImpl);
    g_installed = true;
    return true;
}

void CrashHandler::Uninstall() {
    if (g_installed) {
        SetUnhandledExceptionFilter(nullptr);
        g_installed = false;
    }
}

bool CrashHandler::IsInstalled() {
    return g_installed;
}

void CrashHandler::TriggerTestCrash() {
#if defined(_MSC_VER)
    __try {
        volatile int* p = nullptr;
        *p = 42;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
#else
    volatile int* p = nullptr;
    *p = 42;
#endif
    // If the filter didn't terminate (should not happen), hard abort.
    TerminateProcess(GetCurrentProcess(), 0xC0000005u);
}

std::string CrashHandler::WriteCrashArtifacts(void* exceptionPointers, const char* reason) {
    EXCEPTION_POINTERS* ep = static_cast<EXCEPTION_POINTERS*>(exceptionPointers);
    DWORD code = EXCEPTION_ACCESS_VIOLATION;
    void* address = nullptr;
    if (ep != nullptr && ep->ExceptionRecord != nullptr) {
        code = ep->ExceptionRecord->ExceptionCode;
        address = ep->ExceptionRecord->ExceptionAddress;
    }
    std::string dmpPath = BuildStampPath("crash_", ".dmp");
    std::string logPath = BuildStampPath("crash_", ".log");
    HANDLE hDump = CreateFileA(dmpPath.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
                               FILE_ATTRIBUTE_NORMAL, nullptr);
    if (hDump != INVALID_HANDLE_VALUE) {
        MINIDUMP_EXCEPTION_INFORMATION mei{};
        mei.ThreadId = GetCurrentThreadId();
        mei.ExceptionPointers = ep;
        mei.ClientPointers = FALSE;
        MiniDumpWriteDump(GetCurrentProcess(), GetCurrentProcessId(), hDump, MiniDumpNormal,
                          ep != nullptr ? &mei : nullptr, nullptr, nullptr);
        CloseHandle(hDump);
    }
    WriteTailLog(logPath, code, address, reason);
    return dmpPath;
}

} // namespace ge

#else // non-Windows stub

#include <cstdlib>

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
