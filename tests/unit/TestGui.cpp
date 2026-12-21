// GUI — ECS-driven retained UI framework tests (suite: gui).
// Covers sparse-set ECS + entity recycling, staged systems, anchor/flex/grid/scroll layout,
// hit testing, hover/click/checkbox/slider focus & keyboard, draw-list order, HUD bridge and
// the ge.gui Lua API.
#include "GE_Test.h"

#include "gui/GuiSystem.h"
#include "render/HudDrawList.h"
#include "scripting/LuaVM.h"

#include <cmath>
#include <string>
#include <vector>

using namespace ge;
using namespace ge::gui;

namespace {

GuiInputState MouseAt(float x, float y) {
    GuiInputState in;
    in.mousePos = Vec2{x, y};
    return in;
}

void ClickAt(GuiSystem& gui, float x, float y) {
    GuiInputState in = MouseAt(x, y);
    in.mouseDown = true;
    in.mousePressed = true;
    gui.Update(1.0f / 60.0f, in);
    in.mousePressed = false;
    in.mouseDown = false;
    in.mouseReleased = true;
    gui.Update(1.0f / 60.0f, in);
}

int CountDraws(const GuiSystem& gui, GuiDrawKind kind) {
    int n = 0;
    for (const GuiDrawCommand& c : gui.DrawList()) {
        if (c.kind == kind) ++n;
    }
    return n;
}

} // namespace

GE_TEST(gui, ecs_entity_recycling_and_generation) {
    World world;
    Entity a = world.Create();
    Entity b = world.Create();
    GE_CHECK(world.IsAlive(a));
    GE_CHECK(world.IsAlive(b));
    GE_CHECK(world.AliveCount() == 2);
    world.Emplace<int>(a, 42);
    GE_CHECK_EQ(*world.Get<int>(a), 42);

    GE_CHECK(world.Destroy(a));
    GE_CHECK(!world.IsAlive(a));
    GE_CHECK(!world.Get<int>(a));
    GE_CHECK(!world.Destroy(a));

    Entity c = world.Create();
    GE_CHECK_EQ(c.index, a.index);        // recycled slot
    GE_CHECK_NE(c.generation, a.generation); // stale handle stays invalid
    GE_CHECK(!world.IsAlive(a));
    GE_CHECK(world.IsAlive(c));
    GE_CHECK(!world.Has<int>(c));
    GE_CHECK_EQ(world.AliveCount(), static_cast<size_t>(2));
}

GE_TEST(gui, ecs_component_sparse_set_and_queries) {
    World world;
    Entity e1 = world.Create();
    Entity e2 = world.Create();
    Entity e3 = world.Create();
    world.Emplace<int>(e1, 1);
    world.Emplace<float>(e1, 1.5f);
    world.Emplace<int>(e2, 2);
    world.Emplace<float>(e2, 2.5f);
    world.Emplace<int>(e3, 3);

    GE_CHECK_EQ(world.Count<int>(), static_cast<size_t>(3));
    GE_CHECK_EQ(world.Count<float>(), static_cast<size_t>(2));
    int sumInt = 0;
    int sumBoth = 0;
    world.ForEach<int>([&](Entity, int& v) { sumInt += v; });
    world.ForEach<int, float>([&](Entity, int& v, float&) { sumBoth += v; });
    GE_CHECK_EQ(sumInt, 6);
    GE_CHECK_EQ(sumBoth, 3);

    // Overwrite keeps one dense entry.
    world.Emplace<int>(e2, 20);
    GE_CHECK_EQ(world.Count<int>(), static_cast<size_t>(3));
    GE_CHECK_EQ(*world.Get<int>(e2), 20);

    // Swap-pop removal keeps the dense array and sparse index consistent.
    GE_CHECK(world.Remove<float>(e1));
    GE_CHECK(!world.Has<float>(e1));
    GE_CHECK_EQ(*world.Get<float>(e2), 2.5f);
    const std::vector<Entity> both = world.EntitiesWith<int, float>();
    GE_CHECK_EQ(both.size(), static_cast<size_t>(1));
    GE_CHECK(both[0] == e2);

    world.Destroy(e2);
    GE_CHECK_EQ(world.Count<int>(), static_cast<size_t>(2));
    GE_CHECK_EQ(world.Count<float>(), static_cast<size_t>(0));
}

GE_TEST(gui, ecs_system_stages_execute_in_order) {
    World world;
    std::vector<std::string> order;
    world.AddSystem(SystemStage::Render, "render", [&](float) { order.push_back("render"); });
    world.AddSystem(SystemStage::Layout, "layout", [&](float) { order.push_back("layout"); });
    world.AddSystem(SystemStage::Input, "input", [&](float) { order.push_back("input"); });
    world.AddSystem(SystemStage::Update, "update", [&](float) { order.push_back("update"); });
    GE_CHECK_EQ(world.SystemCount(), static_cast<size_t>(4));
    world.RunStage(SystemStage::Layout, 0.016f);
    world.RunStage(SystemStage::Input, 0.016f);
    world.RunStage(SystemStage::Update, 0.016f);
    world.RunStage(SystemStage::Render, 0.016f);
    GE_CHECK_EQ(order.size(), static_cast<size_t>(4));
    GE_CHECK_EQ(order[0], std::string("layout"));
    GE_CHECK_EQ(order[1], std::string("input"));
    GE_CHECK_EQ(order[2], std::string("update"));
    GE_CHECK_EQ(order[3], std::string("render"));
    GE_CHECK(world.HasSystem("layout"));
    GE_CHECK(world.RemoveSystem("layout"));
    GE_CHECK(!world.HasSystem("layout"));
}

GE_TEST(gui, layout_canvas_anchor_and_stretch) {
    GuiSystem gui;
    gui.Initialize(800, 600);
    Entity canvas = gui.CreateCanvas("Root");
    gui.BuildDrawList();
    const UIRect* root = gui.Ecs().Get<UIRect>(canvas);
    GE_CHECK(root != nullptr);
    GE_CHECK_NEAR(root->computed.x, 0.0f, 1e-4f);
    GE_CHECK_NEAR(root->computed.y, 0.0f, 1e-4f);
    GE_CHECK_NEAR(root->computed.w, 800.0f, 1e-4f);
    GE_CHECK_NEAR(root->computed.h, 600.0f, 1e-4f);

    Entity panel = gui.CreatePanel(canvas, "Panel");
    gui.SetRect(panel, 10.0f, 20.0f, 200.0f, 100.0f);
    Entity corner = gui.CreateLabel("Corner", panel);
    gui.Ecs().Get<UIRect>(corner)->anchorMin = Vec2{1.0f, 1.0f};
    gui.Ecs().Get<UIRect>(corner)->anchorMax = Vec2{1.0f, 1.0f};
    gui.Ecs().Get<UIRect>(corner)->pivot = Vec2{1.0f, 1.0f};
    gui.Ecs().Get<UIRect>(corner)->pos = Vec2{-10.0f, -10.0f};
    gui.SetSize(corner, 100.0f, 40.0f);
    Entity stretch = gui.CreatePanel(panel, "Stretch");
    gui.Ecs().Get<UIRect>(stretch)->anchorMin = Vec2{0.25f, 0.25f};
    gui.Ecs().Get<UIRect>(stretch)->anchorMax = Vec2{0.75f, 0.75f};
    gui.Ecs().Get<UIRect>(stretch)->size = Vec2{0.0f, 0.0f};
    gui.BuildDrawList();

    // Panel padding (12) shrinks the content rect: 200x100 -> 176x76 at (22, 32).
    const GuiRect& pr = gui.Ecs().Get<UIRect>(panel)->computed;
    const GuiRect& cr = gui.Ecs().Get<UIRect>(corner)->computed;
    GE_CHECK_NEAR(pr.x, 10.0f, 1e-3f);
    GE_CHECK_NEAR(pr.w, 200.0f, 1e-3f);
    // Inner right/bottom = 210-12=198, 120-12=108; corner pivot 1,1 offset -10 -> right at 188, bottom 98.
    GE_CHECK_NEAR(cr.Right(), 188.0f, 1e-2f);
    GE_CHECK_NEAR(cr.Bottom(), 98.0f, 1e-2f);
    const GuiRect& sr = gui.Ecs().Get<UIRect>(stretch)->computed;
    GE_CHECK_NEAR(sr.x, 22.0f + 176.0f * 0.25f, 1e-2f);
    GE_CHECK_NEAR(sr.w, 176.0f * 0.5f, 1e-2f);
    GE_CHECK_NEAR(sr.h, 76.0f * 0.5f, 1e-2f);

    gui.SetViewport(1024, 768);
    gui.BuildDrawList();
    GE_CHECK_NEAR(gui.Ecs().Get<UIRect>(canvas)->computed.w, 1024.0f, 1e-3f);
    GE_CHECK_NEAR(gui.Ecs().Get<UIRect>(canvas)->computed.h, 768.0f, 1e-3f);
}

GE_TEST(gui, layout_row_grow_gap_padding_and_alignment) {
    GuiSystem gui;
    gui.Initialize(800, 600);
    Entity canvas = gui.CreateCanvas();
    Entity row = gui.CreatePanel(canvas, "Row");
    gui.SetRect(row, 0.0f, 0.0f, 400.0f, 100.0f);
    UILayout* rl = gui.Ecs().Get<UILayout>(row);
    rl->kind = UILayout::Kind::Row;
    rl->padding = GuiPadding(10.0f, 10.0f, 10.0f, 10.0f);
    rl->gap = 8.0f;
    rl->crossAlign = UILayout::Align::Stretch;

    Entity a = gui.CreateButton("A", {}, row);
    Entity b = gui.CreateButton("B", {}, row);
    Entity c = gui.CreateButton("C", {}, row);
    gui.SetSize(a, 50.0f, 20.0f);
    gui.SetSize(b, 50.0f, 20.0f);
    gui.SetSize(c, 50.0f, 20.0f);
    gui.Ecs().GetOrAdd<UILayoutItem>(b)->grow = 1.0f;
    gui.Ecs().GetOrAdd<UILayoutItem>(c)->grow = 3.0f;
    gui.BuildDrawList();

    int lo = 10;
    // inner = (10,10,380,80); available main = 380 - (50*3 + 8*2) = 214; b grows 53.5, c grows 160.5.
    const GuiRect& ar = gui.Ecs().Get<UIRect>(a)->computed;
    const GuiRect& br = gui.Ecs().Get<UIRect>(b)->computed;
    const GuiRect& cr = gui.Ecs().Get<UIRect>(c)->computed;
    GE_CHECK_NEAR(ar.x, 10.0f, 1e-3f);
    GE_CHECK_NEAR(ar.w, 50.0f, 1e-3f);
    GE_CHECK_NEAR(br.x, 10.0f + 50.0f + 8.0f, 1e-3f);
    GE_CHECK_NEAR(br.w, 50.0f + 214.0f * 0.25f, 1e-2f);
    GE_CHECK_NEAR(cr.x, br.x + br.w + 8.0f, 1e-2f);
    GE_CHECK_NEAR(cr.w, 50.0f + 214.0f * 0.75f, 1e-2f);
    GE_CHECK_NEAR(ar.h, 80.0f, 1e-3f); // cross stretch
    GE_CHECK_NEAR(ar.y, 10.0f, 1e-3f);
    (void)lo;

    // Center alignment when there is free space.
    Entity row2 = gui.CreatePanel(canvas, "Row2");
    gui.SetRect(row2, 0.0f, 120.0f, 300.0f, 60.0f);
    UILayout* rl2 = gui.Ecs().Get<UILayout>(row2);
    rl2->kind = UILayout::Kind::Row;
    rl2->padding = GuiPadding(0.0f);
    rl2->gap = 0.0f;
    rl2->mainAlign = UILayout::Align::Center;
    rl2->crossAlign = UILayout::Align::Center;
    Entity mid = gui.CreateButton("M", {}, row2);
    gui.SetSize(mid, 100.0f, 30.0f);
    gui.BuildDrawList();
    const GuiRect& mr = gui.Ecs().Get<UIRect>(mid)->computed;
    GE_CHECK_NEAR(mr.x, 100.0f, 1e-3f);
    GE_CHECK_NEAR(mr.y, 120.0f + 15.0f, 1e-3f);
}

GE_TEST(gui, layout_column_grid_and_scroll) {
    GuiSystem gui;
    gui.Initialize(800, 600);
    Entity canvas = gui.CreateCanvas();
    Entity col = gui.CreatePanel(canvas, "Col");
    gui.SetRect(col, 0.0f, 0.0f, 200.0f, 200.0f);
    UILayout* cl = gui.Ecs().Get<UILayout>(col);
    cl->kind = UILayout::Kind::Column;
    cl->padding = GuiPadding(0.0f);
    cl->gap = 5.0f;
    Entity c1 = gui.CreateLabel("one", col);
    Entity c2 = gui.CreateLabel("two", col);
    gui.SetSize(c1, 100.0f, 20.0f);
    gui.SetSize(c2, 100.0f, 30.0f);
    gui.BuildDrawList();
    GE_CHECK_NEAR(gui.Ecs().Get<UIRect>(c1)->computed.y, 0.0f, 1e-3f);
    GE_CHECK_NEAR(gui.Ecs().Get<UIRect>(c2)->computed.y, 25.0f, 1e-3f);

    Entity grid = gui.CreatePanel(canvas, "Grid");
    gui.SetRect(grid, 220.0f, 0.0f, 210.0f, 200.0f);
    UILayout* gl = gui.Ecs().Get<UILayout>(grid);
    gl->kind = UILayout::Kind::Grid;
    gl->columns = 2;
    gl->padding = GuiPadding(0.0f);
    gl->gap = 10.0f;
    std::vector<Entity> cells;
    for (int i = 0; i < 4; ++i) {
        Entity cell = gui.CreateLabel("g" + std::to_string(i), grid);
        gui.SetSize(cell, 0.0f, 40.0f);
        cells.push_back(cell);
    }
    gui.BuildDrawList();
    // cellW = (210 - 10) / 2 = 100; rows at y=0 and y=50.
    GE_CHECK_NEAR(gui.Ecs().Get<UIRect>(cells[0])->computed.w, 100.0f, 1e-3f);
    GE_CHECK_NEAR(gui.Ecs().Get<UIRect>(cells[1])->computed.x, 220.0f + 110.0f, 1e-3f);
    GE_CHECK_NEAR(gui.Ecs().Get<UIRect>(cells[2])->computed.y, 50.0f, 1e-3f);
    GE_CHECK_NEAR(gui.Ecs().Get<UIRect>(cells[3])->computed.x, 330.0f, 1e-3f);
}

GE_TEST(gui, scroll_wheel_clip_and_offset) {
    GuiSystem gui;
    gui.Initialize(800, 600);
    Entity canvas = gui.CreateCanvas();
    Entity scroll = gui.CreateScrollView(canvas, "Scroll");
    gui.SetRect(scroll, 100.0f, 100.0f, 200.0f, 100.0f);
    UILayout* sl = gui.Ecs().Get<UILayout>(scroll);
    sl->padding = GuiPadding(0.0f);
    sl->gap = 0.0f;
    std::vector<Entity> items;
    for (int i = 0; i < 8; ++i) {
        Entity item = gui.CreateButton("Item" + std::to_string(i), {}, scroll);
        gui.SetSize(item, 200.0f, 40.0f);
        items.push_back(item);
    }
    gui.BuildDrawList();
    UIScrollView* sv = gui.Ecs().Get<UIScrollView>(scroll);
    GE_CHECK_NEAR(sv->measuredContent.y, 320.0f, 1e-2f); // 8 * 40
    GE_CHECK_NEAR(gui.Ecs().Get<UIRect>(items[2])->computed.y, 100.0f + 80.0f, 1e-2f);

    // Wheel over the scroll view scrolls down by one wheelStep (48).
    GuiInputState in = MouseAt(150.0f, 150.0f);
    in.wheel = -1.0f;
    gui.Update(1.0f / 60.0f, in);
    sv = gui.Ecs().Get<UIScrollView>(scroll);
    GE_CHECK_NEAR(sv->scroll.y, 48.0f, 1e-2f);
    GE_CHECK_NEAR(gui.Ecs().Get<UIRect>(items[2])->computed.y, 180.0f - 48.0f, 1e-2f);

    // Clamp at the end of content.
    in.wheel = -100.0f;
    gui.Update(1.0f / 60.0f, in);
    GE_CHECK_NEAR(gui.Ecs().Get<UIScrollView>(scroll)->scroll.y, 220.0f, 1e-2f);

    // Clicking item 2's visible part works, but a point outside the scroll rect cannot hit its
    // clipped children even if they geometrically overlap that point.
    // At scroll=220, item 2 is at y=180-220=-40..0 (outside), item 3 at 0..40, item 4 at 40..80,
    // item 5 at 80..120 -> clipped viewport is 100..200, so visible part of item 5 is 100..120.
    gui.Ecs().Get<UIScrollView>(scroll)->scroll.y = 200.0f;
    gui.MarkDirty();
    gui.BuildDrawList();
    // With scroll.y=200, item 5 is at y=100..140 (visible in the 100..200 viewport) while
    // item 7 spans 180..220 and is clipped at the bottom edge (y=200).
    bool clicked = false;
    gui.Ecs().Get<UIButton>(items[5])->onClick = [&](Entity) { clicked = true; };
    ClickAt(gui, 150.0f, 130.0f);
    GE_CHECK(clicked);
    GE_CHECK(gui.HoveredEntity() == items[5]);

    // Pointer inside item 7's unclipped geometry (y=210) must NOT hover/click because it lies
    // below the scroll viewport. Pointer at y=250 lies outside every child as well.
    GuiInputState below = MouseAt(150.0f, 210.0f);
    gui.Update(1.0f / 60.0f, below);
    GE_CHECK(gui.HoveredEntity().IsNull());
    below.mousePos = Vec2{150.0f, 250.0f};
    gui.Update(1.0f / 60.0f, below);
    GE_CHECK(gui.HoveredEntity().IsNull());
}

GE_TEST(gui, button_hover_click_focus_and_disabled) {
    GuiSystem gui;
    gui.Initialize(800, 600);
    Entity canvas = gui.CreateCanvas();
    Entity button = gui.CreateButton("Start", {}, canvas, "StartBtn");
    gui.SetRect(button, 100.0f, 50.0f, 120.0f, 36.0f);
    int clicks = 0;
    Entity clickedTarget = Entity::Null();
    gui.Ecs().Get<UIButton>(button)->onClick = [&](Entity e) {
        ++clicks;
        clickedTarget = e;
    };
    gui.BuildDrawList();
    GE_CHECK_NEAR(gui.Ecs().Get<UIRect>(button)->computed.x, 100.0f, 1e-3f);

    // Hover only.
    GuiInputState hover = MouseAt(150.0f, 60.0f);
    gui.Update(1.0f / 60.0f, hover);
    GE_CHECK(gui.HoveredEntity() == button);
    GE_CHECK(gui.Ecs().Get<UIInteraction>(button)->hovered);
    GE_CHECK(gui.DrawList().size() > 0);

    // Press inside then release inside -> one click and focus.
    GuiInputState down = hover;
    down.mouseDown = true;
    down.mousePressed = true;
    gui.Update(1.0f / 60.0f, down);
    GE_CHECK(gui.PressedEntity() == button);
    GE_CHECK(gui.Ecs().Get<UIInteraction>(button)->pressed);
    GE_CHECK(gui.FocusedEntity() == button);
    down.mousePressed = false;
    down.mouseDown = false;
    down.mouseReleased = true;
    gui.Update(1.0f / 60.0f, down);
    GE_CHECK_EQ(clicks, 1);
    GE_CHECK(clickedTarget == button);
    GE_CHECK(gui.PressedEntity().IsNull());

    GuiEvent ev;
    GE_CHECK(gui.PollEvent(ev));
    GE_CHECK(ev.type == GuiEvent::Type::Click);
    GE_CHECK(ev.target == button);

    // Release outside cancels activation.
    ClickAt(gui, 150.0f, 60.0f);
    GE_CHECK_EQ(clicks, 2);
    gui.Update(1.0f / 60.0f, MouseAt(0.0f, 0.0f));
    GuiInputState cancelDown = MouseAt(150.0f, 60.0f);
    cancelDown.mouseDown = true;
    cancelDown.mousePressed = true;
    gui.Update(1.0f / 60.0f, cancelDown);
    cancelDown.mousePressed = false;
    cancelDown.mouseDown = false;
    cancelDown.mouseReleased = true;
    cancelDown.mousePos = Vec2{400.0f, 400.0f};
    gui.Update(1.0f / 60.0f, cancelDown);
    GE_CHECK_EQ(clicks, 2);

    // Disabled button ignores pointer and keyboard activation.
    gui.ClearEvents();
    gui.SetEnabled(button, false);
    ClickAt(gui, 150.0f, 60.0f);
    GE_CHECK_EQ(clicks, 2);
    GE_CHECK(gui.HoveredEntity().IsNull());
    GuiInputState tab = MouseAt(0.0f, 0.0f);
    tab.keyTab = true;
    gui.Update(1.0f / 60.0f, tab);
    GE_CHECK(gui.FocusedEntity().IsNull());
    gui.SetEnabled(button, true);
    tab.keyEnter = true;
    gui.Update(1.0f / 60.0f, tab);
    GE_CHECK(gui.FocusedEntity() == button);
    GE_CHECK_EQ(clicks, 3);
}

GE_TEST(gui, checkbox_toggle_event_and_programmatic_set) {
    GuiSystem gui;
    gui.Initialize(800, 600);
    Entity canvas = gui.CreateCanvas();
    bool lastValue = false;
    int changes = 0;
    Entity box = gui.CreateCheckbox("VSync", false,
                                    [&](Entity, bool checked) {
                                        lastValue = checked;
                                        ++changes;
                                    },
                                    canvas, "VSync");
    gui.SetRect(box, 20.0f, 20.0f, 120.0f, 24.0f);
    gui.BuildDrawList();
    GE_CHECK(!gui.GetChecked(box));

    ClickAt(gui, 40.0f, 30.0f);
    GE_CHECK(gui.GetChecked(box));
    GE_CHECK(lastValue);
    GE_CHECK_EQ(changes, 1);
    GuiEvent ev;
    GE_CHECK(gui.PollEvent(ev));
    GE_CHECK(ev.type == GuiEvent::Type::CheckedChanged);
    GE_CHECK(ev.checked);
    GE_CHECK(ev.target == box);

    ClickAt(gui, 40.0f, 30.0f);
    GE_CHECK(!gui.GetChecked(box));
    GE_CHECK_EQ(changes, 2);
    GE_CHECK(!lastValue);

    // Programmatic changes do not fire callbacks or events.
    gui.ClearEvents();
    gui.SetChecked(box, true);
    GE_CHECK(gui.GetChecked(box));
    GE_CHECK_EQ(changes, 2);
    GE_CHECK_EQ(gui.PendingEventCount(), static_cast<size_t>(0));

    // Checked checkbox renders two check-mark lines.
    gui.BuildDrawList();
    GE_CHECK(CountDraws(gui, GuiDrawKind::Line) >= 2);
}

GE_TEST(gui, slider_drag_keyboard_and_clamping) {
    GuiSystem gui;
    gui.Initialize(800, 600);
    Entity canvas = gui.CreateCanvas();
    float last = -1.0f;
    int changes = 0;
    Entity slider = gui.CreateSlider(0.0f, 100.0f, 25.0f,
                                     [&](Entity, float v) {
                                         last = v;
                                         ++changes;
                                     },
                                     canvas, "Vol");
    gui.SetRect(slider, 0.0f, 100.0f, 200.0f, 26.0f);
    gui.Ecs().Get<UISlider>(slider)->step = 5.0f;
    gui.BuildDrawList();

    // Press at 75% of the usable track (knob radius 8): x = 8 + 184 * 0.75 = 146 -> value 75.
    GuiInputState press = MouseAt(146.0f, 113.0f);
    press.mouseDown = true;
    press.mousePressed = true;
    gui.Update(1.0f / 60.0f, press);
    GE_CHECK_NEAR(gui.GetValue(slider), 75.0f, 1e-2f);
    GE_CHECK_EQ(changes, 1);
    GE_CHECK(gui.Ecs().Get<UISlider>(slider)->dragging);

    // Drag to the far right -> clamp at 100; callback fires only when snapped value changes.
    press.mousePressed = false;
    press.mousePos = Vec2{500.0f, 113.0f};
    gui.Update(1.0f / 60.0f, press);
    GE_CHECK_NEAR(gui.GetValue(slider), 100.0f, 1e-2f);
    const int changesAtMax = changes;
    gui.Update(1.0f / 60.0f, press);
    GE_CHECK_EQ(changes, changesAtMax);

    // Release ends dragging.
    press.mouseDown = false;
    press.mouseReleased = true;
    gui.Update(1.0f / 60.0f, press);
    GE_CHECK(!gui.Ecs().Get<UISlider>(slider)->dragging);

    // Focused slider responds to Right/Left/Home/End with step snapping.
    GuiInputState key = MouseAt(0.0f, 0.0f);
    key.keyTab = true;
    gui.Update(1.0f / 60.0f, key);
    GE_CHECK(gui.FocusedEntity() == slider);
    key.keyTab = false;
    key.keyLeft = true;
    gui.Update(1.0f / 60.0f, key);
    GE_CHECK_NEAR(gui.GetValue(slider), 95.0f, 1e-3f);
    GE_CHECK_NEAR(last, 95.0f, 1e-3f);
    key.keyLeft = false;
    key.keyHome = true;
    gui.Update(1.0f / 60.0f, key);
    GE_CHECK_NEAR(gui.GetValue(slider), 0.0f, 1e-3f);
    key.keyHome = false;
    key.keyEnd = true;
    gui.Update(1.0f / 60.0f, key);
    GE_CHECK_NEAR(gui.GetValue(slider), 100.0f, 1e-3f);
    key.keyEnd = false;

    // Programmatic SetValue snaps and clamps without callback.
    const int before = changes;
    gui.SetValue(slider, 33.0f);
    GE_CHECK_NEAR(gui.GetValue(slider), 35.0f, 1e-3f);
    GE_CHECK_EQ(changes, before);
    gui.SetValue(slider, 999.0f);
    GE_CHECK_NEAR(gui.GetValue(slider), 100.0f, 1e-3f);
}

GE_TEST(gui, draw_order_zindex_text_and_hud_bridge) {
    GuiSystem gui;
    gui.Initialize(400, 300);
    Entity canvas = gui.CreateCanvas();
    Entity back = gui.CreateButton("Back", {}, canvas, "Back");
    Entity front = gui.CreateButton("Front", {}, canvas, "Front");
    gui.SetRect(back, 10.0f, 10.0f, 100.0f, 40.0f);
    gui.SetRect(front, 10.0f, 10.0f, 100.0f, 40.0f);
    gui.Ecs().Get<UIStyle>(back)->zIndex = 1;
    gui.Ecs().Get<UIStyle>(front)->zIndex = 5;
    gui.Ecs().Get<UIButton>(front)->variant = UIButton::Variant::Primary;
    gui.BuildDrawList();

    int frontTextIndex = -1;
    int backTextIndex = -1;
    for (size_t i = 0; i < gui.DrawList().size(); ++i) {
        const GuiDrawCommand& cmd = gui.DrawList()[i];
        if (cmd.kind == GuiDrawKind::Text && cmd.text == "Front") frontTextIndex = static_cast<int>(i);
        if (cmd.kind == GuiDrawKind::Text && cmd.text == "Back") backTextIndex = static_cast<int>(i);
    }
    GE_CHECK(frontTextIndex >= 0);
    GE_CHECK(backTextIndex >= 0);
    GE_CHECK_GT(frontTextIndex, backTextIndex);

    // Hit testing follows paint order: front receives the click.
    int frontClicks = 0;
    int backClicks = 0;
    gui.Ecs().Get<UIButton>(front)->onClick = [&](Entity) { ++frontClicks; };
    gui.Ecs().Get<UIButton>(back)->onClick = [&](Entity) { ++backClicks; };
    ClickAt(gui, 30.0f, 20.0f);
    GE_CHECK_EQ(frontClicks, 1);
    GE_CHECK_EQ(backClicks, 0);

    // HUD bridge emits rects/text/lines for rounded/bordered widgets.
    Entity panel = gui.CreatePanel(canvas, "Panel");
    gui.SetRect(panel, 150.0f, 40.0f, 180.0f, 90.0f);
    Entity label = gui.CreateLabel("Hello GUI", panel, "Title");
    gui.SetRect(label, 8.0f, 8.0f, 140.0f, 24.0f);
    gui.BuildDrawList();
    HudDrawList hud;
    hud.Clear();
    gui.RenderToHud(hud);
    GE_CHECK_GT(hud.Rects().size(), static_cast<size_t>(3));
    GE_CHECK_GT(hud.Texts().size(), static_cast<size_t>(0));
    GE_CHECK_GT(hud.Lines().size(), static_cast<size_t>(0)); // rounded panel border arcs
    bool foundHello = false;
    for (const HudTextCmd& t : hud.Texts()) {
        if (t.text == "Hello GUI") foundHello = true;
    }
    GE_CHECK(foundHello);
    GE_CHECK_GT(CountDraws(gui, GuiDrawKind::Border), 0);
    GE_CHECK_GT(CountDraws(gui, GuiDrawKind::RoundRect), 0);
}

GE_TEST(gui, progress_bar_renders_fill_and_percent) {
    GuiSystem gui;
    gui.Initialize(400, 300);
    Entity canvas = gui.CreateCanvas();
    Entity bar = gui.CreateProgressBar(0.5f, canvas, "Hp");
    gui.SetRect(bar, 20.0f, 20.0f, 200.0f, 20.0f);
    gui.BuildDrawList();
    bool hasPercent = false;
    float fillW = -1.0f;
    for (const GuiDrawCommand& cmd : gui.DrawList()) {
        if (cmd.kind == GuiDrawKind::Text && cmd.text == "50%") hasPercent = true;
        if (cmd.kind == GuiDrawKind::RoundRect && cmd.owner == bar && cmd.rect.w < 190.0f &&
            cmd.rect.w > 40.0f) {
            fillW = cmd.rect.w;
        }
    }
    GE_CHECK(hasPercent);
    GE_CHECK_NEAR(fillW, 100.0f, 1.0f);
    gui.SetValue(bar, 1.0f);
    gui.BuildDrawList();
    bool hasFull = false;
    for (const GuiDrawCommand& cmd : gui.DrawList()) {
        if (cmd.kind == GuiDrawKind::Text && cmd.text == "100%") hasFull = true;
    }
    GE_CHECK(hasFull);
}

GE_TEST(gui, hierarchy_destroy_visibility_and_set_text) {
    GuiSystem gui;
    gui.Initialize(400, 300);
    Entity canvas = gui.CreateCanvas();
    Entity panel = gui.CreatePanel(canvas, "P");
    gui.SetRect(panel, 10.0f, 10.0f, 200.0f, 120.0f);
    Entity label = gui.CreateLabel("old", panel, "Lbl");
    gui.BuildDrawList();
    GE_CHECK(gui.FindByName("Lbl") == label);
    const float oldWidth = gui.Ecs().Get<UIRect>(label)->computed.w;
    gui.SetText(label, "a much longer label text");
    GE_CHECK_EQ(gui.GetText(label), std::string("a much longer label text"));
    gui.BuildDrawList();
    GE_CHECK_GT(gui.Ecs().Get<UIRect>(label)->computed.w, oldWidth);

    // Hiding a panel hides the whole subtree in rendering and hit testing.
    gui.SetVisible(panel, false);
    gui.BuildDrawList();
    GE_CHECK(!gui.Ecs().Get<UIInteraction>(label)->visibleInTree);
    GE_CHECK_EQ(gui.DrawList().size(), static_cast<size_t>(0));
    GE_CHECK(!gui.Ecs().Get<UIInteraction>(label)->visibleInTree);

    gui.SetVisible(panel, true);
    // Destroy panel recursively removes children and invalidates handles.
    const UIHierarchy* h = gui.Ecs().Get<UIHierarchy>(panel);
    GE_CHECK(h->children.size() == 1);
    gui.Destroy(panel, true);
    GE_CHECK(!gui.Ecs().IsAlive(panel));
    GE_CHECK(!gui.Ecs().IsAlive(label));
    GE_CHECK(gui.FindByName("Lbl").IsNull());
    GE_CHECK_EQ(gui.EntityCount(), static_cast<size_t>(1)); // canvas remains
}

GE_TEST(gui, hud_bridge_clips_scroll_children_and_text_metrics) {
    GuiSystem gui;
    gui.Initialize(400, 300);
    // Default measurement matches the HUD bitmap font: ASCII 0.75em, CJK 1.0em.
    GE_CHECK_NEAR(gui.MeasureText("ABCD", 16.0f), 48.0f, 1e-3f);
    GE_CHECK_NEAR(gui.MeasureText("界面", 20.0f), 40.0f, 1e-3f);
    GE_CHECK_NEAR(gui.MeasureTextHeight("a\nb", 16.0f), 40.0f, 1e-3f);

    Entity canvas = gui.CreateCanvas();
    Entity scroll = gui.CreateScrollView(canvas, "ClipScroll");
    gui.SetRect(scroll, 100.0f, 100.0f, 200.0f, 100.0f);
    UILayout* sl = gui.Ecs().Get<UILayout>(scroll);
    sl->padding = GuiPadding(0.0f);
    sl->gap = 0.0f;
    for (int i = 0; i < 10; ++i) {
        Entity row = gui.CreateButton("Row " + std::to_string(i), {}, scroll);
        gui.SetSize(row, 200.0f, 30.0f);
    }
    gui.BuildDrawList();
    HudDrawList hud;
    hud.Clear();
    gui.RenderToHud(hud);
    GE_CHECK_GT(hud.Rects().size(), static_cast<size_t>(3));
    GE_CHECK_GT(hud.Texts().size(), static_cast<size_t>(0));
    for (const HudRectCmd& r : hud.Rects()) {
        GE_CHECK(r.y >= 99.5f);
        GE_CHECK(r.y + r.h <= 200.5f);
    }
    for (const HudLineCmd& l : hud.Lines()) {
        GE_CHECK(l.y1 >= 99.5f && l.y1 <= 200.5f);
        GE_CHECK(l.y2 >= 99.5f && l.y2 <= 200.5f);
    }
    for (const HudTextCmd& t : hud.Texts()) {
        GE_CHECK(t.y >= 99.5f);
        GE_CHECK(t.y + t.size * 1.25f <= 200.5f);
    }
}

GE_TEST(gui, stress_grid_layout_and_render) {
    GuiSystem gui;
    gui.Initialize(1280, 720);
    Entity canvas = gui.CreateCanvas();
    Entity grid = gui.CreatePanel(canvas, "Grid");
    gui.SetRect(grid, 20.0f, 20.0f, 1200.0f, 660.0f);
    UILayout* gl = gui.Ecs().Get<UILayout>(grid);
    gl->kind = UILayout::Kind::Grid;
    gl->columns = 8;
    gl->gap = 6.0f;
    for (int i = 0; i < 160; ++i) {
        Entity cell = gui.CreateButton("B" + std::to_string(i), {}, grid);
        gui.SetSize(cell, 100.0f, 30.0f);
    }
    gui.BuildDrawList();
    GE_CHECK_EQ(gui.EntityCount(), static_cast<size_t>(162));
    GE_CHECK_GT(gui.DrawCommandCount(), static_cast<size_t>(300));
    // A click on the first cell resolves to a real button.
    GuiInputState in = MouseAt(40.0f, 40.0f);
    gui.Update(1.0f / 60.0f, in);
    GE_CHECK(!gui.HoveredEntity().IsNull());
}

GE_TEST(gui, lua_api_build_click_poll_and_mutate) {
    GuiSystem& global = GuiSystem::Get();
    global.Clear();
    global.Initialize(800, 600);
    LuaVM vm;
    GE_CHECK(vm.Initialize());
    GE_CHECK(vm.RunString(
        "ge.gui.clear()\n"
        "local c = ge.gui.canvas('LuaCanvas')\n"
        "local p = ge.gui.panel(c, 'LuaPanel')\n"
        "ge.gui.set_rect(p, 40, 40, 320, 220)\n"
        "ge.gui.set_layout(p, 'column', 8, 12)\n"
        "local b = ge.gui.button('Lua Button', p, 'LuaBtn')\n"
        "ge.gui.set_size(b, 160, 36)\n"
        "local cb = ge.gui.checkbox('Lua Check', true, p, 'LuaCheck')\n"
        "local sl = ge.gui.slider(0, 10, 5, p, 'LuaSlider')\n"
        "local pr = ge.gui.progress(0.25, p, 'LuaProgress')\n"
        "local sc = ge.gui.scroll(p, 'LuaScroll')\n"
        "ge.gui.set_scroll_size(sc, 200, 400)\n"
        "created_button = b\n"
        "created_checkbox = cb\n"
        "created_slider = sl\n"
        "count = ge.gui.entity_count()\n"
        "ge.gui.set_value(sl, 7)\n"
        "value_after_set = ge.gui.get_value(sl)\n"
        "ge.gui.set_checked(cb, false)\n"
        "checked_after_set = ge.gui.get_checked(cb)\n"
        "ge.gui.set_text(b, 'Renamed')\n"
        "text_after_set = ge.gui.get_text(b)\n"));
    GE_CHECK_EQ(global.EntityCount(), static_cast<size_t>(7));
    GE_CHECK(vm.RunString("assert(count == 7)"));
    GE_CHECK(vm.RunString("assert(value_after_set == 7)"));
    GE_CHECK(vm.RunString("assert(checked_after_set == false)"));
    GE_CHECK(vm.RunString("assert(text_after_set == 'Renamed')"));

    global.BuildDrawList();
    Entity button = global.FindByName("LuaBtn");
    GE_CHECK(!button.IsNull());
    GE_CHECK_EQ(global.GetText(button), std::string("Renamed"));
    const GuiRect rect = global.Ecs().Get<UIRect>(button)->computed;
    ClickAt(global, rect.CenterX(), rect.CenterY());
    GE_CHECK(vm.RunString(
        "local ev = ge.gui.poll()\n"
        "assert(ev ~= nil)\n"
        "poll_type = ev.type\n"
        "poll_id = ev.id\n"
        "assert(ev.type == 'click')\n"
        "assert(ev.id == created_button)\n"));
    GE_CHECK(vm.RunString("assert(poll_type == 'click')"));
    GE_CHECK(vm.RunString("assert(ge.gui.poll() == nil)"));
    GE_CHECK(vm.RunString("ge.gui.destroy(created_button)"));
    GE_CHECK(global.FindByName("LuaBtn").IsNull());
    vm.Shutdown();
    global.Clear();
    global.Initialize(1280, 720);
}