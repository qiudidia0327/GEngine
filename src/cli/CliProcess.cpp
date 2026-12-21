#include "cli/CliProcess.h"

#include <cstdio>
#include <cstring>
#include <sstream>

#if defined(_WIN32)
#  ifndef WIN32_LEAN_AND_MEAN
#    define WIN32_LEAN_AND_MEAN
#  endif
#  include <windows.h>
#  include <winsock2.h>
#  include <ws2tcpip.h>
#else
#  include <unistd.h>
#  include <sys/wait.h>
#  include <sys/socket.h>
#  include <netinet/in.h>
#  include <arpa/inet.h>
#  include <netdb.h>
#  include <fcntl.h>
#endif

namespace ge::cli {

#if defined(_WIN32)

namespace {

std::wstring Utf8ToWide(const std::string& s) {
    if (s.empty()) return std::wstring();
    int len = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()),
                                  nullptr, 0);
    if (len <= 0) return std::wstring();
    std::wstring w(static_cast<size_t>(len), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), w.data(), len);
    return w;
}

// CRT-compatible command-line quoting (backslashes before quotes are doubled).
std::wstring QuoteArg(const std::wstring& arg) {
    std::wstring out;
    out.reserve(arg.size() + 2);
    out.push_back(L'"');
    size_t backslashes = 0;
    for (wchar_t c : arg) {
        if (c == L'\\') {
            ++backslashes;
            out.push_back(c);
        } else if (c == L'"') {
            out.append(backslashes, L'\\');
            out.push_back(L'\\');
            out.push_back(c);
            backslashes = 0;
        } else {
            backslashes = 0;
            out.push_back(c);
        }
    }
    out.append(backslashes, L'\\');
    out.push_back(L'"');
    return out;
}

} // namespace

ProcessResult RunProcess(const std::vector<std::string>& args,
                         const std::string& workDir,
                         int timeoutMs,
                         const std::function<void(const std::string&)>& onLine) {
    ProcessResult result;
    if (args.empty() || args[0].empty()) {
        result.error = "empty executable";
        return result;
    }

    std::wstring commandLine = QuoteArg(Utf8ToWide(args[0]));
    for (size_t i = 1; i < args.size(); ++i) {
        commandLine.push_back(L' ');
        commandLine += QuoteArg(Utf8ToWide(args[i]));
    }
    std::vector<wchar_t> cmdBuffer(commandLine.begin(), commandLine.end());
    cmdBuffer.push_back(L'\0');

    SECURITY_ATTRIBUTES sa{};
    sa.nLength = sizeof(sa);
    sa.bInheritHandle = TRUE;
    HANDLE hRead = nullptr;
    HANDLE hWrite = nullptr;
    if (!CreatePipe(&hRead, &hWrite, &sa, 0)) {
        result.error = "CreatePipe failed";
        return result;
    }
    SetHandleInformation(hRead, HANDLE_FLAG_INHERIT, 0);

    STARTUPINFOW si{};
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESTDHANDLES;
    si.hStdInput = nullptr;
    si.hStdOutput = hWrite;
    si.hStdError = hWrite;

    PROCESS_INFORMATION pi{};
    const std::wstring workDirW = Utf8ToWide(workDir);
    const BOOL created = CreateProcessW(
        nullptr, cmdBuffer.data(), nullptr, nullptr, TRUE,
        CREATE_NO_WINDOW, nullptr,
        workDir.empty() ? nullptr : workDirW.c_str(), &si, &pi);
    if (!created) {
        result.error = "CreateProcess failed (error " + std::to_string(GetLastError()) + ")";
        CloseHandle(hRead);
        CloseHandle(hWrite);
        return result;
    }
    CloseHandle(hWrite); // parent only needs the read end

    std::string leftover;
    char buffer[4096];
    DWORD read = 0;
    while (ReadFile(hRead, buffer, sizeof(buffer), &read, nullptr) && read > 0) {
        result.output.append(buffer, read);
        if (onLine) {
            leftover.append(buffer, read);
            size_t nl = std::string::npos;
            while ((nl = leftover.find('\n')) != std::string::npos) {
                std::string line = leftover.substr(0, nl);
                if (!line.empty() && line.back() == '\r') line.pop_back();
                onLine(line);
                leftover.erase(0, nl + 1);
            }
        }
    }
    if (onLine && !leftover.empty()) onLine(leftover);

    DWORD wait = WaitForSingleObject(pi.hProcess, timeoutMs <= 0 ? INFINITE : static_cast<DWORD>(timeoutMs));
    if (wait == WAIT_TIMEOUT) {
        TerminateProcess(pi.hProcess, 1);
        WaitForSingleObject(pi.hProcess, 2000);
        result.timedOut = true;
    }
    DWORD exitCode = 0;
    if (GetExitCodeProcess(pi.hProcess, &exitCode)) result.exitCode = static_cast<int>(exitCode);
    result.launched = true;

    CloseHandle(hRead);
    CloseHandle(pi.hProcess);
    CloseHandle(pi.hThread);
    return result;
}

bool IsTcpPortOpen(const std::string& host, int port, int timeoutMs) {
    WSADATA wsa{};
    if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0) return false;

    bool open = false;
    SOCKET s = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (s != INVALID_SOCKET) {
        sockaddr_in addr{};
        addr.sin_family = AF_INET;
        addr.sin_port = htons(static_cast<u_short>(port));
        if (InetPtonA(AF_INET, host.c_str(), &addr.sin_addr) == 1) {
            DWORD timeout = static_cast<DWORD>(timeoutMs);
            setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, reinterpret_cast<const char*>(&timeout), sizeof(timeout));
            setsockopt(s, SOL_SOCKET, SO_SNDTIMEO, reinterpret_cast<const char*>(&timeout), sizeof(timeout));
            if (connect(s, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) == 0) open = true;
        }
        closesocket(s);
    }
    WSACleanup();
    return open;
}

std::string HttpGet(const std::string& host, int port, const std::string& path, int timeoutMs) {
    WSADATA wsa{};
    if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0) return "";

    std::string body;
    SOCKET s = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (s == INVALID_SOCKET) { WSACleanup(); return ""; }

    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_port = htons(static_cast<u_short>(port));
    if (InetPtonA(AF_INET, host.c_str(), &addr.sin_addr) != 1) {
        closesocket(s);
        WSACleanup();
        return "";
    }
    DWORD timeout = static_cast<DWORD>(timeoutMs);
    setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, reinterpret_cast<const char*>(&timeout), sizeof(timeout));
    setsockopt(s, SOL_SOCKET, SO_SNDTIMEO, reinterpret_cast<const char*>(&timeout), sizeof(timeout));
    if (connect(s, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) != 0) {
        closesocket(s);
        WSACleanup();
        return "";
    }

    const std::string request =
        "GET " + path + " HTTP/1.0\r\nHost: " + host + ":" + std::to_string(port) +
        "\r\nConnection: close\r\n\r\n";
    send(s, request.c_str(), static_cast<int>(request.size()), 0);

    char buffer[4096];
    int n = 0;
    while ((n = recv(s, buffer, sizeof(buffer), 0)) > 0) body.append(buffer, n);
    closesocket(s);
    WSACleanup();

    const size_t headerEnd = body.find("\r\n\r\n");
    if (headerEnd != std::string::npos) return body.substr(headerEnd + 4);
    return body;
}

std::string CurrentExePath() {
    wchar_t buffer[MAX_PATH];
    DWORD len = GetModuleFileNameW(nullptr, buffer, MAX_PATH);
    if (len == 0 || len >= MAX_PATH) return "";
    int bytes = WideCharToMultiByte(CP_UTF8, 0, buffer, static_cast<int>(len),
                                   nullptr, 0, nullptr, nullptr);
    if (bytes <= 0) return "";
    std::string out(static_cast<size_t>(bytes), '\0');
    WideCharToMultiByte(CP_UTF8, 0, buffer, static_cast<int>(len), out.data(), bytes, nullptr, nullptr);
    return out;
}

#else // ---------------- POSIX fallback (reserved; official target is Windows) ----------------

ProcessResult RunProcess(const std::vector<std::string>& args,
                         const std::string& workDir,
                         int timeoutMs,
                         const std::function<void(const std::string&)>& onLine) {
    (void)workDir; (void)timeoutMs; (void)onLine;
    ProcessResult r;
    r.error = "CliProcess: POSIX runner not implemented in this build";
    return r;
}

bool IsTcpPortOpen(const std::string& host, int port, int timeoutMs) {
    (void)host; (void)port; (void)timeoutMs;
    return false;
}

std::string HttpGet(const std::string& host, int port, const std::string& path, int timeoutMs) {
    (void)host; (void)port; (void)path; (void)timeoutMs;
    return "";
}

std::string CurrentExePath() {
    char buffer[4096];
    ssize_t n = ::readlink("/proc/self/exe", buffer, sizeof(buffer) - 1);
    if (n <= 0) return "";
    buffer[n] = '\0';
    return buffer;
}

#endif

} // namespace ge::cli
