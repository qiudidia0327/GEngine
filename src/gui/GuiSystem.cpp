#include "gui/GuiSystem.h"

#include "platform/Input.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace ge::gui {

namespace {

uint32_t NextUtf8Codepoint(const std::string& s, size_t& i) {
    if (i >= s.size()) return 0;
    const unsigned char c = static_cast<unsigned char>(s[i]);
    if (c < 0x80) {
        ++i;
        return c;
    }
    uint32_t cp = 0;
    int extra = 0;
    if ((c & 0xE0) == 0xC0) {
        cp = c & 0x1F;
        extra = 1;
    } else if ((c & 0xF0) == 0xE0) {
        cp = c & 0x0F;
        extra = 2;
    } else if ((c & 0xF8) == 0xF0) {
        cp = c & 0x07;
        extra = 3;
    } else {
        ++i;
        return 0xFFFD;
    }
    ++i;
    for (int k = 0; k < extra && i < s.size(); ++k, ++i) {
        const unsigned char cc = static_cast<unsigned char>(s[i]);
        if ((cc & 0xC0) != 0x80) break;
        cp = (cp << 6) | (cc & 0x3F);
    }
    return cp;
}

float DefaultTextMeasure(const std::string& text, float fontSize) {
    const float size = fontSize > 0.0f ? fontSize : 16.0f;
    float maxWidth = 0.0f;
    float lineWidth = 0.0f;
    size_t i = 0;
    while (i < text.size()) {
        const uint32_t cp = NextUtf8Codepoint(text, i);
        if (cp == '\n') {
            maxWidth = std::max(maxWidth, lineWidth);
            lineWidth = 0.0f;
            continue;
        }
        if (cp == '\r') continue;
        if (cp < 0x80) {
            // Matches the runtime HUD bitmap font advance (6/8 of the glyph cell = 0.75em).
            lineWidth += 0.75f * size;
        } else if (cp >= 0x2E80) {
            lineWidth += 1.0f * size;
        } else {
            lineWidth += 0.65f * size;
        }
    }
    return std::max(maxWidth, lineWidth);
}

} // namespace

GuiSystem::GuiSystem() {
    m_textMeasure = DefaultTextMeasure;
    m_world.AddSystem(SystemStage::Layout, "gui.layout",
                      [this](float dt) { RunLayoutSystem(dt); });
    m_world.AddSystem(SystemStage::Input, "gui.input", [this](float dt) { RunInputSystem(dt); });
    m_world.AddSystem(SystemStage::Render, "gui.render",
                      [this](float dt) { RunRenderSystem(dt); });
}

GuiSystem::~GuiSystem() = default;

GuiSystem& GuiSystem::Get() {
    static GuiSystem instance;
    return instance;
}

void GuiSystem::Initialize(int viewportWidth, int viewportHeight) {
    m_viewportWidth = std::max(1, viewportWidth);
    m_viewportHeight = std::max(1, viewportHeight);
    m_initialized = true;
    m_dirty = true;
}

void GuiSystem::Shutdown() {
    Clear();
    m_initialized = false;
}

void GuiSystem::Clear() {
    m_world.Clear();
    m_drawList.clear();
    m_events.clear();
    m_pendingDestroy.clear();
    m_hovered = Entity::Null();
    m_pressed = Entity::Null();
    m_focused = Entity::Null();
    m_dragSlider = Entity::Null();
    m_prevFocused = Entity::Null();
    m_dirty = true;
}

void GuiSystem::SetViewport(int width, int height) {
    const int w = std::max(1, width);
    const int h = std::max(1, height);
    if (w == m_viewportWidth && h == m_viewportHeight) return;
    m_viewportWidth = w;
    m_viewportHeight = h;
    m_dirty = true;
}

void GuiSystem::SetTheme(const GuiTheme& theme) {
    m_theme = theme;
    m_dirty = true;
}

void GuiSystem::SetTextMeasure(std::function<float(const std::string&, float)> fn) {
    m_textMeasure = fn ? std::move(fn) : DefaultTextMeasure;
    m_dirty = true;
}

float GuiSystem::MeasureText(const std::string& text, float fontSize) const {
    if (text.empty()) return 0.0f;
    return m_textMeasure ? m_textMeasure(text, fontSize) : DefaultTextMeasure(text, fontSize);
}

float GuiSystem::MeasureTextHeight(const std::string& text, float fontSize) const {
    const float size = fontSize > 0.0f ? fontSize : 16.0f;
    int lines = 1;
    size_t i = 0;
    while (i < text.size()) {
        const uint32_t cp = NextUtf8Codepoint(text, i);
        if (cp == '\n') ++lines;
    }
    return static_cast<float>(lines) * size * 1.25f;
}

// ---------------------------------------------------------------------------
// Entity / widget construction
// ---------------------------------------------------------------------------

Entity GuiSystem::CreateEntity(const std::string& name) {
    Entity e = m_world.Create();
    m_world.Emplace<UIHierarchy>(e);
    m_world.Emplace<UIRect>(e);
    UIStyle style;
    style.border = m_theme.border;
    style.textColor = m_theme.text;
    style.fontSize = m_theme.fontSize;
    m_world.Emplace<UIStyle>(e, style);
    m_world.Emplace<UIInteraction>(e);
    if (!name.empty()) m_world.Emplace<UIName>(e, UIName{name});
    m_dirty = true;
    return e;
}

Entity GuiSystem::CreateCanvas(const std::string& name) {
    Entity e = CreateEntity(name);
    if (UIRect* r = m_world.Get<UIRect>(e)) {
        r->anchorMin = Vec2{0.0f, 0.0f};
        r->anchorMax = Vec2{1.0f, 1.0f};
        r->size = Vec2{0.0f, 0.0f};
        r->pos = Vec2{0.0f, 0.0f};
    }
    if (UIStyle* s = m_world.Get<UIStyle>(e)) {
        s->background = Vec4{0.0f, 0.0f, 0.0f, 0.0f};
        s->borderWidth = 0.0f;
    }
    m_world.Emplace<UILayout>(e);
    return e;
}

Entity GuiSystem::CreatePanel(Entity parent, const std::string& name) {
    Entity e = CreateEntity(name);
    if (UIRect* r = m_world.Get<UIRect>(e)) r->size = Vec2{240.0f, 160.0f};
    if (UIStyle* s = m_world.Get<UIStyle>(e)) {
        s->background = m_theme.panel;
        s->border = m_theme.border;
        s->borderWidth = m_theme.borderWidth;
        s->borderRadius = m_theme.radius;
    }
    UILayout layout;
    layout.padding = GuiPadding(12.0f);
    layout.gap = m_theme.gap;
    m_world.Emplace<UILayout>(e, layout);
    if (!parent.IsNull()) SetParent(e, parent);
    return e;
}

Entity GuiSystem::CreateLabel(const std::string& text, Entity parent, const std::string& name) {
    Entity e = CreateEntity(name);
    const float fontSize = m_theme.fontSize;
    if (UIStyle* s = m_world.Get<UIStyle>(e)) {
        s->textColor = m_theme.text;
        s->fontSize = fontSize;
    }
    UIText t;
    t.text = text;
    t.fontSize = 0.0f;
    t.hAlign = UIText::HAlign::Left;
    t.vAlign = UIText::VAlign::Middle;
    m_world.Emplace<UIText>(e, t);
    if (UIRect* r = m_world.Get<UIRect>(e)) {
        r->size = Vec2{std::max(8.0f, MeasureText(text, fontSize) + 8.0f), fontSize * 1.5f + 4.0f};
    }
    if (!parent.IsNull()) SetParent(e, parent);
    return e;
}

Entity GuiSystem::CreateButton(const std::string& label, std::function<void(Entity)> onClick,
                               Entity parent, const std::string& name) {
    Entity e = CreateEntity(name);
    const float fontSize = m_theme.fontSize;
    if (UIStyle* s = m_world.Get<UIStyle>(e)) {
        s->borderRadius = m_theme.radius;
        s->borderWidth = m_theme.borderWidth;
        s->border = m_theme.border;
        s->textColor = m_theme.text;
        s->fontSize = fontSize;
    }
    UIText t;
    t.text = label;
    t.hAlign = UIText::HAlign::Center;
    t.vAlign = UIText::VAlign::Middle;
    t.paddingX = 12.0f;
    m_world.Emplace<UIText>(e, t);
    UIButton b;
    b.variant = UIButton::Variant::Secondary;
    b.enabled = true;
    b.onClick = std::move(onClick);
    m_world.Emplace<UIButton>(e, std::move(b));
    if (UIRect* r = m_world.Get<UIRect>(e)) {
        r->size = Vec2{std::max(96.0f, MeasureText(label, fontSize) + 32.0f), m_theme.buttonHeight};
    }
    if (!parent.IsNull()) SetParent(e, parent);
    return e;
}

Entity GuiSystem::CreateCheckbox(const std::string& label, bool checked,
                                 std::function<void(Entity, bool)> onChanged, Entity parent,
                                 const std::string& name) {
    Entity e = CreateEntity(name);
    const float fontSize = m_theme.fontSize;
    if (UIStyle* s = m_world.Get<UIStyle>(e)) {
        s->textColor = m_theme.text;
        s->fontSize = fontSize;
    }
    UIText t;
    t.text = label;
    t.hAlign = UIText::HAlign::Left;
    t.vAlign = UIText::VAlign::Middle;
    t.paddingX = 26.0f;
    m_world.Emplace<UIText>(e, t);
    UICheckbox c;
    c.checked = checked;
    c.enabled = true;
    c.onChanged = std::move(onChanged);
    m_world.Emplace<UICheckbox>(e, std::move(c));
    if (UIRect* r = m_world.Get<UIRect>(e)) {
        r->size = Vec2{26.0f + MeasureText(label, fontSize) + 8.0f, 24.0f};
    }
    if (!parent.IsNull()) SetParent(e, parent);
    return e;
}

Entity GuiSystem::CreateSlider(float minValue, float maxValue, float value,
                               std::function<void(Entity, float)> onChanged, Entity parent,
                               const std::string& name) {
    Entity e = CreateEntity(name);
    if (UIStyle* s = m_world.Get<UIStyle>(e)) {
        s->textColor = m_theme.text;
        s->borderRadius = 4.0f;
    }
    UISlider slider;
    if (maxValue < minValue) std::swap(minValue, maxValue);
    slider.minValue = minValue;
    slider.maxValue = maxValue;
    slider.value = std::clamp(value, minValue, maxValue);
    slider.onChanged = std::move(onChanged);
    m_world.Emplace<UISlider>(e, std::move(slider));
    if (UIRect* r = m_world.Get<UIRect>(e)) r->size = Vec2{200.0f, 26.0f};
    if (!parent.IsNull()) SetParent(e, parent);
    return e;
}

Entity GuiSystem::CreateProgressBar(float value, Entity parent, const std::string& name) {
    Entity e = CreateEntity(name);
    if (UIStyle* s = m_world.Get<UIStyle>(e)) {
        s->textColor = m_theme.text;
        s->borderRadius = 4.0f;
    }
    UIProgressBar bar;
    bar.value = value;
    bar.minValue = 0.0f;
    bar.maxValue = 1.0f;
    m_world.Emplace<UIProgressBar>(e, bar);
    if (UIRect* r = m_world.Get<UIRect>(e)) r->size = Vec2{200.0f, 20.0f};
    if (!parent.IsNull()) SetParent(e, parent);
    return e;
}

Entity GuiSystem::CreateScrollView(Entity parent, const std::string& name) {
    Entity e = CreateEntity(name);
    if (UIStyle* s = m_world.Get<UIStyle>(e)) {
        s->background = m_theme.panel;
        s->border = m_theme.border;
        s->borderWidth = m_theme.borderWidth;
        s->borderRadius = m_theme.radius;
        s->clipChildren = true;
    }
    UILayout layout;
    layout.kind = UILayout::Kind::Column;
    layout.padding = GuiPadding(10.0f);
    layout.gap = m_theme.gap;
    m_world.Emplace<UILayout>(e, layout);
    UIScrollView view;
    m_world.Emplace<UIScrollView>(e, view);
    if (UIRect* r = m_world.Get<UIRect>(e)) r->size = Vec2{260.0f, 180.0f};
    if (!parent.IsNull()) SetParent(e, parent);
    return e;
}

// ---------------------------------------------------------------------------
// Hierarchy
// ---------------------------------------------------------------------------

void GuiSystem::SetParent(Entity child, Entity parent, int order) {
    if (!m_world.IsAlive(child)) return;
    UIHierarchy* childHierarchy = m_world.Get<UIHierarchy>(child);
    if (childHierarchy == nullptr) return;
    if (!parent.IsNull()) {
        if (!m_world.IsAlive(parent) || !m_world.Has<UIHierarchy>(parent) || parent == child) return;
        // Reject parenting onto own descendant.
        Entity walk = parent;
        while (!walk.IsNull()) {
            if (walk == child) return;
            const UIHierarchy* h = m_world.Get<UIHierarchy>(walk);
            walk = h != nullptr ? h->parent : Entity::Null();
        }
    }
    const Entity oldParent = childHierarchy->parent;
    if (!oldParent.IsNull() && m_world.IsAlive(oldParent)) {
        if (UIHierarchy* old = m_world.Get<UIHierarchy>(oldParent)) {
            old->children.erase(std::remove(old->children.begin(), old->children.end(), child),
                                old->children.end());
        }
    }
    childHierarchy->parent = parent;
    int newOrder = order;
    if (!parent.IsNull()) {
        UIHierarchy* ph = m_world.Get<UIHierarchy>(parent);
        if (ph == nullptr) return;
        if (newOrder < 0) {
            newOrder = 0;
            for (Entity sibling : ph->children) {
                if (const UIHierarchy* sh = m_world.Get<UIHierarchy>(sibling)) {
                    newOrder = std::max(newOrder, sh->order + 1);
                }
            }
        }
        childHierarchy->order = newOrder;
        ph->children.erase(std::remove(ph->children.begin(), ph->children.end(), child),
                           ph->children.end());
        ph->children.push_back(child);
    } else if (newOrder >= 0) {
        childHierarchy->order = newOrder;
    }
    m_dirty = true;
}

Entity GuiSystem::ParentOf(Entity entity) const {
    const UIHierarchy* h = m_world.Get<UIHierarchy>(entity);
    return h != nullptr ? h->parent : Entity::Null();
}

std::vector<Entity> GuiSystem::ChildrenOf(Entity entity) const {
    std::vector<Entity> out;
    const UIHierarchy* h = m_world.Get<UIHierarchy>(entity);
    if (h == nullptr) return out;
    for (Entity child : h->children) {
        if (m_world.IsAlive(child)) out.push_back(child);
    }
    return out;
}

std::vector<Entity> GuiSystem::RootEntities() {
    std::vector<Entity> roots;
    m_world.ForEach<UIHierarchy, UIRect>([&](Entity e, UIHierarchy& h, UIRect&) {
        if (h.parent.IsNull() || !m_world.IsAlive(h.parent)) roots.push_back(e);
    });
    std::sort(roots.begin(), roots.end(), [&](Entity a, Entity b) {
        const UIHierarchy* ha = m_world.Get<UIHierarchy>(a);
        const UIHierarchy* hb = m_world.Get<UIHierarchy>(b);
        const int oa = ha ? ha->order : 0;
        const int ob = hb ? hb->order : 0;
        if (oa != ob) return oa < ob;
        return a.index < b.index;
    });
    return roots;
}

void GuiSystem::Destroy(Entity entity, bool recursive) {
    if (!m_world.IsAlive(entity)) return;
    if (recursive) {
        const std::vector<Entity> children = ChildrenOf(entity);
        for (Entity child : children) Destroy(child, true);
    }
    if (const UIHierarchy* h = m_world.Get<UIHierarchy>(entity)) {
        if (!h->parent.IsNull() && m_world.IsAlive(h->parent)) {
            if (UIHierarchy* ph = m_world.Get<UIHierarchy>(h->parent)) {
                ph->children.erase(
                    std::remove(ph->children.begin(), ph->children.end(), entity),
                    ph->children.end());
            }
        }
    }
    if (m_hovered == entity) m_hovered = Entity::Null();
    if (m_pressed == entity) m_pressed = Entity::Null();
    if (m_focused == entity) m_focused = Entity::Null();
    if (m_prevFocused == entity) m_prevFocused = Entity::Null();
    if (m_dragSlider == entity) m_dragSlider = Entity::Null();
    m_world.Destroy(entity);
    m_dirty = true;
}

void GuiSystem::DestroyDeferred(Entity entity) {
    if (!entity.IsNull()) m_pendingDestroy.push_back(entity.Pack());
}

void GuiSystem::FlushDestroyed() {
    if (m_pendingDestroy.empty()) return;
    std::vector<uint64_t> pending = std::move(m_pendingDestroy);
    m_pendingDestroy.clear();
    for (uint64_t packed : pending) {
        const Entity e = Entity::Unpack(packed);
        if (m_world.IsAlive(e)) Destroy(e, true);
    }
}

void GuiSystem::ClearChildren(Entity parent) {
    if (!m_world.IsAlive(parent)) return;
    const std::vector<Entity> children = ChildrenOf(parent);
    for (Entity child : children) Destroy(child, true);
    if (UIHierarchy* h = m_world.Get<UIHierarchy>(parent)) h->children.clear();
    m_dirty = true;
}

// ---------------------------------------------------------------------------
// Property helpers
// ---------------------------------------------------------------------------

void GuiSystem::SetRect(Entity entity, float x, float y, float width, float height) {
    UIRect* r = m_world.Get<UIRect>(entity);
    if (r == nullptr) return;
    r->pos = Vec2{x, y};
    r->size = Vec2{std::max(0.0f, width), std::max(0.0f, height)};
    m_dirty = true;
}

void GuiSystem::SetAnchor(Entity entity, float minX, float minY, float maxX, float maxY) {
    UIRect* r = m_world.Get<UIRect>(entity);
    if (r == nullptr) return;
    r->anchorMin = Vec2{std::clamp(minX, 0.0f, 1.0f), std::clamp(minY, 0.0f, 1.0f)};
    r->anchorMax = Vec2{std::clamp(maxX, 0.0f, 1.0f), std::clamp(maxY, 0.0f, 1.0f)};
    m_dirty = true;
}

void GuiSystem::SetSize(Entity entity, float width, float height) {
    UIRect* r = m_world.Get<UIRect>(entity);
    if (r == nullptr) return;
    r->size = Vec2{std::max(0.0f, width), std::max(0.0f, height)};
    m_dirty = true;
}

void GuiSystem::SetText(Entity entity, const std::string& text) {
    UIText* t = m_world.Get<UIText>(entity);
    if (t == nullptr) return;
    t->text = text;
    FitToContent(entity);
    m_dirty = true;
}

std::string GuiSystem::GetText(Entity entity) const {
    const UIText* t = m_world.Get<UIText>(entity);
    return t != nullptr ? t->text : std::string();
}

void GuiSystem::SetVisible(Entity entity, bool visible) {
    UIStyle* s = m_world.Get<UIStyle>(entity);
    if (s == nullptr) return;
    s->visible = visible;
    if (!visible) {
        if (m_hovered == entity) m_hovered = Entity::Null();
        if (m_focused == entity) m_focused = Entity::Null();
    }
    m_dirty = true;
}

bool GuiSystem::IsVisible(Entity entity) const {
    const UIStyle* s = m_world.Get<UIStyle>(entity);
    return s != nullptr && s->visible;
}

void GuiSystem::SetEnabled(Entity entity, bool enabled) {
    if (UIButton* b = m_world.Get<UIButton>(entity)) b->enabled = enabled;
    if (UICheckbox* c = m_world.Get<UICheckbox>(entity)) c->enabled = enabled;
    if (UISlider* s = m_world.Get<UISlider>(entity)) s->enabled = enabled;
    if (!enabled && m_focused == entity) m_focused = Entity::Null();
    m_dirty = true;
}

bool GuiSystem::IsEnabled(Entity entity) const {
    if (const UIButton* b = m_world.Get<UIButton>(entity)) return b->enabled;
    if (const UICheckbox* c = m_world.Get<UICheckbox>(entity)) return c->enabled;
    if (const UISlider* s = m_world.Get<UISlider>(entity)) return s->enabled;
    return true;
}

void GuiSystem::SetValue(Entity entity, float value) {
    if (UISlider* s = m_world.Get<UISlider>(entity)) {
        float v = std::clamp(value, s->minValue, s->maxValue);
        if (s->step > 0.0f) {
            v = s->minValue + std::round((v - s->minValue) / s->step) * s->step;
            v = std::clamp(v, s->minValue, s->maxValue);
        }
        if (s->value != v) {
            s->value = v;
            m_dirty = true;
        }
        return;
    }
    if (UIProgressBar* p = m_world.Get<UIProgressBar>(entity)) {
        p->value = std::clamp(value, p->minValue, p->maxValue);
        m_dirty = true;
    }
}

float GuiSystem::GetValue(Entity entity) const {
    if (const UISlider* s = m_world.Get<UISlider>(entity)) return s->value;
    if (const UIProgressBar* p = m_world.Get<UIProgressBar>(entity)) return p->value;
    return 0.0f;
}

void GuiSystem::SetChecked(Entity entity, bool checked) {
    if (UICheckbox* c = m_world.Get<UICheckbox>(entity)) {
        c->checked = checked;
        m_dirty = true;
    }
}

bool GuiSystem::GetChecked(Entity entity) const {
    const UICheckbox* c = m_world.Get<UICheckbox>(entity);
    return c != nullptr && c->checked;
}

void GuiSystem::FitToContent(Entity entity) {
    UIRect* r = m_world.Get<UIRect>(entity);
    const UIText* t = m_world.Get<UIText>(entity);
    const UIStyle* style = m_world.Get<UIStyle>(entity);
    if (r == nullptr || t == nullptr) return;
    const float fontSize = t->fontSize > 0.0f ? t->fontSize : (style ? style->fontSize : 16.0f);
    const float textWidth = MeasureText(t->text, fontSize) + t->paddingX * 2.0f;
    if (m_world.Has<UIButton>(entity)) {
        r->size.x = std::max(96.0f, textWidth + 24.0f);
        r->size.y = std::max(m_theme.buttonHeight, fontSize * 1.5f + 14.0f);
    } else if (m_world.Has<UICheckbox>(entity)) {
        r->size.x = 26.0f + MeasureText(t->text, fontSize) + 8.0f;
        r->size.y = std::max(24.0f, fontSize * 1.5f);
    } else if (m_world.Has<UIProgressBar>(entity)) {
        // Progress bar keeps its configured size.
    } else {
        r->size.x = std::max(8.0f, textWidth + 8.0f);
        r->size.y = std::max(fontSize * 1.5f, MeasureTextHeight(t->text, fontSize) + 4.0f);
    }
    m_dirty = true;
}

Entity GuiSystem::FindByName(const std::string& name) const {
    Entity found = Entity::Null();
    const_cast<World&>(m_world).ForEach<UIName>([&](Entity e, UIName& n) {
        if (found.IsNull() && n.value == name) found = e;
    });
    return found;
}

// ---------------------------------------------------------------------------
// Frame execution
// ---------------------------------------------------------------------------

void GuiSystem::Update(float dt) {
    static const GuiInputState empty;
    Update(dt, empty);
}

void GuiSystem::Update(float dt, const GuiInputState& input) {
    if (!m_initialized) return;
    FlushDestroyed();
    m_currentInput = &input;
    m_frameDt = dt;
    m_dirty = true; // recompute each frame: cheap, keeps user mutations and viewport changes coherent
    m_world.RunStage(SystemStage::Layout, dt);
    m_world.RunStage(SystemStage::Input, dt);
    m_world.RunStage(SystemStage::Update, dt);
    if (m_dirty) m_world.RunStage(SystemStage::Layout, dt);
    m_world.RunStage(SystemStage::Render, dt);
    m_currentInput = nullptr;
}

void GuiSystem::UpdateFromInput(float dt) {
    const Input& in = Input::Get();
    GuiInputState state;
    state.mousePos = in.MousePosition();
    state.mouseDown = in.MouseDown(MouseButton::Left);
    state.mousePressed = in.MousePressed(MouseButton::Left);
    state.mouseReleased = in.MouseReleased(MouseButton::Left);
    state.wheel = in.MouseWheel();
    state.keyTab = in.KeyPressed(Key::Tab);
    state.keyEnter = in.KeyPressed(Key::Enter);
    state.keySpace = in.KeyPressed(Key::Space);
    state.keyEscape = in.KeyPressed(Key::Escape);
    state.keyLeft = in.KeyPressed(Key::Left);
    state.keyRight = in.KeyPressed(Key::Right);
    state.keyUp = in.KeyPressed(Key::Up);
    state.keyDown = in.KeyPressed(Key::Down);
    state.keyHome = in.KeyPressed(Key::Home);
    state.keyEnd = in.KeyPressed(Key::End);
    state.keyBackspace = in.KeyPressed(Key::Backspace);
    state.keyDelete = in.KeyPressed(Key::Delete);
    state.textInput = in.TextInput();
    Update(dt, state);
}

void GuiSystem::BuildDrawList() {
    if (m_dirty) {
        m_world.RunStage(SystemStage::Layout, 0.0f);
        m_dirty = false;
    }
    m_world.RunStage(SystemStage::Render, 0.0f);
}

const std::vector<GuiDrawCommand>& GuiSystem::DrawList() {
    BuildDrawList();
    return m_drawList;
}

bool GuiSystem::PollEvent(GuiEvent& out) {
    if (m_events.empty()) return false;
    out = m_events.front();
    m_events.erase(m_events.begin());
    return true;
}

} // namespace ge::gui