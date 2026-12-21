#include "platform/Process.h"

// Reserved Linux/POSIX process helpers: process id and peak memory are implemented;
// hidden child process launching (needed only for packaging verification) stays a stub.
#include <unistd.h>

#if defined(__linux__) || defined(__APPLE__)
#include <sys/resource.h>
#endif

namespace ge::platform {

int CurrentProcessId() { return static_cast<int>(getpid()); }

void ConvertCommandLineToUtf8(int&, char**&, std::vector<std::string>&,
                              std::vector<char*>&) {}

double PeakMemoryMb() {
#if defined(__linux__) || defined(__APPLE__)
    struct rusage usage;
    if (getrusage(RUSAGE_SELF, &usage) == 0) {
        return static_cast<double>(usage.ru_maxrss) / 1024.0;
    }
#endif
    return 0.0;
}

ProcessResult RunProcessHidden(const std::string&, const std::vector<std::string>&,
                               const std::string&, int, bool, bool) {
    ProcessResult result;
    result.error = "RunProcessHidden is not implemented on this platform (reserved)";
    return result;
}

} // namespace ge::platform
