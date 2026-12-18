#include "GE_Test.h"

#include "platform/FileSystem.h"
#include "platform/Paths.h"

#include <string>
#include <vector>

using namespace ge;

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

namespace {

std::wstring CurrentExePath() {
    wchar_t buf[MAX_PATH * 2];
    const DWORD n = GetModuleFileNameW(nullptr, buf, static_cast<DWORD>(sizeof(buf) / sizeof(buf[0])));
    return std::wstring(buf, n);
}

bool RunHiddenChild(const std::wstring& args, DWORD& exitCode, DWORD timeoutMs = 20000) {
    std::wstring cmd = L"\"" + CurrentExePath() + L"\" " + args;
    STARTUPINFOW si{};
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi{};
    // CREATE_NO_WINDOW: never shows a console window; child is headless anyway.
    if (!CreateProcessW(nullptr, &cmd[0], nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr,
                        &si, &pi)) {
        return false;
    }
    const DWORD wait = WaitForSingleObject(pi.hProcess, timeoutMs);
    DWORD code = 0;
    if (wait == WAIT_OBJECT_0) {
        GetExitCodeProcess(pi.hProcess, &code);
    } else {
        TerminateProcess(pi.hProcess, 124);
        code = 124;
    }
    exitCode = code;
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return wait == WAIT_OBJECT_0;
}

} // namespace

// 2.1: Deliberate null-deref in a hidden child process must produce crash_*.dmp + crash_*.log
// and exit with the exception code (0xC0000005 = EXCEPTION_ACCESS_VIOLATION).
GE_TEST_T(integration, crash_handler_minidump_pipeline, 30) {
    const std::string logsDir = paths::LogsDir();
    fs::CreateDirectories(logsDir);

    // Collect pre-existing crash artifacts so we only check newly created ones.
    auto crashFiles = [&]() {
        std::vector<std::string> out;
        for (const auto& f : fs::ListDirectory(logsDir, false)) {
            const std::string name = fs::FileName(f);
            if (name.rfind("crash_", 0) == 0) out.push_back(f);
        }
        return out;
    };
    const auto before = crashFiles();

    DWORD exitCode = 0;
    const bool waited = RunHiddenChild(L"--headless --crash-test", exitCode);
    GE_CHECK_MSG(waited, "crash child did not exit in time");

    const auto after = crashFiles();
    std::vector<std::string> created;
    for (const auto& f : after) {
        bool existed = false;
        for (const auto& b : before) {
            if (b == f) {
                existed = true;
                break;
            }
        }
        if (!existed) created.push_back(f);
    }

    std::string dmpFile;
    std::string logFile;
    for (const auto& f : created) {
        if (fs::Extension(f) == ".dmp") dmpFile = f;
        if (fs::Extension(f) == ".log") logFile = f;
    }

    GE_CHECK_MSG(!dmpFile.empty(), "no crash_*.dmp was created");
    GE_CHECK_MSG(!logFile.empty(), "no crash_*.log was created");
    GE_CHECK_GT(fs::FileSize(dmpFile), static_cast<uint64_t>(1024));

    std::string crashLog;
    GE_CHECK(fs::ReadTextFile(logFile, crashLog));
    GE_CHECK(crashLog.find("GEngine crash log") != std::string::npos);
    GE_CHECK(crashLog.find("EXCEPTION_ACCESS_VIOLATION") != std::string::npos);
    GE_CHECK(crashLog.find("about to crash, line 5") != std::string::npos);

    // Exit code mirrors the exception code on Windows.
    GE_CHECK_EQ(static_cast<unsigned long>(exitCode), static_cast<unsigned long>(0xC0000005u));

    // Cleanup generated artifacts (keep repository logs tidy).
    fs::RemoveFile(dmpFile);
    fs::RemoveFile(logFile);
}

#else

GE_TEST(integration, crash_handler_minidump_pipeline) {
    // Non-Windows reservation: crash artifacts not implemented yet.
    GE_CHECK(true);
}

#endif
