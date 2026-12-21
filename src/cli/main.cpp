// GEngine-CLI executable entry point.
// All command logic lives in CliCore.cpp (compiled into ge_build so the unit
// tests in tests/unit/TestCli.cpp can link it directly).

#include "cli/CliCore.h"
#include "platform/Process.h"

#include <vector>

#if defined(_WIN32)
#  ifndef WIN32_LEAN_AND_MEAN
#    define WIN32_LEAN_AND_MEAN
#  endif
#  include <windows.h>
#endif

int main(int argc, char** argv) {
#if defined(_WIN32)
    // Console output is UTF-8 so Chinese messages and engine output render correctly.
    SetConsoleOutputCP(CP_UTF8);
    SetConsoleCP(CP_UTF8);
#endif

    // On Windows argv is ANSI/GBK; re-read the wide command line and convert to UTF-8.
    std::vector<std::string> storage;
    std::vector<char*> pointers;
    ge::platform::ConvertCommandLineToUtf8(argc, argv, storage, pointers);
    char** finalArgv = pointers.empty() ? argv : pointers.data();

    return ge::cli::CliMain(argc, finalArgv);
}
