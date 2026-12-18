#include "editor/ui/Widgets.h"

#include "editor/theme/GodotTheme.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <string>

namespace ge::editor::ui {

using namespace ge::editor::theme;

namespace {

float UiUnit() {
    const float fs = ImGui::GetFontSize();
    return fs > 1.0f ? fs / 15.0f : 1.0f;
}

void Triangle(ImDrawList* dl, ImVec2 a, ImVec2 b, ImVec2 c, ImU32 col) {
    dl->AddTriangleFilled(a, b, c, col);
}

} // namespace

ImU32 ColorU32(const ImVec4& c, float alphaOverride) {
    auto ch = [](float v) -> unsigned {
        if (v < 0.0f) v = 0.0f;
        if (v > 1.0f) v = 1.0f;
        return static_cast<unsigned>(v * 255.0f + 0.5f);
    };
    const float a = alphaOverride >= 0.0f ? alphaOverride : c.w;
    return IM_COL32(ch(c.x), ch(c.y), ch(c.z), ch(a));
}

void DrawIcon(ImDrawList* dl, Icon icon, const ImVec2& c, float size, ImU32 col) {
    if (dl == nullptr || size <= 0.0f) return;
    const float r = size * 0.5f;
    const float t = std::max(1.4f, size * 0.1f);
    auto P = [&](float x, float y) { return ImVec2(c.x + x * r, c.y + y * r); };
    switch (icon) {
        case Icon::Folder:
            dl->AddRectFilled(P(-0.95f, -0.62f), P(-0.15f, -0.22f), col, r * 0.18f);
            dl->AddRectFilled(P(-0.95f, -0.42f), P(0.95f, 0.68f), col, r * 0.22f);
            break;
        case Icon::FolderOpen:
            dl->AddRectFilled(P(-0.95f, -0.62f), P(-0.15f, -0.22f), col, r * 0.18f);
            dl->AddRectFilled(P(-0.95f, -0.42f), P(0.88f, 0.62f), col, r * 0.2f);
            dl->AddLine(P(-0.55f, 0.1f), P(1.02f, 0.1f), IM_COL32(0, 0, 0, 90), t);
            break;
        case Icon::File: {
            dl->AddRect(P(-0.58f, -0.85f), P(0.58f, 0.85f), col, r * 0.16f, 0, t);
            dl->AddLine(P(-0.15f, -0.45f), P(0.28f, -0.45f), col, t);
            dl->AddLine(P(-0.15f, -0.1f), P(0.28f, -0.1f), col, t);
            dl->AddLine(P(-0.15f, 0.25f), P(0.28f, 0.25f), col, t);
            break;
        }
        case Icon::Script:
            dl->AddRect(P(-0.72f, -0.85f), P(0.72f, 0.85f), col, r * 0.16f, 0, t);
            dl->AddLine(P(-0.12f, -0.42f), P(-0.42f, -0.1f), col, t);
            dl->AddLine(P(-0.42f, -0.1f), P(-0.12f, 0.22f), col, t);
            dl->AddLine(P(0.12f, -0.42f), P(0.42f, -0.1f), col, t);
            dl->AddLine(P(0.42f, -0.1f), P(0.12f, 0.22f), col, t);
            dl->AddLine(P(0.05f, 0.5f), P(0.4f, 0.5f), col, t);
            break;
        case Icon::Scene: {
            const ImVec2 top = P(0.0f, -0.85f);
            const ImVec2 right = P(0.85f, 0.0f);
            const ImVec2 bottom = P(0.0f, 0.85f);
            const ImVec2 left = P(-0.85f, 0.0f);
            dl->AddLine(top, right, col, t);
            dl->AddLine(right, bottom, col, t);
            dl->AddLine(bottom, left, col, t);
            dl->AddLine(left, top, col, t);
            dl->AddCircleFilled(c, r * 0.28f, col);
            break;
        }
        case Icon::Blueprint:
            dl->AddRectFilled(P(-0.95f, -0.72f), P(-0.15f, -0.08f), col, r * 0.18f);
            dl->AddRectFilled(P(0.15f, 0.08f), P(0.95f, 0.72f), col, r * 0.18f);
            dl->AddLine(P(-0.55f, -0.05f), P(-0.55f, 0.42f), col, t);
            dl->AddLine(P(-0.55f, 0.42f), P(0.15f, 0.42f), col, t);
            break;
        case Icon::Shader:
            dl->AddLine(P(0.0f, -0.95f), P(0.0f, 0.95f), col, t);
            dl->AddLine(P(-0.95f, 0.0f), P(0.95f, 0.0f), col, t);
            dl->AddLine(P(-0.5f, -0.5f), P(-0.5f, -0.5f), col, t);
            dl->AddLine(P(0.48f, -0.52f), P(0.72f, -0.76f), col, t);
            dl->AddCircleFilled(c, r * 0.2f, col);
            break;
        case Icon::Material:
            dl->AddCircle(c, r * 0.82f, col, 0, t);
            dl->AddCircleFilled(P(-0.25f, -0.28f), r * 0.22f, col);
            break;
        case Icon::Image:
            dl->AddRect(P(-0.88f, -0.72f), P(0.88f, 0.72f), col, r * 0.16f, 0, t);
            dl->AddLine(P(-0.78f, 0.58f), P(-0.15f, -0.1f), col, t);
            dl->AddLine(P(-0.15f, -0.1f), P(0.22f, 0.28f), col, t);
            dl->AddLine(P(0.22f, 0.28f), P(0.48f, 0.02f), col, t);
            dl->AddLine(P(0.48f, 0.02f), P(0.8f, 0.46f), col, t);
            dl->AddCircleFilled(P(0.42f, -0.32f), r * 0.16f, col);
            break;
        case Icon::Audio:
            dl->AddRectFilled(P(-0.85f, -0.28f), P(-0.35f, 0.28f), col, r * 0.1f);
            Triangle(dl, P(-0.35f, -0.28f), P(0.08f, -0.68f), P(0.08f, 0.68f), col);
            dl->AddLine(P(0.32f, -0.35f), P(0.55f, -0.55f), col, t);
            dl->AddLine(P(0.42f, 0.0f), P(0.75f, 0.0f), col, t);
            dl->AddLine(P(0.32f, 0.35f), P(0.55f, 0.55f), col, t);
            break;
        case Icon::Play:
            Triangle(dl, P(-0.55f, -0.78f), P(0.78f, 0.0f), P(-0.55f, 0.78f), col);
            break;
        case Icon::Pause:
            dl->AddRectFilled(P(-0.62f, -0.72f), P(-0.18f, 0.72f), col, r * 0.12f);
            dl->AddRectFilled(P(0.18f, -0.72f), P(0.62f, 0.72f), col, r * 0.12f);
            break;
        case Icon::Stop:
            dl->AddRectFilled(P(-0.62f, -0.62f), P(0.62f, 0.62f), col, r * 0.16f);
            break;
        case Icon::Cursor: {
            const ImVec2 pts[7] = {P(-0.55f, -0.82f), P(0.55f, 0.1f), P(0.05f, 0.12f),
                                   P(0.32f, 0.78f), P(0.02f, 0.9f), P(-0.25f, 0.24f),
                                   P(-0.62f, 0.62f)};
            dl->AddConvexPolyFilled(pts, 7, col);
            break;
        }
        case Icon::Move:
            dl->AddLine(P(-0.75f, 0.0f), P(0.75f, 0.0f), col, t);
            dl->AddLine(P(0.0f, -0.75f), P(0.0f, 0.75f), col, t);
            Triangle(dl, P(0.95f, 0.0f), P(0.55f, -0.28f), P(0.55f, 0.28f), col);
            Triangle(dl, P(-0.95f, 0.0f), P(-0.55f, -0.28f), P(-0.55f, 0.28f), col);
            Triangle(dl, P(0.0f, -0.95f), P(-0.28f, -0.55f), P(0.28f, -0.55f), col);
            Triangle(dl, P(0.0f, 0.95f), P(-0.28f, 0.55f), P(0.28f, 0.55f), col);
            break;
        case Icon::Rotate:
            dl->PathArcTo(c, r * 0.68f, -2.5f, 1.15f, 18);
            dl->PathStroke(col, 0, t);
            Triangle(dl, P(0.62f, 0.22f), P(0.14f, 0.2f), P(0.42f, 0.64f), col);
            break;
        case Icon::Scale:
            dl->AddRect(P(-0.88f, -0.88f), P(-0.38f, -0.38f), col, r * 0.1f, 0, t);
            dl->AddRect(P(0.38f, 0.38f), P(0.88f, 0.88f), col, r * 0.1f, 0, t);
            dl->AddLine(P(-0.45f, -0.45f), P(0.62f, 0.62f), col, t);
            Triangle(dl, P(0.78f, 0.78f), P(0.24f, 0.62f), P(0.62f, 0.24f), col);
            break;
        case Icon::Plus:
            dl->AddLine(P(-0.7f, 0.0f), P(0.7f, 0.0f), col, t * 1.1f);
            dl->AddLine(P(0.0f, -0.7f), P(0.0f, 0.7f), col, t * 1.1f);
            break;
        case Icon::Trash:
            dl->AddLine(P(-0.72f, -0.45f), P(0.72f, -0.45f), col, t);
            dl->AddLine(P(-0.28f, -0.65f), P(0.28f, -0.65f), col, t);
            dl->AddLine(P(-0.5f, -0.45f), P(-0.42f, 0.72f), col, t);
            dl->AddLine(P(0.5f, -0.45f), P(0.42f, 0.72f), col, t);
            dl->AddLine(P(-0.42f, 0.72f), P(0.42f, 0.72f), col, t);
            dl->AddLine(P(-0.18f, -0.15f), P(-0.18f, 0.48f), col, t);
            dl->AddLine(P(0.18f, -0.15f), P(0.18f, 0.48f), col, t);
            break;
        case Icon::Save:
            dl->AddRect(P(-0.72f, -0.75f), P(0.72f, 0.75f), col, r * 0.16f, 0, t);
            dl->AddRectFilled(P(-0.35f, -0.75f), P(0.3f, -0.25f), col, r * 0.08f);
            dl->AddRect(P(-0.4f, 0.1f), P(0.4f, 0.72f), col, r * 0.08f, 0, t);
            break;
        case Icon::Search:
            dl->AddCircle(P(-0.15f, -0.15f), r * 0.55f, col, 0, t);
            dl->AddLine(P(0.25f, 0.25f), P(0.78f, 0.78f), col, t * 1.15f);
            break;
        case Icon::Refresh:
            dl->PathArcTo(c, r * 0.68f, -2.6f, -0.2f, 14);
            dl->PathStroke(col, 0, t);
            Triangle(dl, P(0.68f, -0.55f), P(0.3f, -0.72f), P(0.62f, -0.18f), col);
            dl->PathArcTo(c, r * 0.68f, 0.5f, 2.9f, 14);
            dl->PathStroke(col, 0, t);
            Triangle(dl, P(-0.68f, 0.55f), P(-0.3f, 0.72f), P(-0.62f, 0.18f), col);
            break;
        case Icon::Settings:
            dl->AddCircle(c, r * 0.35f, col, 0, t);
            for (int i = 0; i < 8; ++i) {
                const float a = static_cast<float>(i) * 3.14159265f * 0.25f;
                const ImVec2 a0(c.x + std::cos(a) * r * 0.58f, c.y + std::sin(a) * r * 0.58f);
                const ImVec2 a1(c.x + std::cos(a) * r * 0.9f, c.y + std::sin(a) * r * 0.9f);
                dl->AddLine(a0, a1, col, t * 1.3f);
            }
            break;
        case Icon::Up:
            dl->AddLine(P(-0.65f, 0.15f), P(0.0f, -0.5f), col, t * 1.1f);
            dl->AddLine(P(0.0f, -0.5f), P(0.65f, 0.15f), col, t * 1.1f);
            break;
        case Icon::Back:
            dl->AddLine(P(0.25f, -0.65f), P(-0.35f, 0.0f), col, t * 1.1f);
            dl->AddLine(P(-0.35f, 0.0f), P(0.25f, 0.65f), col, t * 1.1f);
            break;
        case Icon::Forward:
            dl->AddLine(P(-0.25f, -0.65f), P(0.35f, 0.0f), col, t * 1.1f);
            dl->AddLine(P(0.35f, 0.0f), P(-0.25f, 0.65f), col, t * 1.1f);
            break;
        case Icon::Home:
            dl->AddLine(P(-0.8f, 0.02f), P(0.0f, -0.72f), col, t);
            dl->AddLine(P(0.0f, -0.72f), P(0.8f, 0.02f), col, t);
            dl->AddLine(P(-0.55f, -0.08f), P(-0.55f, 0.72f), col, t);
            dl->AddLine(P(0.55f, -0.08f), P(0.55f, 0.72f), col, t);
            dl->AddLine(P(-0.55f, 0.72f), P(0.55f, 0.72f), col, t);
            dl->AddRect(P(-0.16f, 0.28f), P(0.16f, 0.72f), col, 0.0f, 0, t);
            break;
        case Icon::Check:
            dl->AddLine(P(-0.65f, 0.05f), P(-0.15f, 0.55f), col, t * 1.25f);
            dl->AddLine(P(-0.15f, 0.55f), P(0.7f, -0.55f), col, t * 1.25f);
            break;
        case Icon::Close:
            dl->AddLine(P(-0.6f, -0.6f), P(0.6f, 0.6f), col, t * 1.15f);
            dl->AddLine(P(0.6f, -0.6f), P(-0.6f, 0.6f), col, t * 1.15f);
            break;
        case Icon::Cube: {
            const ImVec2 top = P(0.0f, -0.85f);
            const ImVec2 ur = P(0.72f, -0.45f);
            const ImVec2 lr = P(0.72f, 0.45f);
            const ImVec2 bottom = P(0.0f, 0.85f);
            const ImVec2 ll = P(-0.72f, 0.45f);
            const ImVec2 ul = P(-0.72f, -0.45f);
            dl->AddLine(top, ur, col, t);
            dl->AddLine(ur, lr, col, t);
            dl->AddLine(lr, bottom, col, t);
            dl->AddLine(bottom, ll, col, t);
            dl->AddLine(ll, ul, col, t);
            dl->AddLine(ul, top, col, t);
            dl->AddLine(top, c, col, t);
            dl->AddLine(ur, P(0.0f, 0.0f), col, t);
            dl->AddLine(ll, P(0.0f, 0.0f), col, t);
            dl->AddLine(c, bottom, col, t);
            break;
        }
        case Icon::Terminal:
            dl->AddRect(P(-0.85f, -0.65f), P(0.85f, 0.65f), col, r * 0.16f, 0, t);
            dl->AddLine(P(-0.48f, -0.2f), P(-0.18f, 0.08f), col, t);
            dl->AddLine(P(-0.18f, 0.08f), P(-0.48f, 0.36f), col, t);
            dl->AddLine(P(0.05f, 0.38f), P(0.45f, 0.38f), col, t);
            break;
        case Icon::Sparkle:
            dl->AddLine(P(0.0f, -0.9f), P(0.0f, 0.9f), col, t);
            dl->AddLine(P(-0.9f, 0.0f), P(0.9f, 0.0f), col, t);
            dl->AddLine(P(-0.45f, -0.45f), P(0.45f, 0.45f), col, t * 0.7f);
            dl->AddLine(P(0.45f, -0.45f), P(-0.45f, 0.45f), col, t * 0.7f);
            dl->AddCircleFilled(c, r * 0.28f, col);
            break;
        case Icon::Info:
            dl->AddCircle(c, r * 0.82f, col, 0, t);
            dl->AddCircleFilled(P(0.0f, -0.38f), r * 0.13f, col);
            dl->AddLine(P(0.0f, -0.1f), P(0.0f, 0.45f), col, t);
            break;
        case Icon::Dot:
        default:
            dl->AddCircleFilled(c, r * 0.45f, col);
            break;
    }
}

bool IconTextButton(const char* id, Icon icon, const char* label, const ImVec2& sizeIn,
                    bool active, bool primary, bool danger, const char* tooltip) {
    ImGui::PushID(id);
    const float u = UiUnit();
    ImVec2 size = sizeIn;
    if (size.x <= 0.0f) size.x = std::max(1.0f, ImGui::GetContentRegionAvail().x);
    if (size.y <= 0.0f) size.y = ImGui::GetFrameHeight();
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const bool clicked = ImGui::InvisibleButton("##btn", size);
    const bool hovered = ImGui::IsItemHovered();
    const bool held = ImGui::IsItemActive();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 p2(p.x + size.x, p.y + size.y);
    const float rounding = 6.0f * u;

    ImVec4 fill = GodotTheme::PanelColor();
    ImVec4 text = GodotTheme::TextColor();
    ImVec4 border = GodotTheme::BorderColor();
    if (primary) {
        const ImVec4 base = held ? GodotTheme::AccentActive()
                                 : (hovered ? GodotTheme::AccentHover() : GodotTheme::AccentColor());
        fill = base;
        text = ImVec4(1.0f, 1.0f, 1.0f, 1.0f);
        border = base;
    } else if (danger) {
        const ImVec4 err = GodotTheme::ErrorColor();
        fill = (hovered || held) ? err : ImVec4(err.x, err.y, err.z, 0.22f);
        text = (hovered || held) ? ImVec4(1.0f, 1.0f, 1.0f, 1.0f) : err;
        border = ImVec4(err.x, err.y, err.z, 0.75f);
    } else if (active) {
        fill = ImVec4(GodotTheme::AccentColor().x, GodotTheme::AccentColor().y,
                      GodotTheme::AccentColor().z, hovered ? 0.34f : 0.24f);
        text = GodotTheme::TextColor();
        border = ImVec4(GodotTheme::AccentColor().x, GodotTheme::AccentColor().y,
                        GodotTheme::AccentColor().z, 0.85f);
    } else {
        fill = (hovered || held) ? GodotTheme::PanelHeaderColor() : GodotTheme::PanelColor();
        text = GodotTheme::TextColor();
        border = (hovered || held)
                     ? ImVec4(GodotTheme::AccentHover().x, GodotTheme::AccentHover().y,
                              GodotTheme::AccentHover().z, 0.8f)
                     : ImVec4(GodotTheme::BorderColor().x, GodotTheme::BorderColor().y,
                              GodotTheme::BorderColor().z, 0.9f);
    }
    dl->AddRectFilled(p, p2, ColorU32(fill), rounding);
    dl->AddRect(p, p2, ColorU32(border), rounding, 0, 1.0f * u);

    ImFont* font = ImGui::GetFont();
    const float fs = font != nullptr ? font->FontSize : 15.0f * u;
    const float iconSize = fs * 0.95f;
    const std::string labelText = label != nullptr ? std::string(label) : std::string();
    const float gap = labelText.empty() ? 0.0f : 6.0f * u;
    const float textW = labelText.empty() ? 0.0f : ImGui::CalcTextSize(labelText.c_str()).x;
    const float total = iconSize + gap + textW;
    const float startX = p.x + std::max(0.0f, (size.x - total) * 0.5f);
    const float cy = p.y + size.y * 0.5f;
    DrawIcon(dl, icon, ImVec2(startX + iconSize * 0.5f, cy), iconSize, ColorU32(text));
    if (!labelText.empty()) {
        dl->AddText(font, fs, ImVec2(startX + iconSize + gap, cy - fs * 0.5f), ColorU32(text),
                    labelText.c_str());
    }
    if (tooltip != nullptr && hovered) ImGui::SetTooltip("%s", tooltip);
    ImGui::PopID();
    return clicked;
}

bool IconOnlyButton(const char* id, Icon icon, const ImVec2& sizeIn, bool active,
                    const char* tooltip, bool primary) {
    return IconTextButton(id, icon, nullptr, sizeIn, active, primary, false, tooltip);
}

} // namespace ge::editor::ui
