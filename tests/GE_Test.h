#pragma once

// Minimal self-contained test framework ("GE_TEST").
// Usage:
//   GE_TEST(suite, name) { GE_CHECK(cond); GE_CHECK_EQ(a, b); GE_CHECK_NEAR(a, b, 1e-5f); }
// Runner prints [PASS]/[FAIL] lines and a [SUMMARY]; fails return non-zero exit code.
// A watchdog thread enforces a per-test timeout (default 30s) and exits with code 124.

#include <cmath>
#include <cstdio>
#include <functional>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

namespace ge::test {

constexpr int kExitOk = 0;
constexpr int kExitFailed = 1;
constexpr int kExitTimeout = 124;

struct TestCase {
    std::string name;
    std::function<void()> fn;
    int timeoutSec = 30;
};

class Registry {
public:
    static Registry& Get();
    void Add(const std::string& name, std::function<void()> fn, int timeoutSec = 30);
    const std::vector<TestCase>& Cases() const { return m_cases; }
    void Clear();

private:
    std::vector<TestCase> m_cases;
};

struct Registration {
    Registration(const char* name, std::function<void()> fn, int timeoutSec = 30) {
        Registry::Get().Add(name, std::move(fn), timeoutSec);
    }
};

class TestFailure : public std::runtime_error {
public:
    explicit TestFailure(const std::string& message) : std::runtime_error(message) {}
};

// Runs all registered tests whose name contains `filter` (empty = all).
// Returns process exit code (0 all pass, 1 some failed, 124 timeout).
int RunAllTests(const std::string& filter, int defaultTimeoutSec);
inline int RunAllTests(const std::string& filter) { return RunAllTests(filter, 30); }

inline std::string MakeFailureText(const char* file, int line, const std::string& message) {
    const char* base = file;
    if (file != nullptr) {
        for (const char* p = file; *p != '\0'; ++p) {
            if (*p == '/' || *p == '\\') base = p + 1;
        }
    }
    std::ostringstream os;
    os << (base != nullptr ? base : "?") << ":" << line << ": " << message;
    return os.str();
}

template <typename T>
inline std::string ToString(const T& v) {
    std::ostringstream os;
    os << v;
    return os.str();
}
inline std::string ToString(bool v) { return v ? "true" : "false"; }

} // namespace ge::test

// ---- registration macros ----
#define GE_TEST_IMPL(suite, name, timeoutSec)                                                  \
    static void ge_test_fn_##suite##_##name();                                                 \
    namespace {                                                                                \
    static ::ge::test::Registration ge_test_reg_##suite##_##name(                              \
        #suite "." #name, &ge_test_fn_##suite##_##name, timeoutSec);                           \
    }                                                                                          \
    static void ge_test_fn_##suite##_##name()

#define GE_TEST(suite, name) GE_TEST_IMPL(suite, name, 30)
#define GE_TEST_T(suite, name, timeoutSec) GE_TEST_IMPL(suite, name, timeoutSec)

// ---- assertion macros ----
#define GE_FAIL(msg)                                                                           \
    throw ::ge::test::TestFailure(::ge::test::MakeFailureText(__FILE__, __LINE__, (msg)))

#define GE_CHECK_MSG(cond, msg)                                                                \
    do {                                                                                       \
        if (!(cond)) {                                                                         \
            GE_FAIL(std::string("check failed: ") + #cond + " | " + (msg));                    \
        }                                                                                      \
    } while (false)

#define GE_CHECK(cond) GE_CHECK_MSG(cond, "")

#define GE_CHECK_TRUE(cond) GE_CHECK(cond)
#define GE_CHECK_FALSE(cond) GE_CHECK(!(cond))

#define GE_CHECK_EQ(a, b)                                                                      \
    do {                                                                                       \
        const auto ge_test_a_ = (a);                                                           \
        const auto ge_test_b_ = (b);                                                           \
        if (!(ge_test_a_ == ge_test_b_)) {                                                     \
            GE_FAIL(std::string("expected ") + #a + " == " + #b + " (got " +                   \
                    ::ge::test::ToString(ge_test_a_) + " vs " +                                    \
                    ::ge::test::ToString(ge_test_b_) + ")");                                   \
        }                                                                                      \
    } while (false)

#define GE_CHECK_NE(a, b)                                                                      \
    do {                                                                                       \
        const auto ge_test_a_ = (a);                                                           \
        const auto ge_test_b_ = (b);                                                           \
        if (!(ge_test_a_ != ge_test_b_)) {                                                     \
            GE_FAIL(std::string("expected ") + #a + " != " + #b);                              \
        }                                                                                      \
    } while (false)

#define GE_CHECK_GT(a, b)                                                                      \
    do {                                                                                       \
        const auto ge_test_a_ = (a);                                                           \
        const auto ge_test_b_ = (b);                                                           \
        if (!(ge_test_a_ > ge_test_b_)) {                                                      \
            GE_FAIL(std::string("expected ") + #a + " > " + #b + " (got " +                    \
                    ::ge::test::ToString(ge_test_a_) + " vs " +                                    \
                    ::ge::test::ToString(ge_test_b_) + ")");                                   \
        }                                                                                      \
    } while (false)

#define GE_CHECK_GE(a, b)                                                                      \
    do {                                                                                       \
        const auto ge_test_a_ = (a);                                                           \
        const auto ge_test_b_ = (b);                                                           \
        if (!(ge_test_a_ >= ge_test_b_)) {                                                     \
            GE_FAIL(std::string("expected ") + #a + " >= " + #b);                              \
        }                                                                                      \
    } while (false)

#define GE_CHECK_LT(a, b)                                                                      \
    do {                                                                                       \
        const auto ge_test_a_ = (a);                                                           \
        const auto ge_test_b_ = (b);                                                           \
        if (!(ge_test_a_ < ge_test_b_)) {                                                      \
            GE_FAIL(std::string("expected ") + #a + " < " + #b);                               \
        }                                                                                      \
    } while (false)

#define GE_CHECK_LE(a, b)                                                                      \
    do {                                                                                       \
        const auto ge_test_a_ = (a);                                                           \
        const auto ge_test_b_ = (b);                                                           \
        if (!(ge_test_a_ <= ge_test_b_)) {                                                     \
            GE_FAIL(std::string("expected ") + #a + " <= " + #b);                              \
        }                                                                                      \
    } while (false)

#define GE_CHECK_NEAR(a, b, eps)                                                               \
    do {                                                                                       \
        const double ge_test_a_ = static_cast<double>(a);                                      \
        const double ge_test_b_ = static_cast<double>(b);                                      \
        const double ge_test_eps_ = static_cast<double>(eps);                                  \
        if (std::fabs(ge_test_a_ - ge_test_b_) > ge_test_eps_) {                               \
            GE_FAIL(std::string("expected ") + #a + " ~= " + #b + " (got " +                   \
                    ::ge::test::ToString(ge_test_a_) + " vs " +                                    \
                    ::ge::test::ToString(ge_test_b_) + ")");                                   \
        }                                                                                      \
    } while (false)

#define GE_CHECK_NULL(ptr) GE_CHECK((ptr) == nullptr)
#define GE_CHECK_NOT_NULL(ptr) GE_CHECK((ptr) != nullptr)
