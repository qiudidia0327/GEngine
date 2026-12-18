#include "scene/Uid.h"

#include "math/Random.h"

#include <cstdio>
#include <mutex>

namespace ge {

namespace {
bool IsHex(char c) {
    return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F');
}
} // namespace

Uid Uid::Generate() {
    static std::mutex mutex;
    static Random* rng = nullptr;
    uint64_t a = 0;
    uint64_t b = 0;
    {
        std::lock_guard<std::mutex> lock(mutex);
        if (rng == nullptr) rng = new Random(0x5EED1234ABCD9876ull);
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
