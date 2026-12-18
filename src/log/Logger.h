#pragma once

#include <atomic>
#include <cstdarg>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <functional>
#include <mutex>
#include <string>

namespace ge::log {

enum class Level : int {
    Trace = 0,
    Debug = 1,
    Info = 2,
    Warn = 3,
    Error = 4,
    Fatal = 5,
    Off = 6,
};

inline const char* LevelName(Level l) {
    switch (l) {
        case Level::Trace: return "TRACE";
        case Level::Debug: return "DEBUG";
        case Level::Info: return "INFO";
        case Level::Warn: return "WARN";
        case Level::Error: return "ERROR";
        case Level::Fatal: return "FATAL";
        default: return "OFF";
    }
}

inline char LevelChar(Level l) {
    switch (l) {
        case Level::Trace: return 'T';
        case Level::Debug: return 'D';
        case Level::Info: return 'I';
        case Level::Warn: return 'W';
        case Level::Error: return 'E';
        case Level::Fatal: return 'F';
        default: return '?';
    }
}

// Global logger: console + rotating file output, thread-safe.
// Line format: [YYYY-MM-DD HH:MM:SS.mmm][L][module][code] message
class Logger {
public:
    // Normally obtained via Logger::Get(); public construction is allowed for isolated tests.
    Logger() = default;
    ~Logger();
    Logger(const Logger&) = delete;
    Logger& operator=(const Logger&) = delete;

    static Logger& Get();

    // filePath: log file path (directories are created if missing).
    void Init(const std::string& filePath, bool consoleEnabled = true, Level minLevel = Level::Trace);
    void Shutdown();
    bool IsInitialized() const;

    void SetLevel(Level l);
    Level MinLevel() const;
    void SetConsoleEnabled(bool enabled);
    void SetRotation(size_t maxFileBytes, int maxHistoryFiles);

    void Log(Level level, const char* module, int code, const std::string& message);
    void Logf(Level level, const char* module, int code, const char* fmt, ...);

    const std::string& FilePath() const { return m_filePath; }
    size_t WrittenBytes() const { return m_writtenBytes; }

    // Optional in-process sink receiving every emitted line (used by the editor output panel).
    // The sink must not call Logger APIs (it is invoked with the logger mutex held).
    void SetOutputSink(std::function<void(Level, int code, const std::string& module,
                                          const std::string& message, const std::string& rawLine)> sink);

private:
    void RotateIfNeededLocked();
    void WriteLineLocked(Level level, const char* module, int code, const std::string& message);

    std::mutex m_mutex;
    std::string m_filePath;
    FILE* m_file = nullptr;
    bool m_console = true;
    bool m_initialized = false;
    Level m_minLevel = Level::Trace;
    size_t m_maxBytes = 10u * 1024u * 1024u;
    int m_maxHistory = 5;
    size_t m_writtenBytes = 0;
    std::function<void(Level, int code, const std::string& module, const std::string& message,
                       const std::string& rawLine)>
        m_sink;
};

// ---- Crash-safe ring buffer of the most recent formatted log lines ----
namespace detail {
constexpr int kRingCapacity = 200;
constexpr int kRingLineSize = 512;

struct RingSlot {
    char data[kRingLineSize];
    std::atomic<uint32_t> seq; // 1-based sequence; 0 = empty
};

extern RingSlot g_ring[kRingCapacity];
extern std::atomic<uint32_t> g_ringWriteSeq;

void RingPush(const char* line, size_t len);
} // namespace detail

// Copies the most recent lines (newline-terminated) into out; returns bytes written.
// Safe to call from a crash handler (no locks, no allocation).
size_t CopyRecentLines(char* out, size_t outBytes, int maxLines);

} // namespace ge::log

#define GE_LOG(level, module, code, msg) \
    ::ge::log::Logger::Get().Log((level), (module), static_cast<int>(code), (msg))
#define GE_LOGF(level, module, code, ...) \
    ::ge::log::Logger::Get().Logf((level), (module), static_cast<int>(code), __VA_ARGS__)

#define GE_TRACE(module, code, msg) GE_LOG(::ge::log::Level::Trace, module, code, msg)
#define GE_DEBUG(module, code, msg) GE_LOG(::ge::log::Level::Debug, module, code, msg)
#define GE_INFO(module, code, msg) GE_LOG(::ge::log::Level::Info, module, code, msg)
#define GE_WARN(module, code, msg) GE_LOG(::ge::log::Level::Warn, module, code, msg)
#define GE_ERROR(module, code, msg) GE_LOG(::ge::log::Level::Error, module, code, msg)
#define GE_FATAL(module, code, msg) GE_LOG(::ge::log::Level::Fatal, module, code, msg)

#define GE_TRACEF(module, code, ...) GE_LOGF(::ge::log::Level::Trace, module, code, __VA_ARGS__)
#define GE_DEBUGF(module, code, ...) GE_LOGF(::ge::log::Level::Debug, module, code, __VA_ARGS__)
#define GE_INFOF(module, code, ...) GE_LOGF(::ge::log::Level::Info, module, code, __VA_ARGS__)
#define GE_WARNF(module, code, ...) GE_LOGF(::ge::log::Level::Warn, module, code, __VA_ARGS__)
#define GE_ERRORF(module, code, ...) GE_LOGF(::ge::log::Level::Error, module, code, __VA_ARGS__)
#define GE_FATALF(module, code, ...) GE_LOGF(::ge::log::Level::Fatal, module, code, __VA_ARGS__)
