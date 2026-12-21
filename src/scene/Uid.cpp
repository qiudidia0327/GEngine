#include "scene/Uid.h"

#include "math/Random.h"

#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <mutex>
#include <random>
#if defined(_WIN32)
#include <process.h>
#else
#include <unistd.h>
#endif

namespace ge {

namespace {
bool IsHex(char c) {
    return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F');
}
} // namespace

// See Uid.h. A fixed seed would make every fresh process emit the exact same uid sequence, so
// creating a node after loading a saved scene would collide with uids already stored there.
uint64_t UidEntropySeed() {
    uint64_t seed = static_cast<uint64_t>(
        std::chrono::high_resolution_clock::now().time_since_epoch().count());
    seed ^= static_cast<uint64_t>(
                std::chrono::steady_clock::now().time_since_epoch().count()) *
            0x9E3779B97F4A7C15ULL;
    try {
        std::random_device rd;
        seed ^= (static_cast<uint64_t>(rd()) << 32) ^ static_cast<uint64_t>(rd());
    } catch (...) {
    }
    seed ^= static_cast<uint64_t>(reinterpret_cast<uintptr_t>(&seed));
#if defined(_WIN32)
    seed ^= static_cast<uint64_t>(_getpid()) << 17;
#else
    seed ^= static_cast<uint64_t>(getpid()) << 17;
#endif
    static std::atomic<uint64_t> counter{0};
    seed ^= counter.fetch_add(1, std::memory_order_relaxed) * 0xD1B54A32D192ED03ULL;
    return seed;
}

Uid Uid::Generate() {
    static std::mutex mutex;
    static Random* rng = nullptr;
    uint64_t a = 0;
    uint64_t b = 0;
    {
        std::lock_guard<std::mutex> lock(mutex);
        if (rng == nullptr) rng = new Random(UidEntropySeed());
        a = rng->NextU64();
        b = rng->NextU64();
    }
    // Version 4, variant 10xx.
    a = (a & 0xFFFFFFFFFFFF0FFFULL) | 0x0000000000004000ULL;
    b = (b & 0x3FFFFFFFFFFFFFFFULL) | 0x8000000000000000ULL;
    char buf[40];
    std::snprintf(buf, sizeof(buf), "%08x-%04x-%04x-%04x-%012llx",
                  static_cast<unsigned>((a >> 32) & 0xFFFFFFFFu),
                  static_cast<unsigned>((a >> 16) & 0xFFFFu),
                  static_cast<unsigned>(a & 0xFFFFu),
                  static_cast<unsigned>((b >> 48) & 0xFFFFu),
                  static_cast<unsigned long long>(b & 0xFFFFFFFFFFFFull));
    return Uid(buf);
}

bool Uid::IsValidString(const std::string& s) {
    if (s.size() != 36) return false;
    for (size_t i = 0; i < s.size(); ++i) {
        if (i == 8 || i == 13 || i == 18 || i == 23) {
            if (s[i] != '-') return false;
        } else if (!IsHex(s[i])) {
            return false;
        }
    }
    return true;
}

} // namespace ge
