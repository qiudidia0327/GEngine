#include "ai/AiDiff.h"

#include <algorithm>
#include <sstream>
#include <vector>

namespace ge::ai {

namespace {

std::vector<std::string> SplitLines(const std::string& text) {
    std::vector<std::string> lines;
    if (text.empty()) return lines;
    size_t start = 0;
    while (start <= text.size()) {
        const size_t pos = text.find('\n', start);
        if (pos == std::string::npos) {
            std::string last = text.substr(start);
            if (!last.empty() && last.back() == '\r') last.pop_back();
            if (!last.empty()) lines.push_back(last);
            break;
        }
        std::string line = text.substr(start, pos - start);
        if (!line.empty() && line.back() == '\r') line.pop_back();
        lines.push_back(line);
        start = pos + 1;
        if (start == text.size()) break; // trailing newline does not create an extra line
    }
    return lines;
}

} // namespace

std::string UnifiedDiff(const std::string& oldText, const std::string& newText,
                        const std::string& oldLabel, const std::string& newLabel,
                        DiffStats* outStats) {
    DiffStats stats;
    const std::vector<std::string> a = SplitLines(oldText);
    const std::vector<std::string> b = SplitLines(newText);

    std::ostringstream os;
    os << "--- " << oldLabel << "\n";
    os << "+++ " << newLabel << "\n";

    const size_t n = a.size();
    const size_t m = b.size();
    // Guard against huge inputs: emit a full replacement hunk instead of an O(n*m) LCS table.
    if (n * m > 4000000u) {
        os << "@@ -1," << n << " +1," << m << " @@\n";
        for (const auto& line : a) {
            os << "-" << line << "\n";
            ++stats.removed;
        }
        for (const auto& line : b) {
            os << "+" << line << "\n";
            ++stats.added;
        }
        if (outStats != nullptr) *outStats = stats;
        return os.str();
    }

    // Classic LCS DP table (rows n+1, cols m+1).
    std::vector<std::vector<int>> dp(n + 1, std::vector<int>(m + 1, 0));
    for (size_t i = n; i-- > 0;) {
        for (size_t j = m; j-- > 0;) {
            if (a[i] == b[j]) {
                dp[i][j] = dp[i + 1][j + 1] + 1;
            } else {
                dp[i][j] = std::max(dp[i + 1][j], dp[i][j + 1]);
            }
        }
    }

    // Reconstruct the edit script: ' ', '-', '+'.
    std::vector<std::pair<char, std::string>> script;
    size_t i = 0;
    size_t j = 0;
    while (i < n && j < m) {
        if (a[i] == b[j]) {
            script.emplace_back(' ', a[i]);
            ++i;
            ++j;
        } else if (dp[i + 1][j] >= dp[i][j + 1]) {
            script.emplace_back('-', a[i]);
            ++i;
        } else {
            script.emplace_back('+', b[j]);
            ++j;
        }
    }
    while (i < n) {
        script.emplace_back('-', a[i]);
        ++i;
    }
    while (j < m) {
        script.emplace_back('+', b[j]);
        ++j;
    }

    os << "@@ -1," << n << " +1," << m << " @@\n";
    for (const auto& entry : script) {
        if (entry.first == '-') ++stats.removed;
        if (entry.first == '+') ++stats.added;
        os << entry.first << entry.second << "\n";
    }
    if (outStats != nullptr) *outStats = stats;
    return os.str();
}

} // namespace ge::ai
