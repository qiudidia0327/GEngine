#include "editor/ui/Widgets.h"

#include "editor/shell/EditorContext.h"
#include "editor/theme/GodotTheme.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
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

float SmoothFactor(const char* key, bool target, float speed) {
    const ImGuiID id = ImGui::GetID(key);
    const float goal = target ? 1.0f : 0.0f;
    if (std::getenv("GE_REDUCED_MOTION") != nullptr) {
        ImGui::GetStateStorage()->SetFloat(id, goal);
        return goal;
    }
    float dt = ImGui::GetIO().DeltaTime;
    if (!(dt > 0.0f)) dt = 1.0f / 60.0f;
    dt = std::min(dt, 0.05f);
    ImGuiStorage* storage = ImGui::GetStateStorage();
    float value = storage->GetFloat(id, goal);
    value += (goal - value) * (1.0f - std::exp(-speed * dt));
    if (std::fabs(goal - value) < 0.002f) value = goal;
    storage->SetFloat(id, value);
    return value;
}

float EaseOutCubic(float t) {
    t = std::clamp(t, 0.0f, 1.0f);
    const float inv = 1.0f - t;
    return 1.0f - inv * inv * inv;
}

std::string StableWindowTitle(const std::string& visibleTitle, const char* stableId) {
    if (stableId == nullptr || stableId[0] == '\0') return visibleTitle;
    return visibleTitle + "###" + stableId;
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
            dl->AddCircleFilled(c, r * 0.45f, col);
            break;
        case Icon::Pin:
            // Push pin: round head, collar plate and needle. Readable at 14-16 px.
            dl->AddCircleFilled(P(0.0f, -0.42f), r * 0.38f, col, 16);
            dl->AddRectFilled(P(-0.5f, -0.12f), P(0.5f, 0.14f), col, r * 0.12f);
            dl->AddLine(P(0.0f, 0.14f), P(0.0f, 0.92f), col, t * 1.25f);
            break;
        case Icon::More:
            // Three horizontal dots (overflow menu).
            for (int i = -1; i <= 1; ++i) {
                dl->AddCircleFilled(P(static_cast<float>(i) * 0.52f, 0.0f), r * 0.16f, col, 16);
            }
            break;
        case Icon::Film:
            // Film strip: rounded frame, perforations and a play triangle.
            dl->AddRect(P(-0.92f, -0.78f), P(0.92f, 0.78f), col, r * 0.14f, 0, t);
            for (int i = -1; i <= 1; ++i) {
                const float x = static_cast<float>(i) * 0.52f;
                dl->AddRectFilled(P(x - 0.12f, -0.66f), P(x + 0.12f, -0.48f), col, r * 0.04f);
                dl->AddRectFilled(P(x - 0.12f, 0.48f), P(x + 0.12f, 0.66f), col, r * 0.04f);
            }
            Triangle(dl, P(-0.18f, -0.30f), P(0.34f, 0.0f), P(-0.18f, 0.30f), col);
            break;
        case Icon::Wave: {
            // Audio waveform: polyline across the middle.
            const float pts[9][2] = {{-0.85f, 0.0f}, {-0.62f, -0.34f}, {-0.40f, 0.30f},
                                     {-0.18f, -0.52f}, {0.04f, 0.46f},  {0.26f, -0.28f},
                                     {0.48f, 0.22f},  {0.68f, -0.14f}, {0.85f, 0.0f}};
            for (int i = 0; i < 8; ++i) {
                dl->AddLine(P(pts[i][0], pts[i][1]), P(pts[i + 1][0], pts[i + 1][1]), col, t * 1.2f);
            }
            break;
        }
        case Icon::Grid:
            // 3x3 tile grid. NOTE: the inner loop variable must not be named `col`, or it
            // shadows the ImU32 color parameter and renders every rect as a near-black pixel.
            for (int row = 0; row < 3; ++row) {
                for (int cell = 0; cell < 3; ++cell) {
                    const float x0 = -0.82f + cell * 0.58f;
                    const float y0 = -0.82f + row * 0.58f;
                    dl->AddRectFilled(P(x0 + 0.06f, y0 + 0.06f), P(x0 + 0.36f, y0 + 0.36f), col,
                                      r * 0.08f);
                }
            }
            break;
        case Icon::Map: {
            // Folded three-panel map with a location pin — readable at toolbar/card sizes.
            const ImVec2 p0(-0.90f, -0.52f);
            const ImVec2 p1(-0.32f, -0.72f);
            const ImVec2 p2(0.30f, -0.52f);
            const ImVec2 p3(0.90f, -0.72f);
            const ImVec2 p4(0.90f, 0.52f);
            const ImVec2 p5(0.30f, 0.72f);
            const ImVec2 p6(-0.32f, 0.52f);
            const ImVec2 p7(-0.90f, 0.72f);
            dl->AddQuadFilled(P(p0.x, p0.y), P(p1.x, p1.y), P(p6.x, p6.y), P(p7.x, p7.y), col);
            dl->AddQuadFilled(P(p1.x, p1.y), P(p2.x, p2.y), P(p5.x, p5.y), P(p6.x, p6.y),
                              col);
            dl->AddQuadFilled(P(p2.x, p2.y), P(p3.x, p3.y), P(p4.x, p4.y), P(p5.x, p5.y),
                              col);
            dl->AddLine(P(p1.x, p1.y), P(p1.x, p6.y), IM_COL32(11, 15, 24, 95), t * 0.8f);
            dl->AddLine(P(p2.x, p2.y), P(p2.x, p5.y), IM_COL32(11, 15, 24, 95), t * 0.8f);
            // pin cutout
            dl->AddCircleFilled(P(0.18f, -0.02f), r * 0.30f, IM_COL32(11, 15, 24, 235), 20);
            dl->AddCircleFilled(P(0.18f, -0.02f), r * 0.13f, col, 16);
            break;
        }
        default:
            dl->AddCircleFilled(c, r * 0.45f, col);
            break;
    }
}

bool IconTextButton(const char* id, Icon icon, const char* label, const ImVec2& sizeIn,
                    bool active, bool primary, bool danger, const char* tooltip, bool flat) {
    ImGui::PushID(id);
    const float u = UiUnit();
    ImVec2 size = sizeIn;
    if (size.x <= 0.0f) size.x = std::max(1.0f, ImGui::GetContentRegionAvail().x);
    if (size.y <= 0.0f) size.y = ImGui::GetFrameHeight();
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const bool clicked = ImGui::InvisibleButton("##btn", size);
    // BeginDisabled() only modulates ImGui's own style alpha; honor it for our raw draw-list
    // painting too so disabled buttons visibly recede instead of looking clickable.
    const float alphaMul = std::clamp(ImGui::GetStyle().Alpha, 0.0f, 1.0f);
    const bool hovered = alphaMul > 0.99f && ImGui::IsItemHovered();
    const bool held = alphaMul > 0.99f && ImGui::IsItemActive();
    const float hv = SmoothFactor("##btn_hover", hovered || held, 20.0f);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 p2(p.x + size.x, p.y + size.y);
    const float rounding = 7.0f * u;
    auto mix = [](const ImVec4& a, const ImVec4& b, float t) {
        return ImVec4(a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t,
                      a.z + (b.z - a.z) * t, a.w + (b.w - a.w) * t);
    };

    ImVec4 fill = GodotTheme::PanelColor();
    ImVec4 text = GodotTheme::TextColor();
    ImVec4 border = GodotTheme::BorderColor();
    if (primary) {
        const ImVec4 base = held ? GodotTheme::AccentActive()
                                 : (hovered ? GodotTheme::AccentHover() : GodotTheme::AccentColor());
        fill = base;
        text = ImVec4(1.0f, 1.0f, 1.0f, 1.0f);
        border = ImVec4(base.x * 1.08f, base.y * 1.08f, base.z * 1.08f, 1.0f);
    } else if (danger) {
        const ImVec4 err = GodotTheme::ErrorColor();
        if (flat) {
            fill = ImVec4(err.x, err.y, err.z, 0.05f + hv * 0.16f);
            text = mix(ImVec4(err.x, err.y, err.z, 0.95f), ImVec4(1.0f, 1.0f, 1.0f, 1.0f), hv);
            border = ImVec4(err.x, err.y, err.z, hv * 0.45f);
        } else {
            fill = (hovered || held) ? err : ImVec4(err.x, err.y, err.z, 0.16f);
            text = (hovered || held) ? ImVec4(1.0f, 1.0f, 1.0f, 1.0f) : err;
            border = ImVec4(err.x, err.y, err.z, hovered || held ? 0.95f : 0.55f);
        }
    } else if (active) {
        const ImVec4 ac = GodotTheme::AccentColor();
        if (flat) {
            fill = ImVec4(ac.x, ac.y, ac.z, 0.14f + hv * 0.07f);
            text = GodotTheme::TextColor();
            border = ImVec4(ac.x, ac.y, ac.z, 0.28f + hv * 0.25f);
        } else {
            fill = ImVec4(ac.x, ac.y, ac.z, hovered ? 0.34f : 0.22f);
            text = GodotTheme::TextColor();
            border = ImVec4(ac.x, ac.y, ac.z, hovered ? 1.0f : 0.85f);
        }
    } else if (flat) {
        fill = ImVec4(GodotTheme::HoverColor().x, GodotTheme::HoverColor().y,
                     GodotTheme::HoverColor().z, hv * 0.85f);
        text = mix(GodotTheme::TextDimColor(), GodotTheme::TextColor(), hv);
        border = ImVec4(GodotTheme::AccentColor().x, GodotTheme::AccentColor().y,
                        GodotTheme::AccentColor().z, hv * 0.35f);
    } else {
        fill = mix(GodotTheme::PanelColor(), GodotTheme::HoverColor(), hv);
        text = GodotTheme::TextColor();
        const ImVec4 accentHover = GodotTheme::AccentHover();
        border = mix(GodotTheme::BorderColor(),
                     ImVec4(accentHover.x, accentHover.y, accentHover.z, 0.85f), hv);
    }
    fill.w *= alphaMul;
    text.w *= alphaMul;
    border.w *= alphaMul;
    dl->AddRectFilled(p, p2, ColorU32(fill), rounding);
    if (primary && alphaMul > 0.99f) {
        // Soft top gloss for a tactile, slightly raised primary button.
        dl->AddLine(ImVec2(p.x + rounding, p.y + 1.0f * u), ImVec2(p2.x - rounding, p.y + 1.0f * u),
                    IM_COL32(255, 255, 255, hovered ? 80 : 48), 1.2f * u);
    }
    if (!flat || border.w > 0.001f) {
        dl->AddRect(p, p2, ColorU32(border), rounding, 0, 1.0f * u);
    }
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
                    const char* tooltip, bool primary, bool flat) {
    return IconTextButton(id, icon, nullptr, sizeIn, active, primary, false, tooltip, flat);
}

bool TabButton(const char* id, Icon icon, const char* label, const ImVec2& sizeIn, bool active,
               const char* tooltip) {
    ImGui::PushID(id);
    const float u = UiUnit();
    ImVec2 size = sizeIn;
    if (size.x <= 0.0f) size.x = std::max(1.0f, ImGui::GetContentRegionAvail().x);
    if (size.y <= 0.0f) size.y = ImGui::GetFrameHeight();
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const bool clicked = ImGui::InvisibleButton("##tab", size);
    const float alphaMul = std::clamp(ImGui::GetStyle().Alpha, 0.0f, 1.0f);
    const bool hovered = alphaMul > 0.99f && ImGui::IsItemHovered();
    const float hv = SmoothFactor("##tab_hover", hovered || active, 20.0f);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 p2(p.x + size.x, p.y + size.y);
    const float rounding = 8.0f * u;
    if (hv > 0.01f && alphaMul > 0.01f) {
        const ImVec4 hc = GodotTheme::HoverColor();
        dl->AddRectFilled(p, p2, ColorU32(ImVec4(hc.x, hc.y, hc.z, hv * (active ? 0.0f : 0.55f) * alphaMul)),
                          rounding);
    }
    const ImVec4 dim = GodotTheme::TextDimColor();
    const ImVec4 bright = GodotTheme::TextColor();
    const ImVec4 text = active ? GodotTheme::AccentTextColor()
                               : ImVec4(dim.x + (bright.x - dim.x) * hv,
                                        dim.y + (bright.y - dim.y) * hv,
                                        dim.z + (bright.z - dim.z) * hv,
                                        dim.w + (bright.w - dim.w) * hv);
    const ImVec4 t2 = ImVec4(text.x, text.y, text.z, text.w * alphaMul);
    ImFont* font = ImGui::GetFont();
    const float fs = font != nullptr ? font->FontSize : 15.0f * u;
    const float iconSize = fs * 0.95f;
    const std::string labelText = label != nullptr ? std::string(label) : std::string();
    const float gap = labelText.empty() ? 0.0f : 6.0f * u;
    const float textW = labelText.empty() ? 0.0f : ImGui::CalcTextSize(labelText.c_str()).x;
    const float total = iconSize + gap + textW;
    const float startX = p.x + std::max(0.0f, (size.x - total) * 0.5f);
    const float cy = p.y + size.y * 0.5f;
    DrawIcon(dl, icon, ImVec2(startX + iconSize * 0.5f, cy), iconSize, ColorU32(t2));
    if (!labelText.empty()) {
        dl->AddText(font, fs, ImVec2(startX + iconSize + gap, cy - fs * 0.5f), ColorU32(t2),
                    labelText.c_str());
    }
    if (tooltip != nullptr && hovered) ImGui::SetTooltip("%s", tooltip);
    ImGui::PopID();
    return clicked;
}

bool ToggleSwitch(const char* id, const char* label, bool* value, const char* tooltip) {
    if (value == nullptr) return false;
    ImGui::PushID(id);
    const float u = UiUnit();
    const float fs = ImGui::GetFontSize();
    const float alphaMul = std::clamp(ImGui::GetStyle().Alpha, 0.0f, 1.0f);
    const float trackW = 34.0f * u;
    const float trackH = 18.0f * u;
    const std::string labelText = label != nullptr ? std::string(label) : std::string();
    const float labelW = labelText.empty() ? 0.0f : ImGui::CalcTextSize(labelText.c_str()).x;
    const float gap = labelText.empty() ? 0.0f : 8.0f * u;
    const float rowH = std::max(ImGui::GetFrameHeight(), trackH + 6.0f * u);
    const ImVec2 size(trackW + gap + labelW, rowH);
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const bool clicked = ImGui::InvisibleButton("##toggle", size);
    const bool hovered = alphaMul > 0.99f && ImGui::IsItemHovered();
    if (clicked) *value = !*value;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const float cy = p.y + rowH * 0.5f;
    const ImVec2 tmin(p.x, cy - trackH * 0.5f);
    const ImVec2 tmax(p.x + trackW, cy + trackH * 0.5f);
    const float rounding = trackH * 0.5f;
    const ImVec4 ac = GodotTheme::AccentColor();
    const float onT = SmoothFactor("##toggle_anim", *value, 22.0f);
    auto mix4 = [](const ImVec4& a, const ImVec4& b, float t) {
        return ImVec4(a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t,
                      a.z + (b.z - a.z) * t, a.w + (b.w - a.w) * t);
    };
    const ImVec4 onFill = hovered ? GodotTheme::AccentHover() : ac;
    const ImVec4 offFill = hovered ? GodotTheme::HoverColor() : GodotTheme::PanelAltColor();
    ImVec4 track = mix4(offFill, onFill, onT);
    track.w *= alphaMul;
    const ImVec4 offBorder = GodotTheme::SeparatorColor();
    const ImVec4 onBorder = ImVec4(ac.x, ac.y, ac.z, hovered ? 1.0f : 0.85f);
    ImVec4 trackBorder = mix4(ImVec4(offBorder.x, offBorder.y, offBorder.z, 1.0f), onBorder, onT);
    trackBorder.w *= alphaMul;
    dl->AddRectFilled(tmin, tmax, ColorU32(track), rounding);
    dl->AddRect(tmin, tmax, ColorU32(trackBorder), rounding, 0, 1.0f * u);
    const float knobR = trackH * 0.5f - 2.5f * u;
    const float knobX = tmin.x + trackH * 0.5f + (trackW - trackH) * onT;
    const ImVec2 kc(knobX, cy);
    dl->AddCircleFilled(ImVec2(kc.x, kc.y + 1.0f * u), knobR, IM_COL32(0, 0, 0, static_cast<int>(70 * alphaMul)), 24);
    const ImVec4 knob = *value ? ImVec4(1.0f, 1.0f, 1.0f, 1.0f) : GodotTheme::TextDimColor();
    dl->AddCircleFilled(kc, knobR, ColorU32(knob, knob.w * alphaMul), 24);
    if (!labelText.empty()) {
        ImFont* font = ImGui::GetFont();
        const ImVec4 textCol = *value ? GodotTheme::TextColor() : GodotTheme::TextDimColor();
        dl->AddText(font, fs, ImVec2(tmax.x + gap, cy - fs * 0.5f),
                    ColorU32(textCol, textCol.w * alphaMul), labelText.c_str());
    }
    if (tooltip != nullptr && hovered) ImGui::SetTooltip("%s", tooltip);
    ImGui::PopID();
    return clicked;
}

std::string EllipsizeText(const std::string& text, float maxWidth) {
    if (text.empty() || maxWidth <= 0.0f) return text;
    if (ImGui::CalcTextSize(text.c_str()).x <= maxWidth) return text;
    const char* kEllipsis = "\xE2\x80\xA6"; // U+2026 horizontal ellipsis
    std::string out;
    size_t i = 0;
    while (i < text.size()) {
        const unsigned char c = static_cast<unsigned char>(text[i]);
        size_t len = 1;
        if ((c & 0xE0) == 0xC0) len = 2;
        else if ((c & 0xF0) == 0xE0) len = 3;
        else if ((c & 0xF8) == 0xF0) len = 4;
        if (i + len > text.size()) break;
        const std::string candidate = out + text.substr(i, len) + kEllipsis;
        if (ImGui::CalcTextSize(candidate.c_str()).x > maxWidth) break;
        out.append(text, i, len);
        i += len;
    }
    return out + kEllipsis;
}

Icon WorkspaceIcon(int workspaceIndex) {
    static const Icon kIcons[kWorkspaceIconCount] = {
        Icon::Scene, Icon::Image, Icon::Cube, Icon::Blueprint, Icon::Script,
        Icon::Sparkle, Icon::Check, Icon::Play, Icon::Audio, Icon::Map};
    static_assert(static_cast<int>(Workspace::Count) == kWorkspaceIconCount,
                  "Workspace enum count must match the workspace icon table");
    if (workspaceIndex < 0 || workspaceIndex >= kWorkspaceIconCount) return Icon::Dot;
    return kIcons[workspaceIndex];
}

TabBarLayout ComputeTabBarLayout(float availWidth, int count, const float* fullTabW,
                                 float compactTabW, float gap, float pad, float moreBtnW) {
    TabBarLayout out;
    out.visibleCount = count;
    if (count <= 0 || availWidth <= 0.0f) {
        out.mode = TabBarMode::Overflow;
        out.blockW = 0.0f;
        out.visibleCount = 0;
        return out;
    }
    float fullW = 2.0f * pad;
    for (int i = 0; i < count; ++i) {
        const float w = fullTabW != nullptr ? fullTabW[i] : compactTabW;
        fullW += w + (i > 0 ? gap : 0.0f);
    }
    if (fullW <= availWidth) {
        out.mode = TabBarMode::FullLabels;
        out.blockW = fullW;
        return out;
    }
    const float compactW = 2.0f * pad + static_cast<float>(count) * compactTabW +
                           static_cast<float>(count - 1) * gap;
    if (compactW <= availWidth) {
        out.mode = TabBarMode::CompactIcons;
        out.blockW = compactW;
        out.tabW = compactTabW;
        return out;
    }
    // Overflow: fit as many icon tabs as possible alongside the "More" button.
    out.mode = TabBarMode::Overflow;
    out.tabW = compactTabW;
    float used = 2.0f * pad + moreBtnW;
    int visible = 0;
    for (int i = 0; i < count; ++i) {
        const float need = compactTabW + (visible > 0 ? gap : 0.0f);
        if (used + need > availWidth) break;
        used += need;
        ++visible;
    }
    out.visibleCount = visible;
    out.blockW = std::min(availWidth, used);
    return out;
}

bool SectionHeader(const char* id, Icon icon, const char* title, const char* tooltip) {
    if (title == nullptr) return false;
    ImGui::PushID(id != nullptr ? id : "##section_header");
    const float u = UiUnit();
    const float fs = ImGui::GetFontSize();
    const float rowH = fs + 8.0f * u;
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const float availW = std::max(1.0f, ImGui::GetContentRegionAvail().x);
    const bool clicked = ImGui::InvisibleButton("##section_row", ImVec2(availW, rowH));
    const bool hovered = ImGui::IsItemHovered();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const float cy = p.y + rowH * 0.5f;
    const float iconSize = fs * 0.95f;
    DrawIcon(dl, icon, ImVec2(p.x + iconSize * 0.5f, cy), iconSize,
             ColorU32(GodotTheme::AccentColor()));
    const float textX = p.x + iconSize + 8.0f * u;
    dl->AddText(ImVec2(textX, cy - fs * 0.5f), ColorU32(GodotTheme::TextColor()), title);
    // Subtle accent underline on hover so the row reads as interactive.
    if (hovered) {
        dl->AddLine(ImVec2(p.x, p.y + rowH - 1.0f * u), ImVec2(p.x + availW, p.y + rowH - 1.0f * u),
                    ColorU32(GodotTheme::AccentColor(), 0.45f), 1.0f * u);
        if (tooltip != nullptr) ImGui::SetTooltip("%s", tooltip);
    }
    ImGui::PopID();
    return clicked;
}

bool EmptyState(Icon icon, const char* title, const char* hint, const char* buttonLabel,
                const char* id) {
    ImGui::PushID(id != nullptr ? id : "##empty_state");
    const float u = UiUnit();
    const ImVec2 avail = ImGui::GetContentRegionAvail();
    const float fs = ImGui::GetFontSize();
    const float iconSize = 42.0f * u;
    const float titleH = fs * 1.2f;
    const float hintH = (hint != nullptr && hint[0] != '\0') ? fs * 1.35f : 0.0f;
    const float btnH = (buttonLabel != nullptr && buttonLabel[0] != '\0') ? 34.0f * u : 0.0f;
    const float gapIconTitle = 10.0f * u;
    const float gapTitleHint = 6.0f * u;
    const float gapHintBtn = 14.0f * u;
    const float totalH = iconSize + gapIconTitle + titleH +
                        (hintH > 0.0f ? gapTitleHint + hintH : 0.0f) +
                        (btnH > 0.0f ? gapHintBtn + btnH : 0.0f);
    float y = ImGui::GetCursorPosY() + std::max(0.0f, (avail.y - totalH) * 0.5f);
    const float cx = ImGui::GetCursorPosX() + avail.x * 0.5f;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    DrawIcon(dl, icon, ImVec2(cx, y + iconSize * 0.5f), iconSize,
             ColorU32(GodotTheme::TextDimColor(), 0.85f));
    y += iconSize + gapIconTitle;

    const std::string titleStr = title != nullptr ? title : "";
    const float titleW = ImGui::CalcTextSize(titleStr.c_str()).x;
    ImGui::SetCursorPos(ImVec2(cx - titleW * 0.5f, y));
    ImGui::TextColored(GodotTheme::TextColor(), "%s", titleStr.c_str());
    y += titleH;

    bool clicked = false;
    if (hintH > 0.0f) {
        const std::string hintStr = EllipsizeText(hint, std::max(80.0f, avail.x - 24.0f * u));
        const float hintW = ImGui::CalcTextSize(hintStr.c_str()).x;
        y += gapTitleHint;
        ImGui::SetCursorPos(ImVec2(cx - hintW * 0.5f, y));
        ImGui::TextColored(GodotTheme::TextDimColor(), "%s", hintStr.c_str());
        y += hintH;
    }
    if (btnH > 0.0f) {
        y += gapHintBtn;
        const float labelW = ImGui::CalcTextSize(buttonLabel).x;
        const float btnW = std::max(120.0f * u, labelW + 46.0f * u);
        ImGui::SetCursorPos(ImVec2(cx - btnW * 0.5f, y));
        clicked = IconTextButton("##empty_action", Icon::Plus, buttonLabel, ImVec2(btnW, btnH),
                                 false, true);
    }
    ImGui::PopID();
    return clicked;
}

bool ConfirmModal(const char* id, const char* title, const char* message,
                  const char* confirmLabel, const char* cancelLabel, bool danger) {
    bool confirmed = false;
    if (ImGui::BeginPopupModal(id, nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        const float u = UiUnit();
        ImGui::TextColored(GodotTheme::AccentColor(), "%s", title != nullptr ? title : "");
        ImGui::Separator();
        if (message != nullptr && message[0] != '\0') {
            ImGui::PushTextWrapPos(420.0f * u);
            ImGui::TextUnformatted(message);
            ImGui::PopTextWrapPos();
        }
        ImGui::Spacing();
        const float btnW = 132.0f * u;
        const float btnH = 30.0f * u;
        if (IconTextButton("##confirm_ok", danger ? Icon::Trash : Icon::Check,
                           confirmLabel != nullptr ? confirmLabel : "OK", ImVec2(btnW, btnH),
                           false, !danger, danger)) {
            confirmed = true;
            ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine(0.0f, 10.0f * u);
        if (IconTextButton("##confirm_cancel", Icon::Close,
                           cancelLabel != nullptr ? cancelLabel : "Cancel", ImVec2(btnW, btnH))) {
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }
    return confirmed;
}

} // namespace ge::editor::ui
