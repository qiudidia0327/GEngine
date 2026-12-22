#include "editor/theme/GodotTheme.h"

#include "core/ErrorCode.h"
#include "log/Logger.h"
#include "platform/FileSystem.h"
#include "platform/Paths.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <set>
#include <string>
#include <vector>

// Build-time generated glyph set (scripts/collect_font_glyphs.py scans
// src/, assets/i18n/ and templates/ for every character that may be shown).
// The header is optional so a plain CMake configure without the generator
// still compiles (the runtime common + i18n sets remain as a fallback).
#if __has_include("font_glyphs_generated.h")
#include "font_glyphs_generated.h"
#define GE_HAS_GENERATED_GLYPHS 1
#endif

namespace ge::editor::theme {

namespace {
ImVec4 Hex(unsigned int rgb, float alpha = 1.0f) {
    return ImVec4(static_cast<float>((rgb >> 16) & 0xFF) / 255.0f,
                  static_cast<float>((rgb >> 8) & 0xFF) / 255.0f,
                  static_cast<float>(rgb & 0xFF) / 255.0f, alpha);
}

ImVec4 MixRgb(const ImVec4& a, const ImVec4& b, float t) {
    return ImVec4(a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, a.z + (b.z - a.z) * t, 1.0f);
}

ImVec4 WithAlpha(const ImVec4& c, float a) { return ImVec4(c.x, c.y, c.z, a); }

void AddUtf8Codepoints(const std::string& text, std::set<unsigned int>& out) {
    size_t i = 0;
    const size_t n = text.size();
    while (i < n) {
        const unsigned char c = static_cast<unsigned char>(text[i]);
        unsigned int cp = 0;
        size_t extra = 0;
        if (c < 0x80) {
            cp = c;
        } else if ((c & 0xE0) == 0xC0) {
            cp = c & 0x1Fu;
            extra = 1;
        } else if ((c & 0xF0) == 0xE0) {
            cp = c & 0x0Fu;
            extra = 2;
        } else if ((c & 0xF8) == 0xF0) {
            cp = c & 0x07u;
            extra = 3;
        } else {
            ++i;
            continue;
        }
        if (i + extra >= n) break;
        bool ok = true;
        for (size_t k = 1; k <= extra; ++k) {
            const unsigned char cc = static_cast<unsigned char>(text[i + k]);
            if ((cc & 0xC0) != 0x80) {
                ok = false;
                break;
            }
            cp = (cp << 6) | (cc & 0x3Fu);
        }
        if (ok && cp >= 0x20 && cp <= 0xFFFF) out.insert(cp);
        i += extra + 1;
    }
}

// Glyph set = common Chinese + all codepoints from assets/i18n/zh-CN.json + extra labels.
// The full-Chinese range has ~21k glyphs and blocks the first frame for seconds in Debug.
const ImWchar* UiGlyphRanges() {
    static std::vector<ImWchar> ranges;
    if (!ranges.empty()) return ranges.data();
    std::set<unsigned int> cps;
    AddUtf8Codepoints("，。！？：；、\u201c\u201d\u2018\u2019（）【】《》\u2026\u2014\u00b7\u00d7\u00f7\u2192\u2190\u2191\u2193", cps);
    ImFontAtlas* atlas = ImGui::GetIO().Fonts;
    const ImWchar* common = atlas != nullptr ? atlas->GetGlyphRangesChineseSimplifiedCommon() : nullptr;
    if (common != nullptr) {
        for (int i = 0; common[i] != 0; i += 2) {
            const unsigned int first = common[i];
            const unsigned int last = common[i + 1];
            if (last < first || last - first > 0x4000u) continue;
            for (unsigned int cp = first; cp <= last; ++cp) {
                if (cp <= 0xFFFFu) cps.insert(cp);
            }
        }
    }
    std::string zhText;
    if (fs::ReadTextFile(fs::JoinPath(paths::AssetsDir(), "i18n/zh-CN.json"), zhText)) {
        AddUtf8Codepoints(zhText, cps);
    }
    AddUtf8Codepoints(
        "本地离线可用默认模型权限确认复制设置导入资源导出游戏检查更新新手引导"
        "分辨率游戏引擎难点消失工程管理器欢迎启动最近工程模板创建打开返回"
        "网格视图选择移动旋转缩放播放暂停停止运行错误警告信息成功状态",
        cps);
#ifdef GE_HAS_GENERATED_GLYPHS
    // Every literal / i18n value / template metadata scanned at build time,
    // including rare characters (e.g. template descriptions) absent from the
    // 2500-character common table. ImWchar is 16-bit in this build, so skip
    // extension-B codepoints (>0xFFFF) which cannot be encoded.
    for (std::size_t i = 0; i < ge::editor::font_glyphs::kCodepointCount; ++i) {
        const unsigned int cp = ge::editor::font_glyphs::kCodepoints[i];
        if (cp >= 0x20 && cp <= 0xFFFFu) cps.insert(cp);
    }
#endif
    ranges.clear();
    auto it = cps.begin();
    while (it != cps.end()) {
        unsigned int first = *it;
        unsigned int last = first;
        ++it;
        while (it != cps.end() && *it == last + 1) {
            last = *it;
            ++it;
        }
        ranges.push_back(static_cast<ImWchar>(first));
        ranges.push_back(static_cast<ImWchar>(last));
    }
    ranges.push_back(0);
    return ranges.data();
}

ImFont* g_titleFont = nullptr;
bool g_lightTheme = false;
bool g_accentOverride = false;
ImVec4 g_accentRgb(0.306f, 0.533f, 0.780f, 1.0f);
} // namespace

bool GodotTheme::IsLightTheme() { return g_lightTheme; }
void GodotTheme::SetLightTheme(bool light) { g_lightTheme = light; }

ImVec4 GodotTheme::BaseColor() { return g_lightTheme ? Hex(0xe9edf3) : Hex(0x080c14); }
ImVec4 GodotTheme::PanelColor() { return g_lightTheme ? Hex(0xf7f9fc) : Hex(0x0d1420); }
ImVec4 GodotTheme::PanelHeaderColor() { return g_lightTheme ? Hex(0xe1e7f0) : Hex(0x152033); }
ImVec4 GodotTheme::AccentColor() {
    if (g_accentOverride) return g_accentRgb;
    return g_lightTheme ? Hex(0x1d7fa6) : Hex(0x39d3ff);
}
ImVec4 GodotTheme::AccentHover() {
    if (g_accentOverride) return MixRgb(g_accentRgb, ImVec4(1, 1, 1, 1), 0.18f);
    return g_lightTheme ? Hex(0x2c95bd) : Hex(0x63ddff);
}
ImVec4 GodotTheme::AccentActive() {
    if (g_accentOverride) return MixRgb(g_accentRgb, ImVec4(0, 0, 0, 1), 0.22f);
    return g_lightTheme ? Hex(0x166a8c) : Hex(0x1fb4e0);
}
ImVec4 GodotTheme::TextColor() { return g_lightTheme ? Hex(0x1d2633) : Hex(0xd7e2f0); }
ImVec4 GodotTheme::TextDimColor() { return g_lightTheme ? Hex(0x5c6b7e) : Hex(0x6b7a90); }
ImVec4 GodotTheme::BorderColor() { return g_lightTheme ? Hex(0xb9c4d2) : Hex(0x1e2a3d); }
ImVec4 GodotTheme::SuccessColor() { return g_lightTheme ? Hex(0x2f9e55) : Hex(0x3ddc97); }
ImVec4 GodotTheme::WarnColor() { return g_lightTheme ? Hex(0xb97a16) : Hex(0xffb454); }
ImVec4 GodotTheme::ErrorColor() { return g_lightTheme ? Hex(0xc7384a) : Hex(0xff5d6c); }
ImVec4 GodotTheme::SelectionColor() {
    if (g_accentOverride) return WithAlpha(g_accentRgb, g_lightTheme ? 0.24f : 0.32f);
    return g_lightTheme ? Hex(0x3b78bf, 0.22f) : Hex(0x4e88c7, 0.32f);
}
ImVec4 GodotTheme::SeparatorColor() { return g_lightTheme ? Hex(0xcfd8e4) : Hex(0x1e2a3d); }
ImVec4 GodotTheme::PanelAltColor() { return g_lightTheme ? Hex(0xeef2f8) : Hex(0x0b111b); }
ImVec4 GodotTheme::HoverColor() { return g_lightTheme ? Hex(0xe4eaf3) : Hex(0x17243a); }
ImVec4 GodotTheme::AccentTextColor() {
    if (g_accentOverride) {
        return g_lightTheme ? MixRgb(g_accentRgb, ImVec4(0, 0, 0, 1), 0.25f)
                            : MixRgb(g_accentRgb, ImVec4(1, 1, 1, 1), 0.32f);
    }
    return g_lightTheme ? Hex(0x166a8c) : Hex(0x7fe9ff);
}

void GodotTheme::SetAccentColor(const ImVec4& rgb) {
    g_accentRgb = ImVec4(std::clamp(rgb.x, 0.0f, 1.0f), std::clamp(rgb.y, 0.0f, 1.0f),
                         std::clamp(rgb.z, 0.0f, 1.0f), 1.0f);
    g_accentOverride = true;
}

void GodotTheme::ClearAccentColor() { g_accentOverride = false; }

bool GodotTheme::HasAccentOverride() { return g_accentOverride; }

std::string GodotTheme::AccentColorHex() {
    if (!g_accentOverride) return std::string();
    char buf[8];
    std::snprintf(buf, sizeof(buf), "%02x%02x%02x",
                  static_cast<int>(std::lround(g_accentRgb.x * 255.0f)),
                  static_cast<int>(std::lround(g_accentRgb.y * 255.0f)),
                  static_cast<int>(std::lround(g_accentRgb.z * 255.0f)));
    return std::string(buf);
}

bool GodotTheme::SetAccentColorHex(const std::string& hex) {
    std::string s = hex;
    if (!s.empty() && s[0] == '#') s.erase(0, 1);
    if (s.empty()) {
        ClearAccentColor();
        return true;
    }
    bool valid = s.size() == 6;
    unsigned int value = 0;
    for (char ch : s) {
        if (!std::isxdigit(static_cast<unsigned char>(ch))) {
            valid = false;
            break;
        }
        value = (value << 4) | static_cast<unsigned int>(std::isdigit(static_cast<unsigned char>(ch))
                                                             ? ch - '0'
                                                             : (std::tolower(static_cast<unsigned char>(ch)) - 'a' + 10));
    }
    if (!valid) {
        GE_WARNF("theme", ErrorCode::InvalidArgument,
                 "accent_color '%s' is not RRGGBB hex; using default palette", hex.c_str());
        ClearAccentColor();
        return false;
    }
    SetAccentColor(Hex(value));
    return true;
}

void GodotTheme::Apply(float uiScale) {
    ImGuiStyle& style = ImGui::GetStyle();
    // Apply() is called again on every theme/accent/ui-scale change. Reset to the ImGui
    // defaults first so scaling below is always derived from base metrics once and never
    // compounds across calls (notably WindowMinSize, which would otherwise grow with every
    // toggle and clamp the fixed-height toolbar/status bar into a huge dark overlay).
    style = ImGuiStyle();
    // Fixed-height chrome (44px toolbar, 24px status bar) is intentionally below ImGui's
    // 32px default minimum; use the smallest positive value ImGui accepts (it asserts >= 1)
    // so those windows are never clamped to a large dark overlay.
    style.WindowMinSize = ImVec2(1.0f, 1.0f);
    style.WindowRounding = kWindowRounding;
    style.ChildRounding = kChildRounding;
    style.PopupRounding = 8.0f;
    style.FrameRounding = kFrameRounding;
    style.GrabRounding = kGrabRounding;
    style.TabRounding = kTabRounding;
    style.ScrollbarRounding = 10.0f;
    style.WindowPadding = ImVec2(kPanelPadding, 8.0f);
    style.FramePadding = ImVec2(kFramePaddingX, kFramePaddingY);
    style.ItemSpacing = ImVec2(kItemSpacingX, kItemSpacingY);
    style.ItemInnerSpacing = ImVec2(6.0f, 5.0f);
    style.CellPadding = ImVec2(6.0f, 4.0f);
    style.ScrollbarSize = kScrollbarSize;
    style.GrabMinSize = 10.0f;
    style.IndentSpacing = 18.0f;
    style.WindowBorderSize = 1.0f;
    style.FrameBorderSize = 1.0f;
    style.PopupBorderSize = 1.0f;
    style.TabBorderSize = 0.0f;
    style.TabBarBorderSize = 0.0f;
    style.TabBarOverlineSize = 2.0f;
    style.DockingSeparatorSize = 4.0f;
    style.SeparatorTextBorderSize = 1.0f;
    style.SeparatorTextPadding = ImVec2(10.0f, 5.0f);
    style.DisabledAlpha = 0.45f;
    style.WindowTitleAlign = ImVec2(0.0f, 0.5f);
    // NOTE: do not raise WindowMinSize here — the fixed-height toolbar (44px) and status bar
    // (24px) windows are sized below it and ImGui would silently clamp them, covering the docks.

    ImVec4* colors = style.Colors;
    const bool light = g_lightTheme;
    colors[ImGuiCol_Text] = TextColor();
    colors[ImGuiCol_TextDisabled] = TextDimColor();
    const ImVec4 softBorder = BorderColor();
    colors[ImGuiCol_WindowBg] = PanelColor();
    colors[ImGuiCol_ChildBg] = ImVec4(0, 0, 0, 0);
    colors[ImGuiCol_PopupBg] =
        light ? ImVec4(PanelColor().x, PanelColor().y, PanelColor().z, 0.99f)
              : ImVec4(0.051f, 0.078f, 0.125f, 0.985f);
    colors[ImGuiCol_Border] = ImVec4(softBorder.x, softBorder.y, softBorder.z, light ? 0.80f : 0.72f);
    colors[ImGuiCol_FrameBg] = PanelAltColor();
    colors[ImGuiCol_FrameBgHovered] = light ? Hex(0xe3eaf4) : Hex(0x12203a);
    colors[ImGuiCol_FrameBgActive] = light ? Hex(0xd3deec) : Hex(0x162842);
    colors[ImGuiCol_TitleBg] = BaseColor();
    colors[ImGuiCol_TitleBgActive] = PanelHeaderColor();
    colors[ImGuiCol_TitleBgCollapsed] = BaseColor();
    colors[ImGuiCol_MenuBarBg] = BaseColor();
    colors[ImGuiCol_ScrollbarBg] = ImVec4(0, 0, 0, 0);
    colors[ImGuiCol_ScrollbarGrab] = light ? Hex(0xb3bed0) : Hex(0x223149);
    colors[ImGuiCol_ScrollbarGrabHovered] = light ? Hex(0x9aa9bf) : Hex(0x314866);
    colors[ImGuiCol_ScrollbarGrabActive] = AccentColor();
    colors[ImGuiCol_CheckMark] = AccentHover();
    colors[ImGuiCol_SliderGrab] = AccentColor();
    colors[ImGuiCol_SliderGrabActive] = AccentHover();
    colors[ImGuiCol_Button] = PanelHeaderColor();
    colors[ImGuiCol_ButtonHovered] = AccentHover();
    colors[ImGuiCol_ButtonActive] = AccentActive();
    colors[ImGuiCol_Header] = SelectionColor();
    colors[ImGuiCol_HeaderHovered] = light ? ImVec4(0.86f, 0.90f, 0.95f, 0.95f)
                                           : ImVec4(HoverColor().x, HoverColor().y, HoverColor().z, 0.90f);
    colors[ImGuiCol_HeaderActive] = AccentActive();
    colors[ImGuiCol_Separator] = SeparatorColor();
    colors[ImGuiCol_SeparatorHovered] = AccentHover();
    colors[ImGuiCol_SeparatorActive] = AccentActive();
    colors[ImGuiCol_ResizeGrip] = ImVec4(AccentColor().x, AccentColor().y, AccentColor().z, 0.25f);
    colors[ImGuiCol_ResizeGripHovered] = AccentHover();
    colors[ImGuiCol_ResizeGripActive] = AccentActive();
    colors[ImGuiCol_Tab] = BaseColor();
    colors[ImGuiCol_TabHovered] = PanelHeaderColor();
    colors[ImGuiCol_TabSelected] = PanelColor();
    colors[ImGuiCol_TabDimmed] = BaseColor();
    colors[ImGuiCol_TabDimmedSelected] = PanelColor();
    colors[ImGuiCol_TabSelectedOverline] = AccentColor();
    colors[ImGuiCol_TabDimmedSelectedOverline] = ImVec4(AccentColor().x, AccentColor().y, AccentColor().z, 0.65f);
    colors[ImGuiCol_DockingPreview] = ImVec4(AccentColor().x, AccentColor().y, AccentColor().z, 0.6f);
    colors[ImGuiCol_DockingEmptyBg] = BaseColor();
    colors[ImGuiCol_DragDropTarget] = AccentHover();
    colors[ImGuiCol_TextSelectedBg] = SelectionColor();
    colors[ImGuiCol_NavCursor] = AccentColor();
    colors[ImGuiCol_ModalWindowDimBg] = light ? ImVec4(0.1f, 0.13f, 0.18f, 0.28f) : ImVec4(0, 0, 0, 0.55f);
    colors[ImGuiCol_TableHeaderBg] = PanelHeaderColor();
    colors[ImGuiCol_TableRowBg] = ImVec4(0, 0, 0, 0);
    colors[ImGuiCol_TableRowBgAlt] =
        light ? ImVec4(0.0f, 0.0f, 0.0f, 0.022f) : ImVec4(1, 1, 1, 0.028f);
    colors[ImGuiCol_TableBorderStrong] = BorderColor();
    colors[ImGuiCol_TableBorderLight] = SeparatorColor();
    colors[ImGuiCol_PlotHistogram] = AccentColor();
    colors[ImGuiCol_PlotHistogramHovered] = AccentHover();

    if (uiScale > 0.0f && uiScale != 1.0f) {
        style.ScaleAllSizes(uiScale);
    }
}

ImFont* GodotTheme::TitleFont() { return g_titleFont; }

void GodotTheme::LoadFonts(float sizePixels) {
    ImGuiIO& io = ImGui::GetIO();
    io.Fonts->Clear();
    g_titleFont = nullptr;
    const ImWchar* ranges = UiGlyphRanges();
    const char* candidates[] = {
        "C:/Windows/Fonts/NotoSansSC-Regular.otf",
        "C:/Windows/Fonts/msyh.ttc",
        "C:/Windows/Fonts/simhei.ttf",
        "C:/Windows/Fonts/simsun.ttc",
    };
    std::string chosen;
    const std::string projectFont =
        fs::JoinPath(paths::AssetsDir(), "fonts/NotoSansSC-Regular.otf");
    if (fs::Exists(projectFont)) chosen = projectFont;
    if (chosen.empty()) {
        for (const char* path : candidates) {
            if (fs::Exists(path)) {
                chosen = path;
                break;
            }
        }
    }
    auto addFont = [&](const std::string& path, float px, const ImWchar* glyphRanges) -> ImFont* {
        ImFontConfig cfg;
        cfg.OversampleH = 1;
        cfg.OversampleV = 1;
        cfg.PixelSnapH = true;
        return io.Fonts->AddFontFromFileTTF(path.c_str(), px, &cfg, glyphRanges);
    };
    if (!chosen.empty()) {
        if (addFont(chosen, sizePixels, ranges) != nullptr) {
            GE_INFOF("editor", ErrorCode::Ok, "UI font loaded: %s (%.0f px)", chosen.c_str(),
                     sizePixels);
            // Large headings use the full glyph range too, so a Chinese title
            // never renders as '?'. (The ASCII wordmark is unchanged visually.)
            g_titleFont = addFont(chosen, sizePixels * 2.1f, ranges);
            return;
        }
    }
    io.Fonts->AddFontDefault();
    GE_WARN("editor", ErrorCode::Ok, "No CJK UI font found; using ImGui default font");
}

} // namespace ge::editor::theme
