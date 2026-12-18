#pragma once

#include <atomic>
#include <cstddef>
#include <functional>
#include <map>
#include <string>

namespace ge::platform {

// Platform-independent synchronous HTTP(S) client used by AI providers.
// Windows implementation uses WinHTTP (platform/HttpClientWin.cpp); other platforms are
// reserved stubs (platform/HttpClientPosix.cpp). Calls are blocking: AI code always invokes
// them from its own worker threads, never from the editor main thread.

struct HttpRequest {
    std::string method = "GET";
    std::string url;
    std::map<std::string, std::string> headers;
    std::string body;
    int connectTimeoutMs = 10000;
    int sendTimeoutMs = 30000;
    int receiveTimeoutMs = 30000;
    int totalTimeoutMs = 120000;
};

struct HttpResponse {
    bool ok = false;      // transport succeeded (HTTP status may still be non-2xx)
    long status = 0;      // HTTP status code
    std::string body;
    std::string error;
    bool cancelled = false;
};

// Optional callback invoked for each body chunk as it arrives (SSE streaming).
using HttpChunkCallback = std::function<void(const char* data, size_t size)>;

HttpResponse HttpSend(const HttpRequest& request, std::atomic<bool>* cancel = nullptr,
                      const HttpChunkCallback& onChunk = {});

// True when a real HTTP backend is compiled in (WinHTTP on Windows).
bool HttpAvailable();
// "winhttp" | "stub"
const char* HttpBackendName();

} // namespace ge::platform
