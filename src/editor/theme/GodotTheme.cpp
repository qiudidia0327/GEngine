#include "editor/theme/GodotTheme.h"

#include "core/ErrorCode.h"
#include "log/Logger.h"
#include "platform/FileSystem.h"
#include "platform/Paths.h"

namespace ge::editor::theme {

namespace {
ImVec4 Hex(unsigned int rgb, float alpha = 1.0f) {
    return ImVec4(static_cast<float>((rgb >> 16) & 0xFF) / 255.0f,
                  static_cast<float>((rgb >> 8) & 0xFF) / 255.0f,
                  static_cast<float>(rgb & 0xFF) / 255.0f, alpha);
}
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

void GodotTheme::Apply() {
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
    style.FrameBorderSize = 0.0f;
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
    colors[ImGuiCol_TabHovered] = AccentHover();
    colors[ImGuiCol_TabSelected] = PanelHeaderColor();
    colors[ImGuiCol_TabDimmed] = BaseColor();
    colors[ImGuiCol_TabDimmedSelected] = PanelColor();
    colors[ImGuiCol_DockingPreview] = ImVec4(AccentColor().x, AccentColor().y, AccentColor().z, 0.6f);
    colors[ImGuiCol_DockingEmptyBg] = BaseColor();
    colors[ImGuiCol_TextSelectedBg] = SelectionColor();
    colors[ImGuiCol_NavHighlight] = AccentColor();
}

void GodotTheme::LoadFonts(float sizePixels) {
    ImGuiIO& io = ImGui::GetIO();
    io.Fonts->Clear();
    const char* candidates[] = {
        "C:/Windows/Fonts/NotoSansSC-Regular.otf",
        "C:/Windows/Fonts/msyh.ttc",
        "C:/Windows/Fonts/simhei.ttf",
        "C:/Windows/Fonts/simsun.ttc",
    };
    // Project-provided font first. Use the common Chinese glyph set (~2500 glyphs) instead of
    // the full set (~21k glyphs): rasterizing the full set blocks the first frame for seconds
    // in Debug builds.
    const std::string projectFont =
        fs::JoinPath(paths::AssetsDir(), "fonts/NotoSansSC-Regular.otf");
    if (fs::Exists(projectFont)) {
        ImFontConfig cfg;
        cfg.OversampleH = 2;
        if (io.Fonts->AddFontFromFileTTF(projectFont.c_str(), sizePixels, &cfg,
                                         io.Fonts->GetGlyphRangesChineseSimplifiedCommon()) != nullptr) {
            GE_INFOF("editor", ErrorCode::Ok, "UI font loaded: %s", projectFont.c_str());
            return;
        }
    }
    for (const char* path : candidates) {
        if (!fs::Exists(path)) continue;
        ImFontConfig cfg;
        cfg.OversampleH = 2;
        if (io.Fonts->AddFontFromFileTTF(path, sizePixels, &cfg,
                                         io.Fonts->GetGlyphRangesChineseSimplifiedCommon()) != nullptr) {
            GE_INFOF("editor", ErrorCode::Ok, "UI font loaded: %s", path);
            return;
        }
    }
    io.Fonts->AddFontDefault();
    GE_WARN("editor", ErrorCode::Ok, "No CJK UI font found; using ImGui default font");
}

} // namespace ge::editor::theme
