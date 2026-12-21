#pragma once

#include "imgui.h"

#include <string>

namespace ge::editor::theme {

// Godot 4 inspired dark theme for the editor (single source of truth for UI colors/metrics).
// Panels must read colors/metrics from here instead of hardcoding their own values.
struct GodotTheme {
    // ---- palette (base #1b2027, panel #232a33, accent #4e88c7) ----
    static ImVec4 BaseColor();        // #1b2027 editor background
    static ImVec4 PanelColor();       // #232a33 panels
    static ImVec4 PanelHeaderColor(); // #2a323d panel title bars
    static ImVec4 AccentColor();      // #4e88c7 Godot blue
    static ImVec4 AccentHover();      // #5e97d6
    static ImVec4 AccentActive();     // #3f76b3
    static ImVec4 TextColor();        // #d5dde8
    static ImVec4 TextDimColor();     // #8c98a9
    static ImVec4 BorderColor();      // #12161c
    static ImVec4 SuccessColor();     // #6fbf73 (play)
    static ImVec4 WarnColor();        // #e0b04a
    static ImVec4 ErrorColor();       // #e06c75
    static ImVec4 SelectionColor();   // #4e88c7 @ 32%
    static ImVec4 SeparatorColor();   // #2c3644 subtle divider lines
    static ImVec4 PanelAltColor();    // #19202a recessed input wells / log surfaces
    static ImVec4 HoverColor();       // #303c4b hovered list rows / ghost buttons
    static ImVec4 AccentTextColor();  // #7db1ee soft accent for labels on dark

    // Light theme switch: when enabled every accessor above returns the light palette values.
    // Default is the Godot dark theme (the values the unit tests pin).
    static bool IsLightTheme();
    static void SetLightTheme(bool light);

    // ---- personalization: accent color override (unset = default Godot blue) ----
    // When set, AccentColor/Hover/Active/Selection/AccentText all derive from this single RGB,
    // so every panel that reads the palette follows the user's choice automatically.
    static void SetAccentColor(const ImVec4& rgb);
    static void ClearAccentColor();
    static bool HasAccentOverride();
    // Hex "rrggbb" round-trip for user_settings.json ("accent_color"); "" = default palette.
    static std::string AccentColorHex();
    // Invalid hex logs a warning and falls back to the default palette; "" clears the override.
    static bool SetAccentColorHex(const std::string& hex);

    // ---- metrics ----
    static constexpr float kWindowRounding = 10.0f;
    static constexpr float kFrameRounding = 6.0f;
    static constexpr float kChildRounding = 8.0f;
    static constexpr float kGrabRounding = 6.0f;
    static constexpr float kTabRounding = 7.0f;
    static constexpr float kPanelPadding = 12.0f;
    static constexpr float kFramePaddingX = 9.0f;
    static constexpr float kFramePaddingY = 5.0f;
    static constexpr float kItemSpacingX = 8.0f;
    static constexpr float kItemSpacingY = 6.0f;
    static constexpr float kScrollbarSize = 12.0f;
    static constexpr float kFontSize = 15.0f; // ~13px Godot feel scaled for Windows DPI

    // Applies the theme to the current ImGui context (style metrics + colors). uiScale > 1
    // scales paddings/roundings for high-DPI displays.
    static void Apply(float uiScale = 1.0f);

    // Loads the preferred CJK-capable font (Noto Sans SC / Microsoft YaHei / SimHei fallback),
    // or the default ImGui font when none is available. Call once after ImGui::CreateContext.
    // Glyph coverage = common Chinese set + every character used by the zh-CN UI table.
    static void LoadFonts(float sizePixels = kFontSize);

    // Optional ASCII display font for large headings (welcome screen title); may be null.
    static ImFont* TitleFont();
};

} // namespace ge::editor::theme
