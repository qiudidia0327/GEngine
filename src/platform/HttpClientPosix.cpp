#include "platform/HttpClient.h"

// Reserved Linux/POSIX backend: the stage-15 implementation only ships WinHTTP.
// The AI agent degrades to the local mock provider when HTTP is unavailable.

namespace ge::platform {

bool HttpAvailable() { return false; }
const char* HttpBackendName() { return "stub"; }

HttpResponse HttpSend(const HttpRequest&, std::atomic<bool>*, const HttpChunkCallback&) {
    HttpResponse response;
    response.error = "HTTP backend not available on this platform (reserved for Linux/libcurl)";
    return response;
}

} // namespace ge::platform
