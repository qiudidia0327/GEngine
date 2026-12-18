#pragma once

#include <string>

namespace ge::ai {

struct DiffStats {
    int added = 0;
    int removed = 0;
};

// Line-based unified diff between two texts (single hunk covering the changed region is
// simplified to one hunk with context; large inputs fall back to a full replacement hunk).
// Labels are used verbatim in the --- / +++ header lines, e.g. "a/assets/scripts/a.gelua".
std::string UnifiedDiff(const std::string& oldText, const std::string& newText,
                        const std::string& oldLabel, const std::string& newLabel,
                        DiffStats* outStats = nullptr);

} // namespace ge::ai
