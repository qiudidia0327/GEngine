#include "gui/GuiSystem.h"

#include <algorithm>
#include <cmath>
#include <functional>
#include <vector>

namespace ge::gui {

namespace {

bool IsInteractive(const World& w, Entity e) {
    if (!w.IsAlive(e)) return false;
    if (const UIButton* b = w.Get<UIButton>(e)) return b->enabled;
    if (const UICheckbox* c = w.Get<UICheckbox>(e)) return c->enabled;
    if (const UISlider* s = w.Get<UISlider>(e)) return s->enabled;
    return false;
}

bool IsFocusable(const World& w, Entity e) {
    if (!IsInteractive(w, e)) return false;
    const UIInteraction* interaction = w.Get<UIInteraction>(e);
    return interaction == nullptr || interaction->visibleInTree;
}

float SliderFraction(const UISlider& s) {
    const float span = s.maxValue - s.minValue;
    if (span <= 1.0e-6f) return 0.0f;
    return std::clamp((s.value - s.minValue) / span, 0.0f, 1.0f);
}

void SnapSliderValue(UISlider& s, float v) {
    float clamped = std::clamp(v, s.minValue, s.maxValue);
    if (s.step > 0.0f) {
        clamped = s.minValue + std::round((clamped - s.minValue) / s.step) * s.step;
        clamped = std::clamp(clamped, s.minValue, s.maxValue);
    }
    s.value = clamped;
}

} // namespace

// Helper accessors kept in an anonymous namespace; RunInputSystem is a member so it can read
// and write the private focus/pressed/drag entities.
namespace {

struct InputQuery {
    GuiSystem& sys;
    World& w;
    const GuiInputState& in;
    std::vector<Entity> roots;

    InputQuery(GuiSystem& s, const GuiInputState& input) : sys(s), w(s.Ecs()), in(input) {
        roots = sys.RootEntities();
    }

    bool PointAllowed(const GuiRect& clip, const Vec2& p, bool clipped) const {
        return !clipped || clip.Contains(p);
    }

    Entity HitTestInteractive(Entity e, const Vec2& p, const GuiRect& clip, bool clipped) const {
        if (!w.IsAlive(e)) return Entity::Null();
        const UIRect* rect = w.Get<UIRect>(e);
        const UIStyle* style = w.Get<UIStyle>(e);
        const UIInteraction* interaction = w.Get<UIInteraction>(e);
        if (rect == nullptr) return Entity::Null();
        if (style != nullptr && !style->visible) return Entity::Null();
        if (interaction != nullptr && !interaction->visibleInTree) return Entity::Null();

        GuiRect localClip = clip;
        bool localClipped = clipped;
        const bool clips = (style != nullptr && style->clipChildren) || w.Has<UIScrollView>(e);
        if (clips) {
            localClip = clipped ? clip.Intersect(rect->computed) : rect->computed;
            localClipped = true;
            if (localClip.IsEmpty() || !localClip.Contains(p)) return Entity::Null();
        }
        if (localClipped && !PointAllowed(localClip, p, true)) return Entity::Null();

        const std::vector<Entity> children = sys.RenderOrderChildren(e);
        for (auto it = children.rbegin(); it != children.rend(); ++it) {
            const Entity hit = HitTestInteractive(*it, p, localClip, localClipped);
            if (!hit.IsNull()) return hit;
        }
        if (IsInteractive(w, e) && rect->computed.Contains(p)) return e;
        return Entity::Null();
    }

    Entity HitTestInteractive(const Vec2& p) const {
        const GuiRect viewport{0.0f, 0.0f, static_cast<float>(sys.ViewportWidth()),
                               static_cast<float>(sys.ViewportHeight())};
        for (auto it = roots.rbegin(); it != roots.rend(); ++it) {
            const Entity hit = HitTestInteractive(*it, p, viewport, false);
            if (!hit.IsNull()) return hit;
        }
        return Entity::Null();
    }

    Entity HitTestScroll(Entity e, const Vec2& p) const {
        if (!w.IsAlive(e)) return Entity::Null();
        const UIRect* rect = w.Get<UIRect>(e);
        const UIStyle* style = w.Get<UIStyle>(e);
        const UIInteraction* interaction = w.Get<UIInteraction>(e);
        if (rect == nullptr) return Entity::Null();
        if (style != nullptr && !style->visible) return Entity::Null();
        if (interaction != nullptr && !interaction->visibleInTree) return Entity::Null();
        // Ancestor clip is enforced by the caller; a scroll view clips its own subtree.
        const bool clips = (style != nullptr && style->clipChildren) || w.Has<UIScrollView>(e);
        GuiRect localClip = rect->computed;
        if (clips && !localClip.Contains(p)) return Entity::Null();
        const std::vector<Entity> children = sys.RenderOrderChildren(e);
        for (auto it = children.rbegin(); it != children.rend(); ++it) {
            if (const UIRect* cr = w.Get<UIRect>(*it)) {
                const UIStyle* cs = w.Get<UIStyle>(*it);
                if (cs != nullptr && !cs->visible) continue;
                if (w.Has<UIScrollView>(*it) || (cs != nullptr && cs->clipChildren)) {
                    if (!cr->computed.Contains(p)) continue;
                }
                const Entity hit = HitTestScroll(*it, p);
                if (!hit.IsNull()) return hit;
            }
        }
        if (w.Has<UIScrollView>(e) && rect->computed.Contains(p)) return e;
        return Entity::Null();
    }

    Entity HitTestScroll(const Vec2& p) const {
        for (auto it = roots.rbegin(); it != roots.rend(); ++it) {
            if (const UIRect* r = w.Get<UIRect>(*it)) {
                // A root canvas may not contain every child if anchors overflow; only cull
                // explicitly clipping roots.
                const UIStyle* s = w.Get<UIStyle>(*it);
                if ((s != nullptr && s->clipChildren || w.Has<UIScrollView>(*it)) &&
                    !r->computed.Contains(p)) {
                    continue;
                }
            }
            const Entity hit = HitTestScroll(*it, p);
            if (!hit.IsNull()) return hit;
        }
        return Entity::Null();
    }

    void CollectFocusable(Entity e, std::vector<Entity>& out) const {
        if (!w.IsAlive(e)) return;
        const UIStyle* style = w.Get<UIStyle>(e);
        const UIInteraction* interaction = w.Get<UIInteraction>(e);
        if (style != nullptr && !style->visible) return;
        if (interaction != nullptr && !interaction->visibleInTree) return;
        for (Entity child : sys.RenderOrderChildren(e)) CollectFocusable(child, out);
        if (IsFocusable(w, e)) out.push_back(e);
    }

    std::vector<Entity> FocusableList() const {
        std::vector<Entity> out;
        for (Entity root : roots) CollectFocusable(root, out);
        return out;
    }
};

} // namespace

void GuiSystem::RunInputSystem(float dt) {
    (void)dt;
    if (m_currentInput == nullptr) return;
    const GuiInputState& in = *m_currentInput;
    World& w = m_world;

    // Reset per-frame interaction flags.
    w.ForEach<UIInteraction>([](Entity, UIInteraction& i) {
        i.hovered = false;
        i.pressed = false;
        i.focused = false;
    });

    // Drop stale references (entities may have been destroyed by callbacks or direct ECS use).
    if (!w.IsAlive(m_pressed)) m_pressed = Entity::Null();
    if (!w.IsAlive(m_dragSlider)) m_dragSlider = Entity::Null();
    if (!w.IsAlive(m_focused)) m_focused = Entity::Null();

    InputQuery query(*this, in);

    auto activate = [&](Entity e) {
        if (!w.IsAlive(e)) return;
        if (UIButton* b = w.Get<UIButton>(e)) {
            if (!b->enabled) return;
            const std::function<void(Entity)> cb = b->onClick;
            PushEvent(GuiEvent{GuiEvent::Type::Click, e, 0.0f, false});
            m_dirty = true;
            if (cb) cb(e);
            return;
        }
        if (UICheckbox* c = w.Get<UICheckbox>(e)) {
            if (!c->enabled) return;
            c->checked = !c->checked;
            const bool checked = c->checked;
            const std::function<void(Entity, bool)> cb = c->onChanged;
            PushEvent(GuiEvent{GuiEvent::Type::CheckedChanged, e, 0.0f, checked});
            m_dirty = true;
            if (cb) cb(e, checked);
        }
    };

    auto setSliderFromMouse = [&](Entity e, float mouseX) {
        if (!w.IsAlive(e)) return;
        UISlider* slider = w.Get<UISlider>(e);
        const UIRect* rect = w.Get<UIRect>(e);
        if (slider == nullptr || rect == nullptr || !slider->enabled) return;
        const float knob = 8.0f;
        const float usable = std::max(1.0f, rect->computed.w - knob * 2.0f);
        const float t = std::clamp((mouseX - (rect->computed.x + knob)) / usable, 0.0f, 1.0f);
        const float raw = slider->minValue + t * (slider->maxValue - slider->minValue);
        const float oldValue = slider->value;
        SnapSliderValue(*slider, raw);
        if (slider->value == oldValue) return;
        const float value = slider->value;
        const std::function<void(Entity, float)> cb = slider->onChanged;
        PushEvent(GuiEvent{GuiEvent::Type::ValueChanged, e, value, false});
        m_dirty = true;
        if (cb) cb(e, value);
    };

    // ---- hover + wheel ----
    const Entity hover = query.HitTestInteractive(in.mousePos);
    m_hovered = hover;
    if (!hover.IsNull()) {
        if (UIInteraction* interaction = w.Get<UIInteraction>(hover)) interaction->hovered = true;
    }
    if (in.wheel != 0.0f || in.horizontalWheel != 0.0f) {
        const Entity scrollEntity = query.HitTestScroll(in.mousePos);
        if (!scrollEntity.IsNull()) {
            if (UIScrollView* sv = w.Get<UIScrollView>(scrollEntity)) {
                const UIRect* rect = w.Get<UIRect>(scrollEntity);
                const UILayout* layout = w.Get<UILayout>(scrollEntity);
                GuiPadding pad;
                if (layout != nullptr) pad = layout->padding;
                const float viewW = rect != nullptr ? rect->computed.w - pad.Horizontal() : 0.0f;
                const float viewH = rect != nullptr ? rect->computed.h - pad.Vertical() : 0.0f;
                const float maxX =
                    sv->horizontal ? std::max(0.0f, sv->measuredContent.x - viewW) : 0.0f;
                const float maxY = sv->vertical ? std::max(0.0f, sv->measuredContent.y - viewH) : 0.0f;
                if (sv->vertical && in.wheel != 0.0f) {
                    sv->scroll.y = std::clamp(sv->scroll.y - in.wheel * sv->wheelStep, 0.0f, maxY);
                }
                if (sv->horizontal && in.horizontalWheel != 0.0f) {
                    sv->scroll.x =
                        std::clamp(sv->scroll.x - in.horizontalWheel * sv->wheelStep, 0.0f, maxX);
                }
                m_dirty = true;
            }
        }
    }

    // ---- focus navigation ----
    if (in.keyTab) {
        const std::vector<Entity> list = query.FocusableList();
        if (!list.empty()) {
            size_t next = 0;
            for (size_t i = 0; i < list.size(); ++i) {
                if (list[i] == m_focused) {
                    next = (i + 1) % list.size();
                    break;
                }
            }
            m_focused = list[next];
        } else {
            m_focused = Entity::Null();
        }
    }
    if (!m_focused.IsNull() && !IsFocusable(w, m_focused)) m_focused = Entity::Null();

    if (in.keyEscape) {
        if (m_pressed != Entity::Null()) {
            if (UIInteraction* pi = w.Get<UIInteraction>(m_pressed)) pi->pressed = false;
            if (UISlider* s = w.Get<UISlider>(m_pressed)) s->dragging = false;
        }
        m_pressed = Entity::Null();
        m_dragSlider = Entity::Null();
    }

    if (in.keyEnter || in.keySpace) {
        if (!m_focused.IsNull()) activate(m_focused);
    }

    // Arrow keys / Home / End adjust a focused slider.
    if (!m_focused.IsNull()) {
        if (UISlider* slider = w.Get<UISlider>(m_focused)) {
            if (slider->enabled) {
                const float span = slider->maxValue - slider->minValue;
                const float step = slider->step > 0.0f ? slider->step : std::max(span / 20.0f, 1.0e-4f);
                float delta = 0.0f;
                if (in.keyLeft || in.keyDown) delta -= step;
                if (in.keyRight || in.keyUp) delta += step;
                float target = slider->value;
                if (in.keyHome) target = slider->minValue;
                else if (in.keyEnd) target = slider->maxValue;
                else if (delta != 0.0f) target = slider->minValue + SliderFraction(*slider) * span + delta;
                const float oldValue = slider->value;
                SnapSliderValue(*slider, target);
                if (slider->value != oldValue) {
                    const float value = slider->value;
                    const std::function<void(Entity, float)> cb = slider->onChanged;
                    PushEvent(GuiEvent{GuiEvent::Type::ValueChanged, m_focused, value, false});
                    m_dirty = true;
                    if (cb) cb(m_focused, value);
                }
            }
        }
    }

    // ---- pointer press ----
    if (in.mousePressed) {
        const Entity hit = query.HitTestInteractive(in.mousePos);
        if (!hit.IsNull()) {
            m_focused = hit;
            m_pressed = hit;
            if (UIInteraction* interaction = w.Get<UIInteraction>(hit)) interaction->pressed = true;
            if (UISlider* slider = w.Get<UISlider>(hit)) {
                slider->dragging = true;
                m_dragSlider = hit;
                setSliderFromMouse(hit, in.mousePos.x);
            }
        } else {
            m_pressed = Entity::Null();
            m_dragSlider = Entity::Null();
            m_focused = Entity::Null();
        }
    }

    // ---- slider drag ----
    if (!m_dragSlider.IsNull() && w.IsAlive(m_dragSlider)) {
        UISlider* slider = w.Get<UISlider>(m_dragSlider);
        if (slider != nullptr && slider->dragging) {
            if (in.mouseDown) {
                setSliderFromMouse(m_dragSlider, in.mousePos.x);
            } else if (!in.mousePressed) {
                slider->dragging = false;
                m_dragSlider = Entity::Null();
            }
        } else {
            m_dragSlider = Entity::Null();
        }
    }

    // ---- pointer release ----
    if (in.mouseReleased) {
        if (!m_pressed.IsNull() && w.IsAlive(m_pressed)) {
            const Entity pressed = m_pressed;
            m_pressed = Entity::Null();
            if (UIInteraction* interaction = w.Get<UIInteraction>(pressed)) interaction->pressed = false;
            if (UISlider* slider = w.Get<UISlider>(pressed)) {
                slider->dragging = false;
                if (m_dragSlider == pressed) m_dragSlider = Entity::Null();
            } else {
                const Entity releasedOver = query.HitTestInteractive(in.mousePos);
                if (releasedOver == pressed) activate(pressed);
            }
        }
        m_dragSlider = Entity::Null();
    }

    // ---- pressed / focused visual flags ----
    if (!m_pressed.IsNull() && w.IsAlive(m_pressed)) {
        if (UIInteraction* interaction = w.Get<UIInteraction>(m_pressed)) {
            interaction->pressed = in.mouseDown;
            interaction->hovered = interaction->hovered || (m_hovered == m_pressed);
        }
    }
    if (!m_focused.IsNull() && w.IsAlive(m_focused)) {
        if (UIInteraction* interaction = w.Get<UIInteraction>(m_focused)) interaction->focused = true;
    }
}

} // namespace ge::gui