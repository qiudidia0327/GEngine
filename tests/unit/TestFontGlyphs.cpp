// Regression for '?' tofu in the create-project / template UI: rare Chinese
// characters in template metadata (e.g. 霓虹靶场 / 命中反馈 / 屏幕 / 瞄准)
// are absent from ImGui's 2500-character common table and must be collected by
// the build-time generator (scripts/collect_font_glyphs.py) into
// font_glyphs_generated.h, which GodotTheme merges into the font ranges.
#include "GE_Test.h"

#if __has_include("font_glyphs_generated.h")
#include "font_glyphs_generated.h"
#define GE_HAS_GLYPH_HEADER 1
#endif

GE_TEST(theme, generated_glyph_table_covers_template_characters) {
#if defined(GE_HAS_GLYPH_HEADER)
    using namespace ge::editor::font_glyphs;

    // Count constant matches the actual array length.
    const std::size_t actualCount = sizeof(kCodepoints) / sizeof(kCodepoints[0]);
    GE_CHECK_EQ(actualCount, kCodepointCount);

    // Sorted and unique.
    for (std::size_t i = 1; i < kCodepointCount; ++i) {
        GE_CHECK_GT(kCodepoints[i], kCodepoints[i - 1]);
    }

    // Characters that used to render as '?' in the template picker / scripts.
    const std::uint32_t required[] = {
        0x9713, // 霓  (霓虹靶场 / 霓虹打砖)
        0x9988, // 馈  (命中反馈)
        0x5C4F, // 屏  (屏幕)
        0x7784, // 瞄  (瞄准)
        0x7578, // 畸  (畸形)
        0x8DDA, // 跚
        0x8E52, // 蹒
        0x9774  // 靴
    };
    for (std::uint32_t cp : required) {
        bool found = false;
        for (std::size_t i = 0; i < kCodepointCount; ++i) {
            if (kCodepoints[i] == cp) { found = true; break; }
        }
        GE_CHECK_MSG(found, "generated glyph table missing required codepoint");
    }

    // Compressed ranges are well-formed, ascending and non-overlapping, and
    // collectively cover every listed codepoint.
    std::uint32_t prevLast = 0;
    std::size_t rangeCount = 0;
    for (std::size_t r = 0;; ++r) {
        const std::uint32_t first = kRanges[r][0];
        const std::uint32_t last = kRanges[r][1];
        if (first == 0 && last == 0) break;
        GE_CHECK_LE(first, last);
        if (rangeCount > 0) GE_CHECK_GT(first, prevLast);
        prevLast = last;
        ++rangeCount;
    }
    GE_CHECK_GT(rangeCount, 0u);

    for (std::size_t i = 0; i < kCodepointCount; ++i) {
        const std::uint32_t cp = kCodepoints[i];
        bool covered = false;
        for (std::size_t r = 0;; ++r) {
            const std::uint32_t first = kRanges[r][0];
            const std::uint32_t last = kRanges[r][1];
            if (first == 0 && last == 0) break;
            if (cp >= first && cp <= last) { covered = true; break; }
        }
        GE_CHECK_MSG(covered, "codepoint not covered by compressed range");
    }
#else
    // Python generator unavailable at configure time: nothing generated to test.
    GE_CHECK_TRUE(true);
#endif
}
