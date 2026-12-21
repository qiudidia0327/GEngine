# GUI — GEngine 自研 ECS 驱动 UI 框架

`GUI`（命名空间 `ge::gui`，运行时入口 `GuiSystem::Get()`）是专为 GEngine 构建的 **retained-mode** 界面框架：界面本身就是 ECS 世界里的实体与组件，布局、输入、逻辑与渲染全部通过分阶段系统执行，并桥接到 GEngine 现有的 `HudDrawList`（OpenGL / Vulkan 运行时均可显示）。

- 源码：`src/gui/`（CMake 模块 `cmake/modules/module_gui.cmake`，静态库 `ge_gui`）
- 示例工程：`projects/GuiShowcase`（全部界面由 Lua `ge.gui.*` 运行时创建）
- 单元测试：`tests/unit/TestGui.cpp`（`GEEditor.exe --headless --run-tests gui`）

## 架构

```
UI 实体 (Entity + 组件)
        │
        ▼  World::RunStage
┌──────────────┬──────────────┬──────────────┬──────────────┐
│ Layout (0)   │ Input (1)    │ Update (2)   │ Render (3)   │
│ 锚点/弹性/  │ 命中测试/悬停│ 用户 ECS 系统│ 生成绘制命令 │
│ Grid/滚动   │ /点击/焦点   │ (AddSystem)  │ 列表         │
└──────────────┴──────────────┴──────────────┴──────────────┘
        │
        ▼  GuiSystem::RenderToHud(HudDrawList&)
   GEngine 屏幕空间 HUD 渲染（GL / Vulkan）
```

### ECS 内核（`GuiEcs.h/.cpp`）

- `Entity{index, generation}`：带代数计数防止 ABA；`Destroy` 回收索引，旧句柄仍判定为失效。
- `World`：每个组件类型一个稀疏集（dense 数组 + sparse 索引表），`Emplace/Get/Has/Remove/Count`、`ForEach<Ts...>`、`EntitiesWith<Ts...>`。
- `SystemStage`：`Layout=0, Input=1, Update=2, Render=3`；`AddSystem(stage, name, fn)` / `RemoveSystem` / `RunStage`。`Clear()` 清空实体与组件但保留已注册系统。

### 组件（`GuiComponents.h`）

| 类别 | 组件 |
|---|---|
| 结构 | `UIName`、`UIHierarchy{parent, children, order}`、`UIRect{anchorMin, anchorMax, pivot, pos, size, minSize, maxSize, computed}` |
| 布局 | `UILayout{Row/Column/Grid/None, padding, gap, columns, mainAlign, crossAlign}`、`UILayoutItem{grow, absolute}` |
| 外观 | `UIStyle{background, border, textColor, borderWidth, borderRadius, opacity, visible, clipChildren, zIndex, fontSize}`、`GuiTheme`（Fusion 深蓝青色板） |
| 控件 | `UIText`、`UIButton`（Primary/Secondary/Ghost/Danger）、`UICheckbox`、`UISlider`、`UIProgressBar`、`UIScrollView` |
| 交互 | `UIInteraction{hovered, pressed, focused, visibleInTree}`、`GuiInputState`、`GuiEvent{Click/ValueChanged/CheckedChanged}` |

### GuiSystem（`GuiSystem.h/.cpp`）

- 视图：`Initialize(w, h)`、`SetViewport(w, h)`、`Clear()`、`Shutdown()`。
- 工厂：`CreateCanvas/Panel/Label/Button/Checkbox/Slider/ProgressBar/ScrollView`（可传父实体与名称）。
- 层级：`SetParent`（`order` 控制绘制/命中顺序）、`Destroy` / `DestroyDeferred`、`FindByName`、`RenderOrderChildren`（按 `zIndex → order → entity index` 排序）。
- 属性：`SetRect/SetAnchor/SetSize/SetText/SetVisible/SetEnabled/SetValue/SetChecked/FitToContent`。
- 文本测量：默认估算与运行时 HUD 位图字体一致（ASCII 0.75em、CJK 1.0em）；可用 `SetTextMeasure(fn)` 安装自定义字体测量。
- 帧循环：`Update(dt, input)` = Layout → Input → Update →（有脏标记再 Layout）→ Render；`UpdateFromInput(dt)` 从 `ge::Input` 轮询鼠标/滚轮/键盘边沿/文本。
- 输出：`BuildDrawList()`、`DrawList()`（`GuiDrawCommand{Rect/RoundRect/Border/Text/Line}`）、`EmitToHud`、`RenderToHud`。

## 布局系统（`GuiLayout.cpp`）

- 锚点：`anchorMin/anchorMax` 相同为点锚点（用 `size` 与 `pivot/pos`）；不同为拉伸锚点（跨度为父内容区比例，`size` 为偏移）。父容器 padding 会收缩子内容区。
- Row / Column：按 `UILayoutItem::grow` 分配主轴剩余空间；`mainAlign=Start/Center/End`；`crossAlign=Start/Center/End/Stretch`。
- Grid：等宽列（`(inner.w - gap*(columns-1)) / columns`），行高取该行子项最大首选高度。
- ScrollView：自动测量内容尺寸（或显式 `contentSize`），按 `vertical/horizontal` 夹紧偏移并平移子树；默认裁剪子绘制与命中测试。
- `absolute=true` 的子项跳过流式布局，按其锚点独立定位。

## 交互与事件（`GuiInput.cpp`）

- 命中测试按渲染顺序逆序取最顶层，可交互控件要求 `enabled` 且 `visibleInTree`；`clipChildren` / ScrollView 参与裁剪。
- 按钮：悬停/按下态，按下并在同一控件上释放才触发 `Click`；禁用或移出释放取消。
- 复选框：点击切换，发出 `CheckedChanged` 并调用 `onChanged(Entity, bool)`。
- 滑块：点击/拖动按轨道比例设值并按 `step` 吸附，夹紧到 `[min, max]`；变化时发出 `ValueChanged` 并调用 `onChanged(Entity, float)`。
- 焦点：`Tab` 在可见可用控件间循环；`Enter/Space` 激活按钮/复选框；方向键、`Home/End` 调整焦点滑块；`Escape` 取消按下/拖动。
- 回调安全：触发前复制 `std::function` 并先入队事件，回调中销毁控件不会悬空访问。
- 事件队列：`PollEvent`；`HoveredEntity / PressedEntity / FocusedEntity` 可随时查询。

## 渲染与 HUD 桥接（`GuiRender.cpp`）

- `GuiDrawCommand` 含 `clip / hasClip`（由 `clipChildren` 与滚动视图继承）。
- `RenderToHud(HudDrawList&)` 将圆角矩形拆成上下 strips + 中心矩形，圆角边框拆成直边矩形与四角线段；所有矩形、边框与线段在桥接时按 `clip` 裁剪，越界文本整段跳过（`HudDrawList` 无逐字符 scissor）。
- 运行时接入：`SceneModule` 在 `OnUpdate` 调用 `GuiSystem::Get().UpdateFromInput(dt)`，在 `OnRender` 调用 `SetViewport` + `RenderToHud(HudDrawList::Get())`；切场景/重置/关闭时 `Clear()`。

## C++ 快速开始

```cpp
#include "gui/GuiSystem.h"
using namespace ge::gui;

void BuildUi() {
    GuiSystem& gui = GuiSystem::Get();
    gui.Initialize(1280, 720);
    Entity canvas = gui.CreateCanvas("Root");
    Entity panel = gui.CreatePanel(canvas, "Menu");
    gui.SetRect(panel, 80, 80, 320, 220);
    gui.Ecs().Get<UILayout>(panel)->kind = UILayout::Kind::Column;
    Entity title = gui.CreateLabel("GEngine GUI", panel, "Title");
    Entity play = gui.CreateButton("开始游戏", [](Entity) { /* start game */ }, panel, "Play");
    gui.SetSize(play, 0, 38);
}

// 每帧（或交给 SceneModule::OnUpdate 自动完成）
// GuiSystem::Get().UpdateFromInput(dt);
// 渲染：GuiSystem::Get().RenderToHud(HudDrawList::Get());
```

自定义 ECS 系统：

```cpp
gui.Ecs().AddSystem(SystemStage::Update, "spin", [](float dt) {
    // 在 Layout/Input 之后、Render 之前运行；可读写任意 GUI 组件
});
```

## Lua API：`ge.gui.*`

脚本在 `OnStart` 创建界面，在 `OnUpdate` 用 `ge.gui.poll()` 轮询事件（框架不保存 Lua 回调，避免实体生命周期与 Lua 状态绑定）。

### 构造（返回 uint64 句柄；`parent` 可省略或传 0）

| 函数 | 说明 |
|---|---|
| `ge.gui.canvas([name])` | 全视口根画布 |
| `ge.gui.panel([parent], [name])` | 面板（含 `UILayout`，默认 Column 风格容器 padding 12） |
| `ge.gui.label(text, [parent], [name])` | 文本标签（按文本自适应尺寸） |
| `ge.gui.button(label, [parent], [name])` | 按钮（Primary/Secondary/Ghost/Danger） |
| `ge.gui.checkbox(label, [checked], [parent], [name])` | 复选框 |
| `ge.gui.slider(min, max, value, [parent], [name])` | 滑块 |
| `ge.gui.progress(value, [parent], [name])` | 进度条（默认 0..1，显示百分比） |
| `ge.gui.scroll([parent], [name])` | 滚动视图（Column 布局、裁剪、滚轮滚动、滚动条） |

### 修改与查询

- 层级：`set_parent(child, parent, [order])`、`destroy(id)`、`clear()`、`entity_count()`。
- 属性：`set_rect(id,x,y,w,h)`、`set_anchor(id,minX,minY,maxX,maxY)`、`set_size(id,w,h)`、`set_text(id,text)`、`get_text(id)`、`set_visible(id,bool)`、`set_enabled(id,bool)`、`set_value(id,v)`、`get_value(id)`、`set_checked(id,bool)`、`get_checked(id)`、`fit_to_content(id)`。
- 样式：`set_background(id,r,g,b,a?)`、`set_text_color(id,r,g,b,a?)`、`set_border(id,r,g,b,a?,width?,radius?)`、`set_radius(id,r)`、`set_font_size(id,size)`、`set_variant(id,"primary"|"secondary"|"ghost"|"danger")`（颜色分量 0..1）。
- 布局：`set_layout(id, "row"|"column"|"grid"|"none", [gap], [padding])`、`set_columns(id,n)`、`set_align(id,main,cross)`（`start|center|end|stretch`）、`set_grow(id,grow)`、`set_absolute(id,bool)`、`set_scroll(id,x,y)`、`set_scroll_size(id,w,h)`。
- 状态：`hovered()`、`focused()`、`pressed()` 返回句柄或 `0`。

### 事件轮询

```lua
function OnStart(self)
  ge.gui.clear()
  local canvas = ge.gui.canvas("Demo")
  local panel  = ge.gui.panel(canvas, "Menu")
  ge.gui.set_rect(panel, 40, 40, 320, 260)
  ge.gui.set_layout(panel, "column", 10, 16)

  btn  = ge.gui.button("开始游戏", panel)
  ge.gui.set_variant(btn, "primary")
  ge.gui.set_size(btn, 0, 38)

  chk  = ge.gui.checkbox("全屏", true, panel)
  vol  = ge.gui.slider(0, 100, 65, panel)
  prog = ge.gui.progress(0.65, panel)
end

function OnUpdate(self, dt)
  while true do
    local ev = ge.gui.poll()
    if not ev then break end
    if ev.type == "click" and ev.id == btn then
      print("clicked")
    elseif ev.type == "value_changed" and ev.id == vol then
      ge.gui.set_value(prog, ev.value / 100.0)
    elseif ev.type == "checked_changed" and ev.id == chk then
      print("fullscreen", ev.checked)
    end
  end
end
```

`ge.gui.poll()` 返回 `{type="click"|"value_changed"|"checked_changed", id=<句柄>, value=<number>, checked=<bool>}`，队列为空返回 `nil`。

## 示例工程 GuiShowcase

`projects/GuiShowcase` 用纯 Lua `ge.gui.*` 搭出完整界面：顶部栏、左侧按钮/复选框/滑块/进度条控件面板、右侧三列数据卡片与可滚动任务列表。脚本：`projects/GuiShowcase/assets/scripts/gui_showcase.gelua`。运行方式：

- 编辑器打开 `projects/GuiShowcase` 后运行场景；
- 或 `build_agent\bin\GEEditor.exe --project projects\GuiShowcase --runtime`（退出码 / `--frames N` 可配合截图）。

## 扩展指引

- 新控件：在 `GuiComponents.h` 增加组件 → `GuiSystem` 增加工厂与属性 helper → `GuiRender` 增加 `DrawXxx` → `GuiInput` 接入命中/事件 → `GuiBindings` 暴露 Lua API 并登记 `LuaApiRegistry` → 补 `TestGui.cpp`。
- 新布局：在 `UILayout::Kind` 增加枚举并在 `GuiLayout.cpp::RunLayoutSystem` 中写入 `GuiRect`，其余系统会自动消费 `computed`。
- 自定义渲染后端：直接读取 `GuiSystem::DrawList()` 的 `GuiDrawCommand`，或实现自己的 `EmitToXxx`。

## 验证

```powershell
# 构建（隔离目录）
powershell -NoProfile -ExecutionPolicy Bypass -File scripts\agent_build.ps1 -Target GEEditor
# 仅 GUI 测试
build_agent\bin\GEEditor.exe --headless --run-tests gui
```

`TestGui.cpp` 覆盖：ECS 实体回收/代数句柄、稀疏集增删与多组件查询、阶段系统执行顺序、锚点/拉伸/Row grow/Column/Grid/Scroll 布局、滚轮滚动与裁剪命中、按钮悬停/点击/禁用/取消、焦点与键盘导航、复选框/滑块事件与夹紧、zIndex 绘制与命中顺序、HUD 桥接文本/圆角/边框/裁剪、进度条、文本自适应、层级销毁/可见性、160 控件压力网格、`ge.gui.*` Lua API 端到端。