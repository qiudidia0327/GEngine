#include "editor/theme/GodotTheme.h"

#include "core/ErrorCode.h"
#include "log/Logger.h"
#include "platform/FileSystem.h"
#include "platform/Paths.h"

#include <cstdint>
#include <set>
#include <string>
#include <vector>

namespace ge::editor::theme {

namespace {
ImVec4 Hex(unsigned int rgb, float alpha = 1.0f) {
    return ImVec4(static_cast<float>((rgb >> 16) & 0xFF) / 255.0f,
                  static_cast<float>((rgb >> 8) & 0xFF) / 255.0f,
                  static_cast<float>(rgb & 0xFF) / 255.0f, alpha);
}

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
} // namespace

ImVec4 GodotTheme::BaseColor() { return Hex(0x1b2027); }
ImVec4 GodotTheme::PanelColor() { return Hex(0x232a33); }
ImVec4 GodotTheme::PanelHeaderColor() { return Hex(0x2a323d); }
ImVec4 GodotTheme::AccentColor() { return Hex(0x4e88c7); }
ImVec4 GodotTheme::AccentHover() { return Hex(0x5e97d6); }
ImVec4 GodotTheme::AccentActive() { return Hex(0x3f76b3); }
ImVec4 GodotTheme::TextColor() { return Hex(0xd5dde8); }
ImVec4 GodotTheme::TextDimColor() { return Hex(0x8c98a9); }
ImVec4 GodotTheme::BorderColor() { return Hex(0x12161c); }
ImVec4 GodotTheme::SuccessColor() { return Hex(0x6fbf73); }
ImVec4 GodotTheme::WarnColor() { return Hex(0xe0b04a); }
ImVec4 GodotTheme::ErrorColor() { return Hex(0xe06c75); }
ImVec4 GodotTheme::SelectionColor() { return Hex(0x4e88c7, 0.35f); }
ImVec4 GodotTheme::SeparatorColor() { return Hex(0x1e242c); }

void GodotTheme::Apply(float uiScale) {
    ImGuiStyle& style = ImGui::GetStyle();
    style.WindowRounding = kWindowRounding;
    style.FrameRounding = kFrameRounding;
    style.ChildRounding = kChildRounding;
    style.GrabRounding = kGrabRounding;
    style.TabRounding = kTabRounding;
    style.WindowPadding = ImVec2(kPanelPadding, kPanelPadding);
    style.FramePadding = ImVec2(kFramePaddingX, kFramePaddingY);
    style.ItemSpacing = ImVec2(kItemSpacingX, kItemSpacingY);
    style.ScrollbarSize = kScrollbarSize;
    style.WindowBorderSize = 1.0f;
    style.FrameBorderSize = 1.0f;
    style.PopupBorderSize = 1.0f;
    style.TabBorderSize = 0.0f;
    style.TabBarBorderSize = 0.0f;
    style.TabBarOverlineSize = 2.0f;
    style.DockingSeparatorSize = 2.0f;
    style.SeparatorTextBorderSize = 1.0f;
    style.IndentSpacing = 16.0f;

    ImVec4* colors = style.Colors;
    colors[ImGuiCol_Text] = TextColor();
    colors[ImGuiCol_TextDisabled] = TextDimColor();
    colors[ImGuiCol_WindowBg] = PanelColor();
    colors[ImGuiCol_ChildBg] = ImVec4(0, 0, 0, 0);
    colors[ImGuiCol_PopupBg] = PanelHeaderColor();
    colors[ImGuiCol_Border] = BorderColor();
    colors[ImGuiCol_FrameBg] = BaseColor();
    colors[ImGuiCol_FrameBgHovered] = PanelHeaderColor();
    colors[ImGuiCol_FrameBgActive] = AccentColor();
    colors[ImGuiCol_TitleBg] = BaseColor();
    colors[ImGuiCol_TitleBgActive] = PanelHeaderColor();
    colors[ImGuiCol_TitleBgCollapsed] = BaseColor();
    colors[ImGuiCol_MenuBarBg] = BaseColor();
    colors[ImGuiCol_ScrollbarBg] = BaseColor();
    colors[ImGuiCol_ScrollbarGrab] = PanelHeaderColor();
    colors[ImGuiCol_ScrollbarGrabHovered] = AccentHover();
    colors[ImGuiCol_ScrollbarGrabActive] = AccentActive();
    colors[ImGuiCol_CheckMark] = AccentColor();
    colors[ImGuiCol_SliderGrab] = AccentColor();
    colors[ImGuiCol_SliderGrabActive] = AccentActive();
    colors[ImGuiCol_Button] = PanelHeaderColor();
    colors[ImGuiCol_ButtonHovered] = AccentHover();
    colors[ImGuiCol_ButtonActive] = AccentActive();
    colors[ImGuiCol_Header] = SelectionColor();
    colors[ImGuiCol_HeaderHovered] = ImVec4(AccentHover().x, AccentHover().y, AccentHover().z, 0.45f);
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
    colors[ImGuiCol_TabDimmed] = ImVec4(BaseColor().x, BaseColor().y, BaseColor().z, 0.85f);
    colors[ImGuiCol_TabDimmedSelected] = PanelHeaderColor();
    colors[ImGuiCol_TabSelectedOverline] = AccentColor();
    colors[ImGuiCol_TabDimmedSelectedOverline] = ImVec4(AccentColor().x, AccentColor().y, AccentColor().z, 0.5f);
    colors[ImGuiCol_DockingPreview] = ImVec4(AccentColor().x, AccentColor().y, AccentColor().z, 0.6f);
    colors[ImGuiCol_DockingEmptyBg] = BaseColor();
    colors[ImGuiCol_TextSelectedBg] = SelectionColor();
    colors[ImGuiCol_NavCursor] = AccentColor();
    colors[ImGuiCol_TableHeaderBg] = PanelHeaderColor();
    colors[ImGuiCol_TableRowBg] = ImVec4(0, 0, 0, 0);
    colors[ImGuiCol_TableRowBgAlt] = ImVec4(1, 1, 1, 0.025f);
    colors[ImGuiCol_TableBorderStrong] = BorderColor();
    colors[ImGuiCol_TableBorderLight] = SeparatorColor();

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
            // ASCII-only display font for large headings (tiny atlas footprint).
            g_titleFont = addFont(chosen, sizePixels * 2.1f, nullptr);
            return;
        }
    }
    io.Fonts->AddFontDefault();
    GE_WARN("editor", ErrorCode::Ok, "No CJK UI font found; using ImGui default font");
}

} // namespace ge::editor::theme
