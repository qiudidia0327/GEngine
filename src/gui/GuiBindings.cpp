#include "gui/GuiBindings.h"

#include "gui/GuiSystem.h"
#include "scripting/LuaApiRegistry.h"
#include "scripting/LuaVM.h"
#include "scripting/LuaVMInternal.h"

#include <string>

namespace ge {

using namespace ge::gui;

namespace {

Entity FromHandle(uint64_t packed) {
    if (packed == 0) return Entity::Null();
    const Entity e = Entity::Unpack(packed);
    return GuiSystem::Get().Ecs().IsAlive(e) ? e : Entity::Null();
}

Entity OptionalParent(const sol::optional<uint64_t>& packed) {
    if (!packed) return Entity::Null();
    return FromHandle(*packed);
}

std::string OptionalName(const sol::optional<std::string>& name, const char* fallback) {
    return name ? *name : std::string(fallback);
}

uint64_t Handle(Entity e) { return e.IsNull() ? 0 : e.Pack(); }

void AddGuiApi(const char* name, const char* signature, const char* description,
               std::vector<std::string> params = {}, const char* returns = "") {
    LuaApiFunction fn;
    fn.name = name;
    fn.category = "gui";
    fn.signature = signature;
    fn.description = description;
    fn.params = std::move(params);
    fn.returns = returns;
    fn.apiVersion = "4.1";
    LuaApiRegistry::Get().Add(std::move(fn));
}

} // namespace

void RegisterGuiBindings(sol::table& ge, LuaVM& vm) {
    (void)vm;
    sol::state_view lua(ge.lua_state());
    sol::table gui = lua.create_table();
    ge["gui"] = gui;

    // ---- lifecycle / construction ----
    gui.set_function("clear", []() { GuiSystem::Get().Clear(); });
    gui.set_function("entity_count", []() -> int {
        return static_cast<int>(GuiSystem::Get().EntityCount());
    });
    gui.set_function("canvas", [](sol::optional<std::string> name) -> uint64_t {
        return Handle(GuiSystem::Get().CreateCanvas(OptionalName(name, "Canvas")));
    });
    gui.set_function("panel", [](sol::optional<uint64_t> parent,
                                 sol::optional<std::string> name) -> uint64_t {
        return Handle(GuiSystem::Get().CreatePanel(OptionalParent(parent),
                                                   OptionalName(name, "Panel")));
    });
    gui.set_function("label", [](const std::string& text, sol::optional<uint64_t> parent,
                                 sol::optional<std::string> name) -> uint64_t {
        return Handle(GuiSystem::Get().CreateLabel(text, OptionalParent(parent),
                                                   OptionalName(name, "Label")));
    });
    gui.set_function("button", [](const std::string& label, sol::optional<uint64_t> parent,
                                  sol::optional<std::string> name) -> uint64_t {
        return Handle(GuiSystem::Get().CreateButton(label, {}, OptionalParent(parent),
                                                    OptionalName(name, "Button")));
    });
    gui.set_function("checkbox", [](const std::string& label, sol::optional<bool> checked,
                                    sol::optional<uint64_t> parent,
                                    sol::optional<std::string> name) -> uint64_t {
        return Handle(GuiSystem::Get().CreateCheckbox(
            label, checked.value_or(false), {}, OptionalParent(parent),
            OptionalName(name, "Checkbox")));
    });
    gui.set_function("slider", [](float minValue, float maxValue, float value,
                                  sol::optional<uint64_t> parent,
                                  sol::optional<std::string> name) -> uint64_t {
        return Handle(GuiSystem::Get().CreateSlider(minValue, maxValue, value, {},
                                                    OptionalParent(parent),
                                                    OptionalName(name, "Slider")));
    });
    gui.set_function("progress", [](float value, sol::optional<uint64_t> parent,
                                    sol::optional<std::string> name) -> uint64_t {
        return Handle(GuiSystem::Get().CreateProgressBar(value, OptionalParent(parent),
                                                         OptionalName(name, "ProgressBar")));
    });
    gui.set_function("scroll", [](sol::optional<uint64_t> parent,
                                  sol::optional<std::string> name) -> uint64_t {
        return Handle(GuiSystem::Get().CreateScrollView(OptionalParent(parent),
                                                        OptionalName(name, "ScrollView")));
    });

    // ---- hierarchy ----
    gui.set_function("set_parent", [](uint64_t child, uint64_t parent, sol::optional<int> order) {
        const Entity c = FromHandle(child);
        if (c.IsNull()) return false;
        const Entity p = FromHandle(parent);
        GuiSystem::Get().SetParent(c, p, order.value_or(-1));
        return true;
    });
    gui.set_function("destroy", [](uint64_t id) {
        const Entity e = FromHandle(id);
        if (e.IsNull()) return false;
        GuiSystem::Get().Destroy(e, true);
        return true;
    });

    // ---- properties ----
    gui.set_function("set_rect", [](uint64_t id, float x, float y, float w, float h) {
        const Entity e = FromHandle(id);
        if (e.IsNull()) return false;
        GuiSystem::Get().SetRect(e, x, y, w, h);
        return true;
    });
    gui.set_function("set_anchor", [](uint64_t id, float minX, float minY, float maxX,
                                      float maxY) {
        const Entity e = FromHandle(id);
        if (e.IsNull()) return false;
        GuiSystem::Get().SetAnchor(e, minX, minY, maxX, maxY);
        return true;
    });
    gui.set_function("set_size", [](uint64_t id, float w, float h) {
        const Entity e = FromHandle(id);
        if (e.IsNull()) return false;
        GuiSystem::Get().SetSize(e, w, h);
        return true;
    });
    gui.set_function("set_text", [](uint64_t id, const std::string& text) {
        const Entity e = FromHandle(id);
        if (e.IsNull()) return false;
        GuiSystem::Get().SetText(e, text);
        return true;
    });
    gui.set_function("get_text", [](uint64_t id) -> std::string {
        return GuiSystem::Get().GetText(FromHandle(id));
    });
    gui.set_function("set_visible", [](uint64_t id, bool visible) {
        const Entity e = FromHandle(id);
        if (e.IsNull()) return false;
        GuiSystem::Get().SetVisible(e, visible);
        return true;
    });
    gui.set_function("set_enabled", [](uint64_t id, bool enabled) {
        const Entity e = FromHandle(id);
        if (e.IsNull()) return false;
        GuiSystem::Get().SetEnabled(e, enabled);
        return true;
    });
    gui.set_function("set_value", [](uint64_t id, float value) {
        const Entity e = FromHandle(id);
        if (e.IsNull()) return false;
        GuiSystem::Get().SetValue(e, value);
        return true;
    });
    gui.set_function("get_value", [](uint64_t id) -> float {
        return GuiSystem::Get().GetValue(FromHandle(id));
    });
    gui.set_function("set_checked", [](uint64_t id, bool checked) {
        const Entity e = FromHandle(id);
        if (e.IsNull()) return false;
        GuiSystem::Get().SetChecked(e, checked);
        return true;
    });
    gui.set_function("get_checked", [](uint64_t id) -> bool {
        return GuiSystem::Get().GetChecked(FromHandle(id));
    });
    gui.set_function("fit_to_content", [](uint64_t id) {
        const Entity e = FromHandle(id);
        if (!e.IsNull()) GuiSystem::Get().FitToContent(e);
        return !e.IsNull();
    });

    // ---- styling ----
    gui.set_function("set_background", [](uint64_t id, float r, float g, float b,
                                          sol::optional<float> a) {
        const Entity e = FromHandle(id);
        if (e.IsNull()) return false;
        if (UIStyle* s = GuiSystem::Get().Ecs().Get<UIStyle>(e)) {
            s->background = Vec4{r, g, b, a.value_or(1.0f)};
            GuiSystem::Get().MarkDirty();
        }
        return true;
    });
    gui.set_function("set_text_color", [](uint64_t id, float r, float g, float b,
                                          sol::optional<float> a) {
        const Entity e = FromHandle(id);
        if (e.IsNull()) return false;
        if (UIStyle* s = GuiSystem::Get().Ecs().Get<UIStyle>(e)) {
            s->textColor = Vec4{r, g, b, a.value_or(1.0f)};
            GuiSystem::Get().MarkDirty();
        }
        return true;
    });
    gui.set_function("set_border", [](uint64_t id, float r, float g, float b,
                                      sol::optional<float> a, sol::optional<float> width,
                                      sol::optional<float> radius) {
        const Entity e = FromHandle(id);
        if (e.IsNull()) return false;
        if (UIStyle* s = GuiSystem::Get().Ecs().Get<UIStyle>(e)) {
            s->border = Vec4{r, g, b, a.value_or(1.0f)};
            if (width) s->borderWidth = *width;
            if (radius) s->borderRadius = *radius;
            GuiSystem::Get().MarkDirty();
        }
        return true;
    });
    gui.set_function("set_radius", [](uint64_t id, float radius) {
        const Entity e = FromHandle(id);
        if (e.IsNull()) return false;
        if (UIStyle* s = GuiSystem::Get().Ecs().Get<UIStyle>(e)) {
            s->borderRadius = radius;
            GuiSystem::Get().MarkDirty();
        }
        return true;
    });
    gui.set_function("set_font_size", [](uint64_t id, float size) {
        const Entity e = FromHandle(id);
        if (e.IsNull()) return false;
        if (UIStyle* s = GuiSystem::Get().Ecs().Get<UIStyle>(e)) s->fontSize = size;
        if (UIText* t = GuiSystem::Get().Ecs().Get<UIText>(e)) t->fontSize = size;
        GuiSystem::Get().FitToContent(e);
        return true;
    });
    gui.set_function("set_variant", [](uint64_t id, const std::string& variant) {
        const Entity e = FromHandle(id);
        if (e.IsNull()) return false;
        UIButton* b = GuiSystem::Get().Ecs().Get<UIButton>(e);
        if (b == nullptr) return false;
        if (variant == "primary") b->variant = UIButton::Variant::Primary;
        else if (variant == "ghost") b->variant = UIButton::Variant::Ghost;
        else if (variant == "danger") b->variant = UIButton::Variant::Danger;
        else b->variant = UIButton::Variant::Secondary;
        GuiSystem::Get().MarkDirty();
        return true;
    });

    // ---- layout ----
    gui.set_function("set_layout", [](uint64_t id, const std::string& kind,
                                      sol::optional<float> gap, sol::optional<float> padding) {
        const Entity e = FromHandle(id);
        if (e.IsNull()) return false;
        UILayout* l = GuiSystem::Get().Ecs().GetOrAdd<UILayout>(e);
        if (kind == "row") l->kind = UILayout::Kind::Row;
        else if (kind == "column") l->kind = UILayout::Kind::Column;
        else if (kind == "grid") l->kind = UILayout::Kind::Grid;
        else l->kind = UILayout::Kind::None;
        if (gap) l->gap = *gap;
        if (padding) l->padding = GuiPadding(*padding);
        GuiSystem::Get().MarkDirty();
        return true;
    });
    gui.set_function("set_columns", [](uint64_t id, int columns) {
        const Entity e = FromHandle(id);
        if (e.IsNull()) return false;
        UILayout* l = GuiSystem::Get().Ecs().GetOrAdd<UILayout>(e);
        l->columns = columns < 1 ? 1 : columns;
        GuiSystem::Get().MarkDirty();
        return true;
    });
    gui.set_function("set_align", [](uint64_t id, const std::string& mainAlign,
                                     const std::string& crossAlign) {
        const Entity e = FromHandle(id);
        if (e.IsNull()) return false;
        UILayout* l = GuiSystem::Get().Ecs().GetOrAdd<UILayout>(e);
        auto parse = [](const std::string& s) {
            if (s == "center") return UILayout::Align::Center;
            if (s == "end") return UILayout::Align::End;
            if (s == "stretch") return UILayout::Align::Stretch;
            return UILayout::Align::Start;
        };
        l->mainAlign = parse(mainAlign);
        l->crossAlign = parse(crossAlign);
        GuiSystem::Get().MarkDirty();
        return true;
    });
    gui.set_function("set_grow", [](uint64_t id, float grow) {
        const Entity e = FromHandle(id);
        if (e.IsNull()) return false;
        GuiSystem::Get().Ecs().GetOrAdd<UILayoutItem>(e)->grow = grow;
        GuiSystem::Get().MarkDirty();
        return true;
    });
    gui.set_function("set_absolute", [](uint64_t id, bool absolute) {
        const Entity e = FromHandle(id);
        if (e.IsNull()) return false;
        GuiSystem::Get().Ecs().GetOrAdd<UILayoutItem>(e)->absolute = absolute;
        GuiSystem::Get().MarkDirty();
        return true;
    });
    gui.set_function("set_scroll", [](uint64_t id, float x, float y) {
        const Entity e = FromHandle(id);
        if (e.IsNull()) return false;
        if (UIScrollView* sv = GuiSystem::Get().Ecs().Get<UIScrollView>(e)) {
            sv->scroll = Vec2{x, y};
            GuiSystem::Get().MarkDirty();
        }
        return true;
    });
    gui.set_function("set_scroll_size", [](uint64_t id, float w, float h) {
        const Entity e = FromHandle(id);
        if (e.IsNull()) return false;
        if (UIScrollView* sv = GuiSystem::Get().Ecs().Get<UIScrollView>(e)) {
            sv->contentSize = Vec2{w, h};
            GuiSystem::Get().MarkDirty();
        }
        return true;
    });

    // ---- events ----
    gui.set_function("poll", [lua]() mutable -> sol::object {
        GuiEvent ev;
        if (!GuiSystem::Get().PollEvent(ev)) return sol::nil;
        sol::table t = lua.create_table();
        switch (ev.type) {
            case GuiEvent::Type::Click: t["type"] = "click"; break;
            case GuiEvent::Type::ValueChanged: t["type"] = "value_changed"; break;
            case GuiEvent::Type::CheckedChanged: t["type"] = "checked_changed"; break;
        }
        t["id"] = Handle(ev.target);
        t["value"] = ev.value;
        t["checked"] = ev.checked;
        return t;
    });
    gui.set_function("hovered", []() -> uint64_t {
        return Handle(GuiSystem::Get().HoveredEntity());
    });
    gui.set_function("focused", []() -> uint64_t {
        return Handle(GuiSystem::Get().FocusedEntity());
    });
    gui.set_function("pressed", []() -> uint64_t {
        return Handle(GuiSystem::Get().PressedEntity());
    });

    // ---- API metadata (editor completion / API reference) ----
    AddGuiApi("ge.gui.canvas", "ge.gui.canvas([name]) -> id",
              "Creates a full-viewport GUI root canvas entity and returns its handle.", {"name"},
              "integer");
    AddGuiApi("ge.gui.panel", "ge.gui.panel([parent], [name]) -> id",
              "Creates a themed panel entity (UIRect + UIStyle + UILayout).", {"parent", "name"},
              "integer");
    AddGuiApi("ge.gui.label", "ge.gui.label(text, [parent], [name]) -> id",
              "Creates a text label entity sized to its content.", {"text", "parent", "name"},
              "integer");
    AddGuiApi("ge.gui.button", "ge.gui.button(label, [parent], [name]) -> id",
              "Creates a button entity; click events are drained with ge.gui.poll().",
              {"label", "parent", "name"}, "integer");
    AddGuiApi("ge.gui.checkbox", "ge.gui.checkbox(label, [checked], [parent], [name]) -> id",
              "Creates a checkbox entity; toggles emit checked_changed events.",
              {"label", "checked", "parent", "name"}, "integer");
    AddGuiApi("ge.gui.slider", "ge.gui.slider(min, max, value, [parent], [name]) -> id",
              "Creates a draggable slider entity; value changes emit value_changed events.",
              {"min", "max", "value", "parent", "name"}, "integer");
    AddGuiApi("ge.gui.progress", "ge.gui.progress(value, [parent], [name]) -> id",
              "Creates a progress bar entity (value in 0..1 by default).", {"value", "parent", "name"},
              "integer");
    AddGuiApi("ge.gui.scroll", "ge.gui.scroll([parent], [name]) -> id",
              "Creates a clipped scroll view with vertical wheel scrolling and scrollbar.",
              {"parent", "name"}, "integer");
    AddGuiApi("ge.gui.set_layout", "ge.gui.set_layout(id, kind, [gap], [padding]) -> bool",
              "Configures ECS layout flow: 'row', 'column', 'grid' or 'none'.",
              {"id", "kind", "gap", "padding"}, "boolean");
    AddGuiApi("ge.gui.poll", "ge.gui.poll() -> table|nil",
              "Pops one queued UI event: {type='click'|'value_changed'|'checked_changed', id, value, checked}.",
              {}, "table|nil");
    AddGuiApi("ge.gui.set_text", "ge.gui.set_text(id, text) -> bool",
              "Changes label/button/checkbox text and fits the widget to its content.",
              {"id", "text"}, "boolean");
    AddGuiApi("ge.gui.set_value", "ge.gui.set_value(id, value) -> bool",
              "Sets a slider or progress bar value without firing a change event.",
              {"id", "value"}, "boolean");
    AddGuiApi("ge.gui.set_checked", "ge.gui.set_checked(id, checked) -> bool",
              "Sets a checkbox state without firing a change event.", {"id", "checked"}, "boolean");
}

} // namespace ge