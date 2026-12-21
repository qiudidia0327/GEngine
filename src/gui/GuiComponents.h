#pragma once

// GUI component model: retained UI nodes are plain ECS components. Every widget is simply an
// Entity with a UIRect + UIStyle plus one or more typed UI components; systems in
// GuiSystem transform those components into screen layout, interactive state and draw commands.

#include "gui/GuiEcs.h"
#include "math/Math.h"

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace ge::gui {

struct GuiRect {
    float x = 0.0f;
    float y = 0.0f;
    float w = 0.0f;
    float h = 0.0f;

    float Left() const { return x; }
    float Top() const { return y; }
    float Right() const { return x + w; }
    float Bottom() const { return y + h; }
    float CenterX() const { return x + w * 0.5f; }
    float CenterY() const { return y + h * 0.5f; }

    bool Contains(const Vec2& p) const {
        return p.x >= x && p.y >= y && p.x <= x + w && p.y <= y + h;
    }
    bool Intersects(const GuiRect& o) const {
        return x < o.x + o.w && x + w > o.x && y < o.y + o.h && y + h > o.y;
    }
    GuiRect Intersect(const GuiRect& o) const {
        const float l = std::max(x, o.x);
        const float t = std::max(y, o.y);
        const float r = std::min(x + w, o.x + o.w);
        const float b = std::min(y + h, o.y + o.h);
        return GuiRect{l, t, std::max(0.0f, r - l), std::max(0.0f, b - t)};
    }
    bool IsEmpty() const { return w <= 0.0f || h <= 0.0f; }
};

struct GuiPadding {
    float left = 0.0f;
    float top = 0.0f;
    float right = 0.0f;
    float bottom = 0.0f;

    GuiPadding() = default;
    explicit GuiPadding(float all) : left(all), top(all), right(all), bottom(all) {}
    GuiPadding(float l, float t, float r, float b) : left(l), top(t), right(r), bottom(b) {}
    float Horizontal() const { return left + right; }
    float Vertical() const { return top + bottom; }
};

// Fusion design tokens matching the editor's Fan-Engine inspired theme.
struct GuiTheme {
    Vec4 canvas{0.031f, 0.047f, 0.078f, 0.92f}; // #080c14 @ 92%
    Vec4 panel{0.051f, 0.078f, 0.125f, 0.96f};  // #0d1420
    Vec4 panelHover{0.082f, 0.125f, 0.200f, 0.98f};
    Vec4 panelPressed{0.043f, 0.090f, 0.140f, 1.0f};
    Vec4 border{0.118f, 0.165f, 0.239f, 1.0f};  // #1e2a3d
    Vec4 borderStrong{0.224f, 0.827f, 1.0f, 1.0f};
    Vec4 text{0.843f, 0.886f, 0.941f, 1.0f};    // #d7e2f0
    Vec4 textMuted{0.420f, 0.478f, 0.565f, 1.0f};
    Vec4 accent{0.224f, 0.827f, 1.0f, 1.0f};    // #39d3ff
    Vec4 accentHover{0.388f, 0.867f, 1.0f, 1.0f};
    Vec4 accentPressed{0.122f, 0.706f, 0.878f, 1.0f};
    Vec4 success{0.239f, 0.863f, 0.592f, 1.0f}; // #3ddc97
    Vec4 warning{1.0f, 0.706f, 0.329f, 1.0f};   // #ffb454
    Vec4 danger{1.0f, 0.365f, 0.424f, 1.0f};    // #ff5d6c
    Vec4 track{0.086f, 0.125f, 0.190f, 1.0f};
    Vec4 disabled{0.300f, 0.345f, 0.410f, 0.65f};

    float fontSize = 16.0f;
    float radius = 8.0f;
    float borderWidth = 1.0f;
    float buttonHeight = 34.0f;
    float gap = 8.0f;

    static GuiTheme Fusion() { return GuiTheme{}; }
};

// ---- hierarchy & transform ----

struct UIHierarchy {
    Entity parent = Entity::Null();
    std::vector<Entity> children;
    int order = 0;
};

struct UIRect {
    // Normalized anchors relative to the parent's content rect (0,0 = top-left, 1,1 = bottom-right).
    // Equal anchors use `size` as the widget size; differing anchors stretch across the span with
    // `size` acting as an inset/offset (negative shrinks).
    Vec2 anchorMin{0.0f, 0.0f};
    Vec2 anchorMax{0.0f, 0.0f};
    Vec2 pivot{0.0f, 0.0f};
    Vec2 pos{0.0f, 0.0f};
    Vec2 size{120.0f, 36.0f};
    Vec2 minSize{0.0f, 0.0f};
    Vec2 maxSize{1.0e9f, 1.0e9f};
    GuiRect computed{};
};

struct UILayout {
    enum class Kind : int { None = 0, Row = 1, Column = 2, Grid = 3 };
    enum class Align : int { Start = 0, Center = 1, End = 2, Stretch = 3 };

    Kind kind = Kind::None;
    GuiPadding padding{};
    float gap = 8.0f;
    Align mainAlign = Align::Start;
    Align crossAlign = Align::Start;
    int columns = 1;
};

struct UILayoutItem {
    // Flex grow factor for Row/Column: extra main-axis space is distributed by weight.
    float grow = 0.0f;
    // Absolute children skip the container flow and use their own anchors/pos instead.
    bool absolute = false;
};

struct UIStyle {
    Vec4 background{0.0f, 0.0f, 0.0f, 0.0f};
    Vec4 border{0.118f, 0.165f, 0.239f, 1.0f};
    Vec4 textColor{0.843f, 0.886f, 0.941f, 1.0f};
    float borderWidth = 0.0f;
    float borderRadius = 0.0f;
    float opacity = 1.0f;
    float fontSize = 16.0f;
    bool visible = true;
    bool clipChildren = false;
    int zIndex = 0;
};

// ---- widgets ----

struct UIName {
    std::string value;
};

struct UIText {
    enum class HAlign : int { Left = 0, Center = 1, Right = 2 };
    enum class VAlign : int { Top = 0, Middle = 1, Bottom = 2 };
    std::string text;
    float fontSize = 0.0f; // <=0 uses UIStyle::fontSize
    HAlign hAlign = HAlign::Left;
    VAlign vAlign = VAlign::Middle;
    bool wrap = false;
    float paddingX = 0.0f;
    float paddingY = 0.0f;
};

struct UIButton {
    enum class Variant : int { Primary = 0, Secondary = 1, Ghost = 2, Danger = 3 };
    Variant variant = Variant::Secondary;
    bool enabled = true;
    std::function<void(Entity)> onClick;
};

struct UICheckbox {
    bool checked = false;
    bool enabled = true;
    std::function<void(Entity, bool)> onChanged;
};

struct UISlider {
    float minValue = 0.0f;
    float maxValue = 1.0f;
    float value = 0.0f;
    float step = 0.0f; // 0 = continuous
    bool enabled = true;
    bool dragging = false;
    std::function<void(Entity, float)> onChanged;
};

struct UIProgressBar {
    float minValue = 0.0f;
    float maxValue = 1.0f;
    float value = 0.0f;
    bool showLabel = true;
};

struct UIScrollView {
    Vec2 scroll{0.0f, 0.0f};
    Vec2 contentSize{0.0f, 0.0f}; // 0 = derived from children bounds
    Vec2 measuredContent{0.0f, 0.0f}; // last layout result (content bounds in pixels)
    bool vertical = true;
    bool horizontal = false;
    float wheelStep = 48.0f;
    float scrollbarWidth = 6.0f;
    bool showScrollbar = true;
};

struct UIInteraction {
    bool hovered = false;
    bool pressed = false;
    bool focused = false;
    bool visibleInTree = true;
};

// One frame of pointer/keyboard input; injected by tests or polled from ge::Input in the runtime.
struct GuiInputState {
    Vec2 mousePos{0.0f, 0.0f};
    bool mouseDown = false;
    bool mousePressed = false;
    bool mouseReleased = false;
    float wheel = 0.0f;
    float horizontalWheel = 0.0f;
    bool keyTab = false;
    bool keyEnter = false;
    bool keySpace = false;
    bool keyEscape = false;
    bool keyLeft = false;
    bool keyRight = false;
    bool keyUp = false;
    bool keyDown = false;
    bool keyHome = false;
    bool keyEnd = false;
    bool keyBackspace = false;
    bool keyDelete = false;
    std::string textInput;
};

struct GuiEvent {
    enum class Type : int { Click = 0, ValueChanged = 1, CheckedChanged = 2 };
    Type type = Type::Click;
    Entity target = Entity::Null();
    float value = 0.0f;
    bool checked = false;
};

// Renderer-agnostic draw command produced by the Render system. HudDrawList remains the
// immediate-mode scripting API; GUI commands are mapped onto it (or any custom backend) by
// GuiSystem::EmitToHud / RenderToHud.
enum class GuiDrawKind : int {
    Rect = 0,
    RoundRect = 1,
    Border = 2,
    Text = 3,
    Line = 4,
};

struct GuiDrawCommand {
    GuiDrawKind kind = GuiDrawKind::Rect;
    GuiRect rect{};
    Vec4 color{1.0f, 1.0f, 1.0f, 1.0f};
    float radius = 0.0f;
    float thickness = 1.0f;
    float lineX1 = 0.0f;
    float lineY1 = 0.0f;
    float lineX2 = 0.0f;
    float lineY2 = 0.0f;
    std::string text;
    float fontSize = 16.0f;
    int textAlign = 0;  // UIText::HAlign
    int textVAlign = 1; // UIText::VAlign
    int layer = 0;
    Entity owner = Entity::Null();
    // Clipping rectangle inherited from clipChildren / scroll ancestors (screen space).
    // emit backends clip rectangles, border pieces and lines to this rect; text that would
    // straddle the clip edge is skipped (HudDrawList has no per-glyph scissor).
    GuiRect clip{};
    bool hasClip = false;
};

} // namespace ge::gui