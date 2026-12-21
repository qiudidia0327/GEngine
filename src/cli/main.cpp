// GEngine-CLI executable entry point.
// All command logic lives in CliCore.cpp (compiled into ge_build so the unit
// tests in tests/unit/TestCli.cpp can link it directly).
//
// 这个程序是 GEngine 的**通用命令行工具**（工程/构建/测试/Lua/导入/导出/性能
// 诊断，另有可选的 mcp 子命令组用于管理 AI 侧 MCP 服务），不是 AI 客户端。
// 它没有图形界面：应从 cmd / PowerShell 中运行 `GEngine-CLI <命令>`。
// 为方便直接双击，当它独占一个新控制台（双击/从资源管理器启动）且无参数时，
// 会显示帮助并进入 `GEngine>` 交互模式，而不是闪一下就关闭。

#include "cli/CliCore.h"
#include "platform/Process.h"

#include <cctype>
#include <cstdlib>
#include <iostream>
#include <string>
#include <vector>

#if defined(_WIN32)
#  ifndef WIN32_LEAN_AND_MEAN
#    define WIN32_LEAN_AND_MEAN
#  endif
#  include <windows.h>
#  include <direct.h>
#else
#  include <unistd.h>
#endif

namespace {

// Only our own process is attached to this console -> the console was created
// for us (double-click in Explorer / Start menu shortcut), not an existing shell.
bool OwnsConsoleWindow() {
#if defined(_WIN32)
    DWORD pids[4] = {0, 0, 0, 0};
    const DWORD n = GetConsoleProcessList(pids, 4);
    return n == 1;
#else
    return false;
#endif
}

void PrintHelpViaCli(const char* argv0) {
    std::string exe = argv0 ? argv0 : "GEngine-CLI";
    std::vector<std::string> args = {exe, "--help"};
    std::vector<char*> ptrs;
    ptrs.reserve(args.size());
    for (auto& a : args) ptrs.push_back(&a[0]);
    ge::cli::CliMain(static_cast<int>(ptrs.size()), ptrs.data());
}

// Split an interactive line into argv-style tokens; supports "双引号 包裹 参数".
std::vector<std::string> SplitCommandLine(const std::string& line) {
    std::vector<std::string> out;
    std::string cur;
    bool inQuote = false;
    bool hasToken = false;
    for (char c : line) {
        if (inQuote) {
            if (c == '"') inQuote = false;
            else cur.push_back(c);
        } else if (c == '"') {
            inQuote = true;
            hasToken = true;
        } else if (c == ' ' || c == '\t' || c == '\r' || c == '\n') {
            if (!cur.empty() || hasToken) {
                out.push_back(cur);
                cur.clear();
                hasToken = false;
            }
        } else {
            cur.push_back(c);
        }
    }
    if (!cur.empty() || hasToken) out.push_back(cur);
    return out;
}

int RunRepl() {
    std::cout << "\n当前为交互模式（可直接双击打开）。输入命令后回车执行，例如:\n"
                 "  version | doctor | template list | test cli | import <文件> --project <工程目录>\n"
                 "  help | help <命令> ；清屏 cls ；退出 exit / quit（或 Ctrl+Z 回车）\n\n";
    std::string line;
    for (;;) {
        std::cout << "GEngine> " << std::flush;
        if (!std::getline(std::cin, line)) break;
        std::vector<std::string> tokens = SplitCommandLine(line);
        if (tokens.empty()) continue;
        std::string cmd = tokens[0];
        for (char& ch : cmd) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
        if (cmd == "exit" || cmd == "quit" || cmd == "q") break;
        if (cmd == "cls" || cmd == "clear") {
#if defined(_WIN32)
            std::system("cls");
#else
            std::cout << "\033[2J\033[H";
#endif
            continue;
        }
        // 内置命令：cd 用于切换当前目录（影响相对路径参数）。
        if (cmd == "cd") {
            if (tokens.size() > 1 && tokens[1] != ".") {
#if defined(_WIN32)
                _chdir(tokens[1].c_str());
#else
                if (chdir(tokens[1].c_str()) != 0) { /* ignore */ }
#endif
            }
            continue;
        }
        std::vector<std::string> args;
        args.reserve(tokens.size() + 1);
        args.push_back("GEngine-CLI");
        for (auto& t : tokens) args.push_back(t);
        std::vector<char*> ptrs;
        ptrs.reserve(args.size());
        for (auto& a : args) ptrs.push_back(&a[0]);
        ge::cli::CliMain(static_cast<int>(ptrs.size()), ptrs.data());
        std::cout << "\n";
    }
    std::cout << "已退出 GEngine-CLI。\n";
    return 0;
}

} // namespace

int main(int argc, char** argv) {
#if defined(_WIN32)
    // Console output is UTF-8 so Chinese messages and engine results render correctly.
    SetConsoleOutputCP(CP_UTF8);
    SetConsoleCP(CP_UTF8);
#endif

    // On Windows argv is ANSI/GBK; re-read the wide command line and convert to UTF-8.
    std::vector<std::string> storage;
    std::vector<char*> pointers;
    ge::platform::ConvertCommandLineToUtf8(argc, argv, storage, pointers);
    char** finalArgv = pointers.empty() ? argv : pointers.data();
    // pointers 末尾带一个 null 结束符，所以参数个数是 size()-1（不能直接用 size()）。
    const int finalArgc = pointers.empty() ? argc : static_cast<int>(pointers.size()) - 1;

    // 显式交互模式：GEngine-CLI --repl / -i
    if (finalArgc >= 2 && finalArgv[1] &&
        (std::string(finalArgv[1]) == "--repl" || std::string(finalArgv[1]) == "-i")) {
        PrintHelpViaCli(finalArgv[0]);
        return RunRepl();
    }

    // 双击/开始菜单启动（独占新控制台）且未给参数：打印帮助后进入交互模式，避免窗口一闪而过。
    if (finalArgc <= 1 && OwnsConsoleWindow()) {
        PrintHelpViaCli(finalArgv[0]);
        return RunRepl();
    }

    return ge::cli::CliMain(finalArgc, finalArgv);
}