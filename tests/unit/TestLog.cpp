#include "GE_Test.h"

#include "core/CommandLine.h"
#include "log/Logger.h"
#include "platform/FileSystem.h"
#include "platform/Paths.h"

using namespace ge;

GE_TEST(log, format_level_filter_and_ring) {
    log::Logger& lg = log::Logger::Get();
    const std::string path = paths::LogsDir() + "/test_logger_unit.log";
    fs::RemoveFile(path);
    lg.Init(path, false, log::Level::Trace);
    GE_CHECK(lg.IsInitialized());

    GE_INFOF("unit", 0, "hello logger %d", 7);
    std::string content;
    GE_CHECK(fs::ReadTextFile(path, content));
    GE_CHECK(content.find("][I][unit][0] hello logger 7") != std::string::npos);
    GE_CHECK(content.find("[20") == 0);

    GE_WARN("unit", 1001, "a warning");
    GE_ERROR("unit", 2001, "an error");
    content.clear();
    GE_CHECK(fs::ReadTextFile(path, content));
    GE_CHECK(content.find("][W][unit][1001] a warning") != std::string::npos);
    GE_CHECK(content.find("][E][unit][2001] an error") != std::string::npos);

    // Ring buffer contains recent formatted lines (crash handler contract).
    char tail[64 * 1024];
    const size_t n = log::CopyRecentLines(tail, sizeof(tail), 200);
    GE_CHECK(n > 0);
    const std::string tailStr(tail, n);
    GE_CHECK(tailStr.find("hello logger 7") != std::string::npos);
    GE_CHECK(tailStr.find("an error") != std::string::npos);

    // Level filtering.
    lg.SetLevel(log::Level::Error);
    GE_WARN("unit", 0, "filtered_out_message");
    content.clear();
    GE_CHECK(fs::ReadTextFile(path, content));
    GE_CHECK(content.find("filtered_out_message") == std::string::npos);
    lg.SetLevel(log::Level::Trace);
    lg.Shutdown();
    fs::RemoveFile(path);

    // Restore runner log file so subsequent test output is captured.
    const std::string runnerLog =
        paths::LogsDir() + "/agent_" + std::to_string(CurrentProcessId()) + ".log";
    lg.Init(runnerLog, true, log::Level::Trace);
}

GE_TEST(log, rotation_keeps_five_history_files) {
    log::Logger local;
    const std::string path = paths::LogsDir() + "/test_logger_rotate.log";
    fs::RemoveFile(path);
    for (int i = 1; i <= 8; ++i) fs::RemoveFile(path + "." + std::to_string(i));

    local.Init(path, false, log::Level::Trace);
    local.SetRotation(1024, 5); // rotate every ~1KB
    for (int i = 0; i < 300; ++i) {
        local.Logf(log::Level::Info, "rot", 0, "rotation line %04d aaaaaaaaaaaaaaaaaaaaaaaaaaaaaa",
                   i);
    }
    local.Shutdown();

    GE_CHECK(fs::Exists(path));
    GE_CHECK(fs::Exists(path + ".1"));
    GE_CHECK(fs::Exists(path + ".5"));
    GE_CHECK_FALSE(fs::Exists(path + ".6"));
    GE_CHECK_LE(fs::FileSize(path), 1024 + 128);
    GE_CHECK_LE(fs::FileSize(path + ".1"), 1024 + 128);

    // Cleanup.
    fs::RemoveFile(path);
    for (int i = 1; i <= 5; ++i) fs::RemoveFile(path + "." + std::to_string(i));
}
