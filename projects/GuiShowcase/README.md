# GuiShowcase — GEngine GUI 框架示例

整个界面完全由 Lua `ge.gui.*` 在运行时创建（实体 + 组件 + Layout/Input/Update/Render 阶段系统），
用于展示 GEngine 4.2 自研 ECS 驱动 retained-mode UI 框架：

- 顶部品牌栏（Row 布局 + grow 弹性占位）
- 左侧控件面板：Primary / Secondary / Danger 按钮、复选框、滑块、进度条（Column 布局）
- 右侧内容面板：三列数据卡片（Row + grow + cross stretch）、可滚动任务列表（ScrollView + 滚轮/滚动条/裁剪）

脚本：`assets/scripts/gui_showcase.gelua`；完整 API 见 `docs/gui.md`。

```powershell
build_agent\bin\GEEditor.exe --project projects\GuiShowcase --runtime
```