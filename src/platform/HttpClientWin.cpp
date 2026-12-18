#include "platform/HttpClient.h"

#ifdef _WIN32

#include <windows.h>
#include <winhttp.h>

#include <algorithm>
#include <chrono>
#include <cstring>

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

std::string LastErrorMessage(DWORD err) {
    wchar_t* buffer = nullptr;
    const DWORD len = FormatMessageW(
        FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS,
        nullptr, err, MAKELANGID(LANG_NEUTRAL, SUBLANG_DEFAULT), reinterpret_cast<LPWSTR>(&buffer), 0,
        nullptr);
    std::string msg;
    if (len > 0 && buffer != nullptr) {
        msg = WideToUtf8(std::wstring(buffer, len));
        while (!msg.empty() && (msg.back() == '\r' || msg.back() == '\n' || msg.back() == ' ')) {
            msg.pop_back();
        }
        LocalFree(buffer);
    }
    if (msg.empty()) msg = "WinHTTP error " + std::to_string(static_cast<unsigned long>(err));
    return msg;
}

struct InternetHandle {
    HINTERNET handle = nullptr;
    InternetHandle() = default;
    explicit InternetHandle(HINTERNET h) : handle(h) {}
    ~InternetHandle() {
        if (handle != nullptr) WinHttpCloseHandle(handle);
    }
    InternetHandle(const InternetHandle&) = delete;
    InternetHandle& operator=(const InternetHandle&) = delete;
    HINTERNET Get() const { return handle; }
};

bool IsLoopbackHost(const std::wstring& host) {
    std::wstring lower = host;
    std::transform(lower.begin(), lower.end(), lower.begin(),
                   [](wchar_t c) { return static_cast<wchar_t>(towlower(c)); });
    return lower == L"127.0.0.1" || lower == L"localhost" || lower == L"::1";
}

} // namespace

bool HttpAvailable() { return true; }
const char* HttpBackendName() { return "winhttp"; }

HttpResponse HttpSend(const HttpRequest& request, std::atomic<bool>* cancel,
                      const HttpChunkCallback& onChunk) {
    HttpResponse response;
    const auto fail = [&response](const std::string& message) -> HttpResponse& {
        response.ok = false;
        response.error = message;
        return response;
    };
    if (cancel != nullptr && cancel->load()) {
        response.cancelled = true;
        return fail("cancelled");
    }
    if (request.url.empty()) return fail("empty URL");

    const std::wstring urlW = Utf8ToWide(request.url);
    URL_COMPONENTS parts{};
    parts.dwStructSize = sizeof(parts);
    wchar_t host[512] = {0};
    wchar_t urlPath[4096] = {0};
    wchar_t extraInfo[2048] = {0};
    parts.lpszHostName = host;
    parts.dwHostNameLength = static_cast<DWORD>(std::size(host));
    parts.lpszUrlPath = urlPath;
    parts.dwUrlPathLength = static_cast<DWORD>(std::size(urlPath));
    parts.lpszExtraInfo = extraInfo;
    parts.dwExtraInfoLength = static_cast<DWORD>(std::size(extraInfo));
    if (WinHttpCrackUrl(urlW.c_str(), 0, 0, &parts) == FALSE) {
        return fail("invalid URL: " + LastErrorMessage(GetLastError()));
    }
    if (parts.nScheme != INTERNET_SCHEME_HTTP && parts.nScheme != INTERNET_SCHEME_HTTPS) {
        return fail("unsupported URL scheme (http/https only)");
    }
    std::wstring path = urlPath;
    if (parts.dwExtraInfoLength > 0) path += extraInfo;

    const DWORD accessType = IsLoopbackHost(host) ? WINHTTP_ACCESS_TYPE_NO_PROXY
                                                  : WINHTTP_ACCESS_TYPE_DEFAULT_PROXY;
    InternetHandle session(WinHttpOpen(L"GEngine/0.1", accessType, WINHTTP_NO_PROXY_NAME,
                                       WINHTTP_NO_PROXY_BYPASS, 0));
    if (session.handle == nullptr) return fail(LastErrorMessage(GetLastError()));

    const int connectTimeout = request.connectTimeoutMs > 0 ? request.connectTimeoutMs : 10000;
    const int sendTimeout = request.sendTimeoutMs > 0 ? request.sendTimeoutMs : 30000;
    const int receiveTimeout = request.receiveTimeoutMs > 0 ? request.receiveTimeoutMs : 30000;
    WinHttpSetTimeouts(session.handle, connectTimeout, connectTimeout, sendTimeout, receiveTimeout);

    InternetHandle connection(WinHttpConnect(session.handle, host, parts.nPort, 0));
    if (connection.handle == nullptr) return fail(LastErrorMessage(GetLastError()));

    const std::wstring methodW = Utf8ToWide(request.method.empty() ? "GET" : request.method);
    const DWORD flags = parts.nScheme == INTERNET_SCHEME_HTTPS ? WINHTTP_FLAG_SECURE : 0;
    InternetHandle requestHandle(WinHttpOpenRequest(connection.handle, methodW.c_str(), path.c_str(),
                                                    nullptr, WINHTTP_NO_REFERER,
                                                    WINHTTP_DEFAULT_ACCEPT_TYPES, flags));
    if (requestHandle.handle == nullptr) return fail(LastErrorMessage(GetLastError()));

    std::wstring headerBlock;
    for (const auto& kv : request.headers) {
        headerBlock += Utf8ToWide(kv.first + ": " + kv.second + "\r\n");
    }
    const wchar_t* headersPtr = headerBlock.empty() ? WINHTTP_NO_ADDITIONAL_HEADERS : headerBlock.c_str();

    if (cancel != nullptr && cancel->load()) {
        response.cancelled = true;
        return fail("cancelled");
    }
    LPVOID bodyPtr = request.body.empty() ? nullptr : const_cast<char*>(request.body.data());
    const DWORD bodySize = static_cast<DWORD>(request.body.size());
    if (WinHttpSendRequest(requestHandle.handle, headersPtr, static_cast<DWORD>(-1L), bodyPtr, bodySize,
                           bodySize, 0) == FALSE) {
        if (cancel != nullptr && cancel->load()) {
            response.cancelled = true;
            return fail("cancelled");
        }
        return fail(LastErrorMessage(GetLastError()));
    }
    if (WinHttpReceiveResponse(requestHandle.handle, nullptr) == FALSE) {
        if (cancel != nullptr && cancel->load()) {
            response.cancelled = true;
            return fail("cancelled");
        }
        return fail(LastErrorMessage(GetLastError()));
    }

    DWORD status = 0;
    DWORD statusSize = sizeof(status);
    if (WinHttpQueryHeaders(requestHandle.handle,
                            WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                            WINHTTP_HEADER_NAME_BY_INDEX, &status, &statusSize,
                            WINHTTP_NO_HEADER_INDEX) != FALSE) {
        response.status = static_cast<long>(status);
    }

    const auto start = std::chrono::steady_clock::now();
    const int totalTimeout = request.totalTimeoutMs > 0 ? request.totalTimeoutMs : 120000;
    bool transportOk = true;
    bool done = false;
    while (!done) {
        if (cancel != nullptr && cancel->load()) {
            response.cancelled = true;
            response.error = "cancelled";
            transportOk = false;
            break;
        }
        const auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
                                 std::chrono::steady_clock::now() - start)
                                 .count();
        if (elapsed > totalTimeout) {
            response.error = "request timed out";
            transportOk = false;
            break;
        }
        DWORD available = 0;
        if (WinHttpQueryDataAvailable(requestHandle.handle, &available) == FALSE) {
            if (cancel != nullptr && cancel->load()) {
                response.cancelled = true;
                response.error = "cancelled";
            } else {
                response.error = LastErrorMessage(GetLastError());
            }
            transportOk = false;
            break;
        }
        if (available == 0) {
            done = true;
            break;
        }
        char buffer[8192];
        while (available > 0) {
            const DWORD toRead =
                available > sizeof(buffer) ? static_cast<DWORD>(sizeof(buffer)) : available;
            DWORD read = 0;
            if (WinHttpReadData(requestHandle.handle, buffer, toRead, &read) == FALSE) {
                if (cancel != nullptr && cancel->load()) {
                    response.cancelled = true;
                    response.error = "cancelled";
                } else {
                    response.error = LastErrorMessage(GetLastError());
                }
                transportOk = false;
                done = true;
                break;
            }
            if (read == 0) {
                done = true;
                break;
            }
            response.body.append(buffer, read);
            if (onChunk) onChunk(buffer, read);
            available -= read;
        }
    }
    response.ok = transportOk;
    return response;
}

} // namespace ge::platform

#else // !_WIN32

namespace ge::platform {

bool HttpAvailable() { return false; }
const char* HttpBackendName() { return "stub"; }

HttpResponse HttpSend(const HttpRequest&, std::atomic<bool>*, const HttpChunkCallback&) {
    HttpResponse response;
    response.error = "HTTP backend not available on this platform";
    return response;
}

} // namespace ge::platform

#endif
