#pragma once

#include <cstdint>
#include <ostream>
#include <string>

namespace ge {

// Per-process entropy seed for Uid::Generate(): clock ticks, random_device, pid, address and a
// call counter. Exposed so tests can verify successive seeds actually differ.
uint64_t UidEntropySeed();

// String UUID (RFC 4122 v4 shaped): "xxxxxxxx-xxxx-4xxx-yxxx-xxxxxxxxxxxx".
class Uid {
public:
    Uid() = default;
    explicit Uid(std::string value) : m_value(std::move(value)) {}

    static Uid Generate();
    static bool IsValidString(const std::string& s);

    bool IsValid() const { return IsValidString(m_value); }
    bool Empty() const { return m_value.empty(); }
    const std::string& ToString() const { return m_value; }

    bool operator==(const Uid& o) const { return m_value == o.m_value; }
    bool operator!=(const Uid& o) const { return m_value != o.m_value; }
    bool operator<(const Uid& o) const { return m_value < o.m_value; }

private:
    std::string m_value;
};

inline std::ostream& operator<<(std::ostream& os, const Uid& uid) {
    return os << uid.ToString();
}

} // namespace ge
