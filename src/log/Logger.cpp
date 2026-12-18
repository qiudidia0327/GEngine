#include "log/Logger.h"

#include "platform/FileSystem.h"
#include "platform/Time.h"

#include <cstring>
#include <filesystem>
#include <system_error>
#include <vector>

namespace ge::log {

namespace detail {
RingSlot g_ring[kRingCapacity];
std::atomic<uint32_t> g_ringWriteSeq{0};

void RingPush(const char* line, size_t len) {
    if (line == nullptr || len == 0) return;
    if (len > kRingLineSize - 1) len = kRingLineSize - 1;
    const uint32_t seq = g_ringWriteSeq.fetch_add(1, std::memory_order_acq_rel) + 1;
    RingSlot& slot = g_ring[(seq - 1) % kRingCapacity];
    std::memcpy(slot.data, line, len);
    slot.data[len] = '\0';
    slot.seq.store(seq, std::memory_order_release);
}
} // namespace detail

size_t CopyRecentLines(char* out, size_t outBytes, int maxLines) {
    if (out == nullptr || outBytes == 0 || maxLines <= 0) return 0;
    const uint32_t total = detail::g_ringWriteSeq.load(std::memory_order_acquire);
    if (total == 0) {
        out[0] = '\0';
        return 0;
    }
    uint32_t count = static_cast<uint32_t>(maxLines);
    if (count > total) count = total;
    if (count > static_cast<uint32_t>(detail::kRingCapacity)) {
        count = static_cast<uint32_t>(detail::kRingCapacity);
    }
    const uint32_t firstSeq = total - count + 1;
    size_t used = 0;
    for (uint32_t seq = firstSeq; seq <= total; ++seq) {
        const detail::RingSlot& slot = detail::g_ring[(seq - 1) % detail::kRingCapacity];
        // Slot may have been overwritten concurrently; accept best-effort.
        const uint32_t slotSeq = slot.seq.load(std::memory_order_acquire);
        if (slotSeq == 0) continue;
        const char* p = slot.data;
        size_t n = 0;
        while (n < detail::kRingLineSize - 1 && p[n] != '\0') ++n;
        if (used + n + 1 >= outBytes) break;
        std::memcpy(out + used, p, n);
        used += n;
        out[used++] = '\n';
    }
    out[used] = '\0';
    return used;
}

Logger& Logger::Get() {
    static Logger instance;
    return instance;
}

Logger::~Logger() {
    Shutdown();
}

void Logger::Init(const std::string& filePath, bool consoleEnabled, Level minLevel) {
    std::lock_guard<std::mutex> lock(m_mutex);
    if (m_file != nullptr) {
        std::fclose(m_file);
        m_file = nullptr;
    }
    m_filePath = filePath;
    m_console = consoleEnabled;
    m_minLevel = minLevel;
    m_writtenBytes = 0;

    std::error_code ec;
    const auto parent = std::filesystem::path(filePath).parent_path();
    if (!parent.empty()) {
        std::filesystem::create_directories(parent, ec);
    }
    m_file = std::fopen(filePath.c_str(), "ab");
    m_initialized = true;
}

void Logger::Shutdown() {
    std::lock_guard<std::mutex> lock(m_mutex);
    if (m_file != nullptr) {
        std::fflush(m_file);
        std::fclose(m_file);
        m_file = nullptr;
    }
    m_initialized = false;
}

bool Logger::IsInitialized() const {
    return m_initialized;
}

void Logger::SetLevel(Level l) {
    std::lock_guard<std::mutex> lock(m_mutex);
    m_minLevel = l;
}

Level Logger::MinLevel() const {
    return m_minLevel;
}

void Logger::SetConsoleEnabled(bool enabled) {
    std::lock_guard<std::mutex> lock(m_mutex);
    m_console = enabled;
}

void Logger::SetRotation(size_t maxFileBytes, int maxHistoryFiles) {
    std::lock_guard<std::mutex> lock(m_mutex);
    if (maxFileBytes < 1024) maxFileBytes = 1024;
    if (maxHistoryFiles < 0) maxHistoryFiles = 0;
    m_maxBytes = maxFileBytes;
    m_maxHistory = maxHistoryFiles;
}

void Logger::SetOutputSink(
    std::function<void(Level, int code, const std::string& module, const std::string& message,
                       const std::string& rawLine)>
        sink) {
    std::lock_guard<std::mutex> lock(m_mutex);
    m_sink = std::move(sink);
}

void Logger::RotateIfNeededLocked() {
    if (m_file == nullptr) return;
    if (m_writtenBytes <= m_maxBytes) return;

    std::fflush(m_file);
    std::fclose(m_file);
    m_file = nullptr;

    std::error_code ec;
    const std::filesystem::path base(m_filePath);
    auto historyPath = [&](int idx) {
        std::filesystem::path p = base;
        p += "." + std::to_string(idx);
        return p;
    };
    // Drop the oldest, then shift up.
    if (m_maxHistory > 0) {
        std::filesystem::remove(historyPath(m_maxHistory), ec);
        for (int i = m_maxHistory - 1; i >= 1; --i) {
            const auto from = historyPath(i);
            const auto to = historyPath(i + 1);
            if (std::filesystem::exists(from, ec)) {
                std::filesystem::remove(to, ec);
                std::filesystem::rename(from, to, ec);
            }
        }
        if (std::filesystem::exists(base, ec)) {
            std::filesystem::remove(historyPath(1), ec);
            std::filesystem::rename(base, historyPath(1), ec);
        }
    } else {
        std::filesystem::remove(base, ec);
    }
    m_file = std::fopen(m_filePath.c_str(), "ab");
    m_writtenBytes = 0;
}

void Logger::WriteLineLocked(Level level, const char* module, int code, const std::string& message) {
    const std::string stamp = Time::NowLocalTimestamp(true);
    char prefix[128];
    std::snprintf(prefix, sizeof(prefix), "[%s][%c][%s][%d] ",
                  stamp.c_str(), LevelChar(level), (module != nullptr ? module : "?"), code);

    std::string line;
    line.reserve(std::strlen(prefix) + message.size() + 2);
    line += prefix;
    line += message;
    line += '\n';

    detail::RingPush(line.c_str(), line.size());

    if (m_console) {
        FILE* stream = (level >= Level::Warn) ? stderr : stdout;
        std::fwrite(line.data(), 1, line.size(), stream);
        std::fflush(stream);
    }
    if (m_file != nullptr) {
        const size_t n = std::fwrite(line.data(), 1, line.size(), m_file);
        std::fflush(m_file);
        m_writtenBytes += n;
        RotateIfNeededLocked();
    }
    if (m_sink) {
        m_sink(level, code, module != nullptr ? module : "?", message, line);
    }
}

void Logger::Log(Level level, const char* module, int code, const std::string& message) {
    if (level == Level::Off) return;
    std::lock_guard<std::mutex> lock(m_mutex);
    if (level < m_minLevel) return;
    WriteLineLocked(level, module, code, message);
}

void Logger::Logf(Level level, const char* module, int code, const char* fmt, ...) {
    if (level == Level::Off || fmt == nullptr) return;
    char stackBuf[1024];
    va_list args;
    va_start(args, fmt);
    const int needed = std::vsnprintf(stackBuf, sizeof(stackBuf), fmt, args);
    va_end(args);
    std::string message;
    if (needed < 0) {
        message = "<format error>";
    } else if (static_cast<size_t>(needed) < sizeof(stackBuf)) {
        message.assign(stackBuf, static_cast<size_t>(needed));
    } else {
        std::vector<char> heap(static_cast<size_t>(needed) + 1);
        va_start(args, fmt);
        std::vsnprintf(heap.data(), heap.size(), fmt, args);
        va_end(args);
        message.assign(heap.data(), static_cast<size_t>(needed));
    }
    std::lock_guard<std::mutex> lock(m_mutex);
    if (level < m_minLevel) return;
    WriteLineLocked(level, module, code, message);
}

} // namespace ge::log
