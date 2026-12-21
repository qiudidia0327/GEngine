#include "gui/GuiSystem.h"

#include "render/HudDrawList.h"

#include <algorithm>
#include <cmath>

namespace ge::gui {

namespace {

Vec4 Mix(const Vec4& a, const Vec4& b, float t) {
    return Vec4{a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, a.z + (b.z - a.z) * t,
                a.w + (b.w - a.w) * t};
}

Vec4 Fade(const Vec4& c, float opacity) {
    return Vec4{c.x, c.y, c.z, std::clamp(c.w * opacity, 0.0f, 1.0f)};
}

Vec4 White() {
    return Vec4{1.0f, 1.0f, 1.0f, 1.0f};
}

Vec4 Black() {
    return Vec4{0.0f, 0.0f, 0.0f, 1.0f};
}

struct GuiRenderPass {
    GuiSystem& sys;
    World& w;
    const GuiTheme& theme;
    std::vector<GuiDrawCommand>& out;
    GuiRect clip;
    bool clipped = false;
    float opacity = 1.0f;

    bool OutsideClip(const GuiRect& r) const {
        return clipped && !r.Intersects(clip);
    }

    void Rect(const GuiRect& r, const Vec4& color, float radius, Entity owner) {
        if (r.IsEmpty() || color.w <= 0.001f || OutsideClip(r)) return;
        GuiDrawCommand cmd;
        cmd.kind = radius > 0.5f ? GuiDrawKind::RoundRect : GuiDrawKind::Rect;
        cmd.rect = r;
        cmd.radius = std::max(0.0f, radius);
        cmd.color = color;
        cmd.owner = owner;
        cmd.clip = clip;
        cmd.hasClip = clipped;
        out.push_back(std::move(cmd));
    }

    void Border(const GuiRect& r, const Vec4& color, float radius, float thickness, Entity owner) {
        if (r.IsEmpty() || thickness <= 0.0f || color.w <= 0.001f || OutsideClip(r)) return;
        GuiDrawCommand cmd;
        cmd.kind = GuiDrawKind::Border;
        cmd.rect = r;
        cmd.radius = std::max(0.0f, radius);
        cmd.thickness = thickness;
        cmd.color = color;
        cmd.owner = owner;
        cmd.clip = clip;
        cmd.hasClip = clipped;
        out.push_back(std::move(cmd));
    }

    void Line(float x1, float y1, float x2, float y2, float thickness, const Vec4& color,
              Entity owner) {
        if (thickness <= 0.0f || color.w <= 0.001f) return;
        const float minX = std::min(x1, x2) - thickness;
        const float minY = std::min(y1, y2) - thickness;
        const float maxX = std::max(x1, x2) + thickness;
        const float maxY = std::max(y1, y2) + thickness;
        if (OutsideClip(GuiRect{minX, minY, maxX - minX, maxY - minY})) return;
        GuiDrawCommand cmd;
        cmd.kind = GuiDrawKind::Line;
        cmd.lineX1 = x1;
        cmd.lineY1 = y1;
        cmd.lineX2 = x2;
        cmd.lineY2 = y2;
        cmd.thickness = thickness;
        cmd.color = color;
        cmd.owner = owner;
        cmd.clip = clip;
        cmd.hasClip = clipped;
        out.push_back(std::move(cmd));
    }

    void Text(const GuiRect& bounds, const std::string& text, float fontSize,
              UIText::HAlign hAlign, UIText::VAlign vAlign, const Vec4& color, Entity owner) {
        if (text.empty() || fontSize <= 0.0f || color.w <= 0.001f || bounds.IsEmpty()) return;
        if (OutsideClip(bounds)) return;
        GuiDrawCommand cmd;
        cmd.kind = GuiDrawKind::Text;
        cmd.rect = bounds;
        cmd.color = color;
        cmd.text = text;
        cmd.fontSize = fontSize;
        cmd.textAlign = static_cast<int>(hAlign);
        cmd.textVAlign = static_cast<int>(vAlign);
        cmd.owner = owner;
        cmd.clip = clip;
        cmd.hasClip = clipped;
        out.push_back(std::move(cmd));
    }

    void DrawGenericPanel(Entity e, const UIRect& rect, const UIStyle& style) {
        const float radius = style.borderRadius;
        if (style.background.w > 0.001f) {
            Rect(rect.computed, Fade(style.background, opacity), radius, e);
        }
        if (style.borderWidth > 0.0f) {
            Border(rect.computed, Fade(style.border, opacity), radius, style.borderWidth, e);
        }
    }

    void DrawButton(Entity e, const UIRect& rect, const UIStyle& style, const UIButton& button,
                    const UIInteraction* interaction, const UIText* text) {
        const bool enabled = button.enabled;
        const bool hovered = interaction != nullptr && interaction->hovered && enabled;
        const bool pressed = interaction != nullptr && interaction->pressed && enabled;
        const bool focused = interaction != nullptr && interaction->focused && enabled;
        const float radius = style.borderRadius > 0.0f ? style.borderRadius : theme.radius;

        Vec4 bg;
        Vec4 border;
        Vec4 textColor = style.textColor;
        const float bw = style.borderWidth > 0.0f ? style.borderWidth : theme.borderWidth;
        if (!enabled) {
            bg = theme.disabled;
            border = theme.border;
            textColor = theme.textMuted;
        } else {
            switch (button.variant) {
                case UIButton::Variant::Primary:
                    bg = pressed ? theme.accentPressed : (hovered ? theme.accentHover : theme.accent);
                    border = Mix(theme.accent, White(), 0.25f);
                    textColor = Vec4{0.028f, 0.055f, 0.090f, 1.0f};
                    break;
                case UIButton::Variant::Ghost:
                    bg = pressed ? theme.panelPressed
                                 : (hovered ? Fade(theme.panelHover, 0.72f) : Vec4{0, 0, 0, 0});
                    border = hovered || focused ? theme.borderStrong : Vec4{0, 0, 0, 0};
                    break;
                case UIButton::Variant::Danger:
                    bg = pressed ? Mix(theme.danger, Black(), 0.22f)
                                 : (hovered ? Mix(theme.danger, White(), 0.16f) : theme.danger);
                    border = Mix(theme.danger, White(), 0.25f);
                    textColor = White();
                    break;
                case UIButton::Variant::Secondary:
                default:
                    bg = pressed ? theme.panelPressed
                                 : (hovered ? theme.panelHover
                                            : Mix(theme.panel, theme.panelHover, 0.45f));
                    border = focused ? theme.accent
                                     : (hovered ? Mix(theme.border, theme.accent, 0.45f)
                                                : style.border);
                    break;
            }
            if (focused) {
                border = theme.accent;
            }
        }
        Rect(rect.computed, Fade(bg, opacity), radius, e);
        if (bw > 0.0f && border.w > 0.001f) {
            Border(rect.computed, Fade(border, opacity), radius, focused ? std::max(bw, 2.0f) : bw, e);
        }
        if (text != nullptr) {
            const float fs = text->fontSize > 0.0f ? text->fontSize : style.fontSize;
            GuiRect textRect = rect.computed;
            textRect.x += text->paddingX;
            textRect.w = std::max(0.0f, textRect.w - text->paddingX * 2.0f);
            Text(textRect, text->text, fs, UIText::HAlign::Center, UIText::VAlign::Middle,
                 Fade(textColor, opacity), e);
        }
    }

    void DrawCheckbox(Entity e, const UIRect& rect, const UIStyle& style, const UICheckbox& box,
                      const UIInteraction* interaction, const UIText* text) {
        const bool enabled = box.enabled;
        const bool hovered = interaction != nullptr && interaction->hovered && enabled;
        const bool focused = interaction != nullptr && interaction->focused && enabled;
        const float boxSize = 18.0f;
        const GuiRect boxRect{rect.computed.x, rect.computed.y + (rect.computed.h - boxSize) * 0.5f,
                              boxSize, boxSize};
        const Vec4 bg = !enabled ? theme.disabled
                                 : (box.checked ? theme.accent
                                                : (hovered ? theme.panelHover : theme.track));
        const Vec4 border = !enabled ? theme.border
                                      : (focused ? theme.accent
                                                 : (box.checked ? theme.accent
                                                                : Mix(theme.border, theme.accent, 0.25f)));
        Rect(boxRect, Fade(bg, opacity), 4.0f, e);
        Border(boxRect, Fade(border, opacity), 4.0f, focused ? 2.0f : 1.2f, e);
        if (box.checked) {
            const Vec4 mark = enabled ? Vec4{0.028f, 0.055f, 0.090f, 1.0f} : theme.textMuted;
            Line(boxRect.x + 4.5f, boxRect.y + 9.2f, boxRect.x + 7.8f, boxRect.y + 12.6f, 2.2f,
                 Fade(mark, opacity), e);
            Line(boxRect.x + 7.8f, boxRect.y + 12.6f, boxRect.x + 13.8f, boxRect.y + 5.4f, 2.2f,
                 Fade(mark, opacity), e);
        }
        if (text != nullptr && !text->text.empty()) {
            const float fs = text->fontSize > 0.0f ? text->fontSize : style.fontSize;
            GuiRect textRect{rect.computed.x + 26.0f, rect.computed.y,
                             std::max(0.0f, rect.computed.w - 26.0f), rect.computed.h};
            const Vec4 color = enabled ? style.textColor : theme.textMuted;
            Text(textRect, text->text, fs, UIText::HAlign::Left, UIText::VAlign::Middle,
                 Fade(color, opacity), e);
        }
    }

    void DrawSlider(Entity e, const UIRect& rect, const UIStyle& style, const UISlider& slider,
                    const UIInteraction* interaction) {
        const bool enabled = slider.enabled;
        const bool hovered = interaction != nullptr && interaction->hovered && enabled;
        const bool focused = interaction != nullptr && interaction->focused && enabled;
        const float knob = 8.0f;
        const float span = slider.maxValue - slider.minValue;
        const float ratio = span > 1.0e-6f
                                ? std::clamp((slider.value - slider.minValue) / span, 0.0f, 1.0f)
                                : 0.0f;
        const float trackH = 6.0f;
        const GuiRect track{rect.computed.x + knob, rect.computed.y + (rect.computed.h - trackH) * 0.5f,
                            std::max(0.0f, rect.computed.w - knob * 2.0f), trackH};
        Rect(track, Fade(theme.track, opacity), 3.0f, e);
        Border(track, Fade(theme.border, opacity), 3.0f, 1.0f, e);
        const float fillW = track.w * ratio;
        const Vec4 fill = enabled ? (hovered || slider.dragging ? theme.accentHover : theme.accent)
                                  : theme.disabled;
        if (fillW > 0.5f) {
            Rect(GuiRect{track.x, track.y, fillW, track.h}, Fade(fill, opacity), 3.0f, e);
        }
        const float knobX = track.x + ratio * track.w;
        const GuiRect knobRect{knobX - 7.0f, rect.computed.y + rect.computed.h * 0.5f - 7.0f, 14.0f,
                               14.0f};
        Rect(knobRect, Fade(enabled ? fill : theme.disabled, opacity), 7.0f, e);
        Border(knobRect, Fade(focused ? theme.text : theme.panelPressed, opacity), 7.0f,
               focused ? 2.0f : 1.2f, e);
    }

    void DrawProgress(Entity e, const UIRect& rect, const UIStyle& style,
                      const UIProgressBar& bar) {
        const float span = bar.maxValue - bar.minValue;
        const float ratio = span > 1.0e-6f
                                ? std::clamp((bar.value - bar.minValue) / span, 0.0f, 1.0f)
                                : 0.0f;
        const float radius = style.borderRadius > 0.0f ? style.borderRadius : 4.0f;
        Rect(rect.computed, Fade(theme.track, opacity), radius, e);
        if (ratio > 0.0f) {
            Rect(GuiRect{rect.computed.x, rect.computed.y, rect.computed.w * ratio, rect.computed.h},
                 Fade(theme.accent, opacity), radius, e);
        }
        Border(rect.computed, Fade(style.borderWidth > 0.0f ? style.border : theme.border, opacity),
               radius, style.borderWidth > 0.0f ? style.borderWidth : theme.borderWidth, e);
        if (bar.showLabel) {
            const int percent = static_cast<int>(std::lround(ratio * 100.0f));
            const float fs = style.fontSize > 0.0f ? style.fontSize * 0.82f : theme.fontSize * 0.82f;
            Text(rect.computed, std::to_string(percent) + "%", fs, UIText::HAlign::Center,
                 UIText::VAlign::Middle, Fade(style.textColor, opacity), e);
        }
    }

    void DrawScrollBar(Entity e, const UIRect& rect, const UIScrollView& sv,
                       const GuiRect& inner) {
        if (!sv.showScrollbar || sv.scrollbarWidth <= 0.0f) return;
        const float sw = sv.scrollbarWidth;
        if (sv.vertical && sv.measuredContent.y > inner.h + 0.5f) {
            const float viewH = std::max(1.0f, inner.h);
            const float contentH = sv.measuredContent.y;
            const float thumbH = std::max(24.0f, viewH * viewH / contentH);
            const float maxScroll = std::max(1.0f, contentH - viewH);
            const float t = std::clamp(sv.scroll.y / maxScroll, 0.0f, 1.0f);
            const float x = rect.computed.x + rect.computed.w - 8.0f - sw;
            const float y = inner.y + (viewH - thumbH) * t;
            Rect(GuiRect{x, inner.y, sw, viewH}, Fade(theme.track, opacity * 0.55f), sw * 0.5f, e);
            Rect(GuiRect{x, y, sw, thumbH}, Fade(theme.accent, opacity * 0.75f), sw * 0.5f, e);
        }
        if (sv.horizontal && sv.measuredContent.x > inner.w + 0.5f) {
            const float viewW = std::max(1.0f, inner.w);
            const float contentW = sv.measuredContent.x;
            const float thumbW = std::max(24.0f, viewW * viewW / contentW);
            const float maxScroll = std::max(1.0f, contentW - viewW);
            const float t = std::clamp(sv.scroll.x / maxScroll, 0.0f, 1.0f);
            const float y = rect.computed.y + rect.computed.h - 8.0f - sw;
            const float x = inner.x + (viewW - thumbW) * t;
            Rect(GuiRect{inner.x, y, viewW, sw}, Fade(theme.track, opacity * 0.55f), sw * 0.5f, e);
            Rect(GuiRect{x, y, thumbW, sw}, Fade(theme.accent, opacity * 0.75f), sw * 0.5f, e);
        }
    }

    void DrawNode(Entity e, const GuiRect& parentClip, bool parentClipped, float parentOpacity) {
        if (!w.IsAlive(e)) return;
        const UIRect* rect = w.Get<UIRect>(e);
        if (rect == nullptr) return;
        const UIStyle* stylePtr = w.Get<UIStyle>(e);
        UIStyle fallbackStyle;
        if (stylePtr == nullptr) {
            fallbackStyle.border = theme.border;
            fallbackStyle.textColor = theme.text;
            fallbackStyle.fontSize = theme.fontSize;
            stylePtr = &fallbackStyle;
        }
        const UIStyle& style = *stylePtr;
        if (!style.visible) return;
        const UIInteraction* interaction = w.Get<UIInteraction>(e);
        if (interaction != nullptr && !interaction->visibleInTree) return;

        const float prevOpacity = opacity;
        opacity = prevOpacity * std::clamp(style.opacity, 0.0f, 1.0f);
        const GuiRect ownClipBefore = clip;
        const bool clippedBefore = clipped;
        clip = parentClip;
        clipped = parentClipped;

        const UIButton* button = w.Get<UIButton>(e);
        const UICheckbox* checkbox = w.Get<UICheckbox>(e);
        const UISlider* slider = w.Get<UISlider>(e);
        const UIProgressBar* bar = w.Get<UIProgressBar>(e);
        const UIText* text = w.Get<UIText>(e);
        const UIScrollView* scroll = w.Get<UIScrollView>(e);

        if (button != nullptr) {
            DrawButton(e, *rect, style, *button, interaction, text);
        } else if (checkbox != nullptr) {
            DrawCheckbox(e, *rect, style, *checkbox, interaction, text);
        } else if (slider != nullptr) {
            DrawSlider(e, *rect, style, *slider, interaction);
        } else if (bar != nullptr) {
            DrawProgress(e, *rect, style, *bar);
        } else {
            DrawGenericPanel(e, *rect, style);
            if (text != nullptr && !text->text.empty()) {
                const float fs = text->fontSize > 0.0f ? text->fontSize : style.fontSize;
                GuiRect textRect = rect->computed;
                textRect.x += text->paddingX;
                textRect.y += text->paddingY;
                textRect.w = std::max(0.0f, textRect.w - text->paddingX * 2.0f);
                textRect.h = std::max(0.0f, textRect.h - text->paddingY * 2.0f);
                Text(textRect, text->text, fs, text->hAlign, text->vAlign,
                     Fade(style.textColor, opacity), e);
            }
        }

        // Children may be clipped by this node (clipChildren or a scroll view).
        GuiRect childClip = parentClip;
        bool childClipped = parentClipped;
        if (style.clipChildren || scroll != nullptr) {
            childClip = parentClipped ? parentClip.Intersect(rect->computed) : rect->computed;
            childClipped = true;
        }
        clip = childClip;
        clipped = childClipped;
        if (childClipped && childClip.IsEmpty()) {
            clip = ownClipBefore;
            clipped = clippedBefore;
            opacity = prevOpacity;
            return;
        }

        const std::vector<Entity> children = sys.RenderOrderChildren(e);
        for (Entity child : children) DrawNode(child, childClip, childClipped, opacity);

        if (scroll != nullptr) {
            GuiPadding pad;
            if (const UILayout* layout = w.Get<UILayout>(e)) pad = layout->padding;
            const GuiRect inner{rect->computed.x + pad.left, rect->computed.y + pad.top,
                                std::max(0.0f, rect->computed.w - pad.Horizontal()),
                                std::max(0.0f, rect->computed.h - pad.Vertical())};
            clip = childClip;
            clipped = childClipped;
            DrawScrollBar(e, *rect, *scroll, inner);
        }

        clip = ownClipBefore;
        clipped = clippedBefore;
        opacity = prevOpacity;
    }
};

} // namespace

std::vector<Entity> GuiSystem::RenderOrderChildren(Entity entity) const {
    std::vector<Entity> out;
    const UIHierarchy* h = m_world.Get<UIHierarchy>(entity);
    if (h == nullptr) return out;
    for (Entity child : h->children) {
        if (!m_world.IsAlive(child)) continue;
        if (!m_world.Has<UIRect>(child)) continue;
        out.push_back(child);
    }
    std::sort(out.begin(), out.end(), [&](Entity a, Entity b) {
        const UIStyle* sa = m_world.Get<UIStyle>(a);
        const UIStyle* sb = m_world.Get<UIStyle>(b);
        const int za = sa != nullptr ? sa->zIndex : 0;
        const int zb = sb != nullptr ? sb->zIndex : 0;
        if (za != zb) return za < zb;
        const UIHierarchy* ha = m_world.Get<UIHierarchy>(a);
        const UIHierarchy* hb = m_world.Get<UIHierarchy>(b);
        const int oa = ha != nullptr ? ha->order : 0;
        const int ob = hb != nullptr ? hb->order : 0;
        if (oa != ob) return oa < ob;
        return a.index < b.index;
    });
    return out;
}

void GuiSystem::RunRenderSystem(float dt) {
    (void)dt;
    m_drawList.clear();
    if (!m_initialized) return;
    const GuiRect viewport{0.0f, 0.0f, static_cast<float>(m_viewportWidth),
                           static_cast<float>(std::max(1, m_viewportHeight))};
    GuiRenderPass pass{*this, m_world, m_theme, m_drawList, viewport, false, 1.0f};
    // Draw roots in order, including zIndex on roots.
    std::vector<Entity> roots = RootEntities();
    std::sort(roots.begin(), roots.end(), [&](Entity a, Entity b) {
        const UIStyle* sa = m_world.Get<UIStyle>(a);
        const UIStyle* sb = m_world.Get<UIStyle>(b);
        const int za = sa != nullptr ? sa->zIndex : 0;
        const int zb = sb != nullptr ? sb->zIndex : 0;
        if (za != zb) return za < zb;
        const UIHierarchy* ha = m_world.Get<UIHierarchy>(a);
        const UIHierarchy* hb = m_world.Get<UIHierarchy>(b);
        const int oa = ha != nullptr ? ha->order : 0;
        const int ob = hb != nullptr ? hb->order : 0;
        if (oa != ob) return oa < ob;
        return a.index < b.index;
    });
    for (Entity root : roots) pass.DrawNode(root, viewport, false, 1.0f);
}

void GuiSystem::EmitToHud(HudDrawList& hud) {
    auto emitRect = [&](const GuiDrawCommand& cmd, float x, float y, float w, float h,
                        const Vec4& color) {
        if (color.w <= 0.001f || w <= 0.0f || h <= 0.0f) return;
        GuiRect r{x, y, w, h};
        if (cmd.hasClip) {
            r = r.Intersect(cmd.clip);
            if (r.IsEmpty()) return;
        }
        hud.DrawRect(r.x, r.y, r.w, r.h, color);
    };

    auto emitLine = [&](const GuiDrawCommand& cmd, float x1, float y1, float x2, float y2,
                        float thickness, const Vec4& color) {
        if (color.w <= 0.001f || thickness <= 0.0f) return;
        if (cmd.hasClip) {
            const GuiRect& c = cmd.clip;
            float t0 = 0.0f;
            float t1 = 1.0f;
            const float dx = x2 - x1;
            const float dy = y2 - y1;
            auto clipTest = [&](float p, float q) {
                if (std::fabs(p) < 1.0e-9f) return q >= 0.0f;
                const float r = q / p;
                if (p < 0.0f) {
                    if (r > t1) return false;
                    if (r > t0) t0 = r;
                } else {
                    if (r < t0) return false;
                    if (r < t1) t1 = r;
                }
                return true;
            };
            if (!clipTest(-dx, x1 - c.x) || !clipTest(dx, c.Right() - x1) ||
                !clipTest(-dy, y1 - c.y) || !clipTest(dy, c.Bottom() - y1)) {
                return;
            }
            const float nx1 = x1 + dx * t0;
            const float ny1 = y1 + dy * t0;
            const float nx2 = x1 + dx * t1;
            const float ny2 = y1 + dy * t1;
            x1 = nx1;
            y1 = ny1;
            x2 = nx2;
            y2 = ny2;
        }
        hud.DrawLine(x1, y1, x2, y2, thickness, color);
    };

    auto drawRounded = [&](const GuiDrawCommand& cmd) {
        const GuiRect& rect = cmd.rect;
        const float r = std::clamp(cmd.radius, 0.0f, std::min(rect.w, rect.h) * 0.5f);
        if (r < 0.5f) {
            emitRect(cmd, rect.x, rect.y, rect.w, rect.h, cmd.color);
            return;
        }
        const int strips = std::clamp(static_cast<int>(std::ceil(r / 2.0f)), 2, 8);
        const float sh = r / static_cast<float>(strips);
        for (int i = 0; i < strips; ++i) {
            const float dy = (static_cast<float>(i) + 0.5f) * sh;
            const float rem = r - dy;
            const float inset = r - std::sqrt(std::max(0.0f, r * r - rem * rem));
            const float w = std::max(0.0f, rect.w - inset * 2.0f);
            const float topY = rect.y + static_cast<float>(i) * sh;
            const float bottomY = rect.y + rect.h - static_cast<float>(i + 1) * sh;
            emitRect(cmd, rect.x + inset, topY, w, sh + 0.5f, cmd.color);
            emitRect(cmd, rect.x + inset, bottomY, w, sh + 0.5f, cmd.color);
        }
        const float centerH = rect.h - r * 2.0f;
        if (centerH > 0.0f) {
            emitRect(cmd, rect.x, rect.y + r, rect.w, centerH + 0.5f, cmd.color);
        }
    };

    auto drawBorder = [&](const GuiDrawCommand& cmd) {
        const GuiRect& r = cmd.rect;
        const float t = std::clamp(cmd.thickness, 0.5f, std::min(r.w, r.h) * 0.5f);
        const float radius = std::clamp(cmd.radius, 0.0f, std::min(r.w, r.h) * 0.5f);
        if (radius < 0.5f) {
            emitRect(cmd, r.x, r.y, r.w, t, cmd.color);
            emitRect(cmd, r.x, r.y + r.h - t, r.w, t, cmd.color);
            emitRect(cmd, r.x, r.y + t, t, std::max(0.0f, r.h - t * 2.0f), cmd.color);
            emitRect(cmd, r.x + r.w - t, r.y + t, t, std::max(0.0f, r.h - t * 2.0f), cmd.color);
            return;
        }
        emitRect(cmd, r.x + radius, r.y, std::max(0.0f, r.w - radius * 2.0f), t, cmd.color);
        emitRect(cmd, r.x + radius, r.y + r.h - t, std::max(0.0f, r.w - radius * 2.0f), t,
                 cmd.color);
        emitRect(cmd, r.x, r.y + radius, t, std::max(0.0f, r.h - radius * 2.0f), cmd.color);
        emitRect(cmd, r.x + r.w - t, r.y + radius, t, std::max(0.0f, r.h - radius * 2.0f),
                 cmd.color);
        struct Corner {
            float cx, cy, startDeg;
        };
        const float half = t * 0.5f;
        const Corner corners[4] = {
            {r.x + radius, r.y + radius, 180.0f},
            {r.x + r.w - radius, r.y + radius, 270.0f},
            {r.x + r.w - radius, r.y + r.h - radius, 0.0f},
            {r.x + radius, r.y + r.h - radius, 90.0f},
        };
        for (const Corner& c : corners) {
            float px = 0.0f;
            float py = 0.0f;
            for (int i = 0; i <= 4; ++i) {
                const float a =
                    (c.startDeg + 90.0f * static_cast<float>(i) / 4.0f) * kDegToRad;
                const float x = c.cx + std::cos(a) * (radius - half);
                const float y = c.cy + std::sin(a) * (radius - half);
                if (i > 0) emitLine(cmd, px, py, x, y, t, cmd.color);
                px = x;
                py = y;
            }
        }
    };

    for (const GuiDrawCommand& cmd : m_drawList) {
        switch (cmd.kind) {
            case GuiDrawKind::Rect:
                emitRect(cmd, cmd.rect.x, cmd.rect.y, cmd.rect.w, cmd.rect.h, cmd.color);
                break;
            case GuiDrawKind::RoundRect:
                drawRounded(cmd);
                break;
            case GuiDrawKind::Border:
                drawBorder(cmd);
                break;
            case GuiDrawKind::Line:
                emitLine(cmd, cmd.lineX1, cmd.lineY1, cmd.lineX2, cmd.lineY2, cmd.thickness,
                         cmd.color);
                break;
            case GuiDrawKind::Text: {
                const float width = MeasureText(cmd.text, cmd.fontSize);
                const float lineH = cmd.fontSize * 1.25f;
                float x = cmd.rect.x;
                if (cmd.textAlign == static_cast<int>(UIText::HAlign::Center)) {
                    x = cmd.rect.x + (cmd.rect.w - width) * 0.5f;
                } else if (cmd.textAlign == static_cast<int>(UIText::HAlign::Right)) {
                    x = cmd.rect.x + cmd.rect.w - width;
                }
                float y = cmd.rect.y;
                if (cmd.textVAlign == static_cast<int>(UIText::VAlign::Middle)) {
                    y = cmd.rect.y + (cmd.rect.h - lineH) * 0.5f;
                } else if (cmd.textVAlign == static_cast<int>(UIText::VAlign::Bottom)) {
                    y = cmd.rect.y + cmd.rect.h - lineH;
                }
                // HudDrawList has no per-glyph scissor: skip text that would spill outside its
                // clip rectangle (e.g. a partially visible row at the edge of a ScrollView).
                if (cmd.hasClip) {
                    const GuiRect& c = cmd.clip;
                    if (x < c.x - 0.5f || x + width > c.Right() + 0.5f || y < c.y - 0.5f ||
                        y + lineH > c.Bottom() + 0.5f) {
                        break;
                    }
                }
                hud.DrawText(cmd.text, x, y, cmd.fontSize, cmd.color);
                break;
            }
        }
    }
}
} // namespace ge::gui