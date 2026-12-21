#pragma once

// GUI — a custom ECS-driven retained UI framework built specifically for GEngine.
//
// Public entry point. A GuiSystem owns a World (entities + component sparse sets + staged
// systems), a GuiTheme, the current viewport and the per-frame draw list. The runtime uses
// GuiSystem::Get(); tests or embedded tooling can create isolated GuiSystem instances.
//
// Frame pipeline (all executed through World::RunStage):
//   Layout  -> anchor/flex/grid/scroll layout writes UIRect::computed screen rectangles
//   Input   -> hit testing, hover/press/focus, buttons, checkbox, slider, scroll wheel
//   Update  -> user ECS systems (World::AddSystem(SystemStage::Update, ...))
//   Render  -> builds GuiDrawList consumed by GuiSystem::RenderToHud / custom backends

#include "gui/GuiComponents.h"
#include "gui/GuiEcs.h"

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace ge {
class HudDrawList;
}

namespace ge::gui {

class GuiSystem {
public:
    GuiSystem();
    ~GuiSystem();
    GuiSystem(const GuiSystem&) = delete;
    GuiSystem& operator=(const GuiSystem&) = delete;

    // Global instance driven by SceneModule for runtime games and Lua scripts.
    static GuiSystem& Get();

    // ---- lifecycle ----
    void Initialize(int viewportWidth = 1280, int viewportHeight = 720);
    void Shutdown();
    void Clear();
    bool IsInitialized() const { return m_initialized; }
    void SetViewport(int width, int height);
    int ViewportWidth() const { return m_viewportWidth; }
    int ViewportHeight() const { return m_viewportHeight; }

    // ---- ECS access ----
    World& Ecs() { return m_world; }
    const World& Ecs() const { return m_world; }
    size_t EntityCount() const { return m_world.AliveCount(); }
    GuiTheme& Theme() { return m_theme; }
    const GuiTheme& Theme() const { return m_theme; }
    void SetTheme(const GuiTheme& theme);
    void MarkDirty() { m_dirty = true; }
    bool IsDirty() const { return m_dirty; }

    // Text measurement hook used by layout and factories. Default is a deterministic UTF-8
    // estimate (ASCII 0.75em matching the HUD bitmap font, wide glyphs 1.0em); the runtime or an
// embedder can install a precise measurement hook via SetTextMeasure.
    void SetTextMeasure(std::function<float(const std::string&, float)> fn);
    float MeasureText(const std::string& text, float fontSize) const;
    float MeasureTextHeight(const std::string& text, float fontSize) const;

    // ---- entity & widget construction ----
    Entity CreateEntity(const std::string& name = "");
    Entity CreateCanvas(const std::string& name = "Canvas");
    Entity CreatePanel(Entity parent = Entity::Null(), const std::string& name = "Panel");
    Entity CreateLabel(const std::string& text, Entity parent = Entity::Null(),
                       const std::string& name = "Label");
    Entity CreateButton(const std::string& label, std::function<void(Entity)> onClick = {},
                        Entity parent = Entity::Null(), const std::string& name = "Button");
    Entity CreateCheckbox(const std::string& label, bool checked = false,
                          std::function<void(Entity, bool)> onChanged = {},
                          Entity parent = Entity::Null(), const std::string& name = "Checkbox");
    Entity CreateSlider(float minValue, float maxValue, float value,
                        std::function<void(Entity, float)> onChanged = {},
                        Entity parent = Entity::Null(), const std::string& name = "Slider");
    Entity CreateProgressBar(float value, Entity parent = Entity::Null(),
                             const std::string& name = "ProgressBar");
    Entity CreateScrollView(Entity parent = Entity::Null(), const std::string& name = "ScrollView");

    // ---- hierarchy ----
    void SetParent(Entity child, Entity parent, int order = -1);
    Entity ParentOf(Entity entity) const;
    std::vector<Entity> ChildrenOf(Entity entity) const;
    std::vector<Entity> RootEntities();
    // Children ordered by paint order: UIStyle::zIndex, then hierarchy order, then entity id.
    std::vector<Entity> RenderOrderChildren(Entity entity) const;
    // Destroys entity (and optionally its whole subtree) immediately. Safe to call from callbacks.
    void Destroy(Entity entity, bool recursive = true);
    // Queues destruction for the start of the next Update (safe while a system iterates).
    void DestroyDeferred(Entity entity);
    void FlushDestroyed();
    void ClearChildren(Entity parent);

    // ---- common property helpers ----
    void SetRect(Entity entity, float x, float y, float width, float height);
    void SetAnchor(Entity entity, float minX, float minY, float maxX, float maxY);
    void SetSize(Entity entity, float width, float height);
    void SetText(Entity entity, const std::string& text);
    std::string GetText(Entity entity) const;
    void SetVisible(Entity entity, bool visible);
    bool IsVisible(Entity entity) const;
    void SetEnabled(Entity entity, bool enabled);
    bool IsEnabled(Entity entity) const;
    void SetValue(Entity entity, float value);
    float GetValue(Entity entity) const;
    void SetChecked(Entity entity, bool checked);
    bool GetChecked(Entity entity) const;
    void FitToContent(Entity entity);
    Entity FindByName(const std::string& name) const;

    // ---- frame execution ----
    // Layout-only update with zero input (hover/pressed cleared).
    void Update(float dt);
    // Full frame: Layout -> Input -> Update -> (re-layout if dirty) -> Render.
    void Update(float dt, const GuiInputState& input);
    // Polls ge::Input (mouse, wheel, keyboard edges, text input) and runs Update(dt, state).
    void UpdateFromInput(float dt);

    // Rebuilds layout/draw list on demand (also invoked by Render stage every frame).
    void BuildDrawList();
    const std::vector<GuiDrawCommand>& DrawList();
    const std::vector<GuiDrawCommand>& DrawList() const { return m_drawList; }
    size_t DrawCommandCount() const { return m_drawList.size(); }
    // Emits the current GUI draw list into GEngine's runtime HUD command queue.
    void EmitToHud(HudDrawList& hud);
    void RenderToHud(HudDrawList& hud) {
        BuildDrawList();
        EmitToHud(hud);
    }

    // ---- interaction state & events ----
    Entity HoveredEntity() const { return m_hovered; }
    Entity PressedEntity() const { return m_pressed; }
    Entity FocusedEntity() const { return m_focused; }
    bool PollEvent(GuiEvent& out);
    void PushEvent(const GuiEvent& event) { m_events.push_back(event); }
    size_t PendingEventCount() const { return m_events.size(); }
    void ClearEvents() { m_events.clear(); }

    // Packs/unpacks Entity for cross-language handles (Lua integers).
    static uint64_t Pack(Entity entity) { return entity.Pack(); }
    static Entity Unpack(uint64_t packed) { return Entity::Unpack(packed); }

private:
    friend struct GuiLayoutAccess;
    friend struct GuiInputAccess;
    friend struct GuiRenderAccess;

    void RunLayoutSystem(float dt);
    void RunInputSystem(float dt);
    void RunRenderSystem(float dt);
    std::vector<Entity> SortedChildren(Entity entity) const;

    World m_world;
    GuiTheme m_theme;
    std::function<float(const std::string&, float)> m_textMeasure;
    int m_viewportWidth = 1280;
    int m_viewportHeight = 720;
    bool m_initialized = true;
    bool m_dirty = true;

    std::vector<GuiDrawCommand> m_drawList;
    std::vector<GuiEvent> m_events;
    std::vector<uint64_t> m_pendingDestroy;

    const GuiInputState* m_currentInput = nullptr;
    float m_frameDt = 0.0f;
    Entity m_hovered = Entity::Null();
    Entity m_pressed = Entity::Null();
    Entity m_focused = Entity::Null();
    Entity m_dragSlider = Entity::Null();
    Entity m_prevFocused = Entity::Null();
};

} // namespace ge::gui