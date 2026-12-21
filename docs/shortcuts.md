# GEngine 编辑器快捷键（对标 Godot）

快捷键集中注册在 `src/editor/shortcuts/ShortcutManager`，可在「帮助 → 快捷键」面板查看冲突（冲突项标红）；用户改键持久化到 `user_settings.json`（仅保存覆盖项）。

| 快捷键 | 功能 | 适用面板（上下文） |
|---|---|---|
| Ctrl+S | 保存当前工作区工程（场景/脚本/蓝图/动画/音效/瓦片地图，按焦点分发） | 全局 |
| Ctrl+Shift+S | 另存为 | 全局 |
| Ctrl+Z / Ctrl+Y | 撤销 / 重做（场景、蓝图、脚本统一 UndoStack） | 全局 |
| Ctrl+D | 复制选中节点/蓝图节点 | 场景 / 蓝图 |
| Delete | 删除选中节点（可撤销） | 场景 / 蓝图 |
| F2 | 重命名节点 | 场景树 |
| F5 | 运行（Play 模式） | 全局 |
| F6 | 停止运行 | 全局 |
| F7 | 暂停/继续 | 全局（Play） |
| Ctrl+N | 新建场景/脚本/蓝图（按当前工作区） | 全局 |
| Ctrl+O | 打开/切换工程（返回欢迎主界面；会先停止正在运行的 Play） | 全局 |
| Ctrl+F | 查找（脚本/蓝图/资源） | 脚本 / 蓝图 |
| Ctrl+K / Ctrl+I | 脚本编辑器行内 AI：`Ctrl+K` 切换输入框，`Ctrl+I` 直接打开（需 AI 模块） | 脚本 |
| Ctrl+G | 跳转到行 | 脚本 |
| Ctrl+/ | 注释/取消注释 | 脚本 |
| Ctrl+Space | 触发 Lua API 补全 | 脚本 |
| Q / W / E / R | 选择 / 移动 / 旋转 / 缩放 Gizmo | 视口 |
| F | 聚焦选中物体 | 视口 |
| 空格+左键拖拽 / 滚轮 / 右键拖拽 | 平移 / 缩放 / 旋转视口 | 视口 |
| Ctrl+Shift+F | 全局搜索资源/节点 | 全局 |
| Ctrl+1..9、Ctrl+0 | 切换工作区：场景/2D/3D/蓝图/脚本/AI/事件表/动画/音效/瓦片地图（第 10 个「瓦片地图」用 `Ctrl+0`）；菜单栏「工作区」可鼠标选择 | 全局 |
| Space | 音效创作台播放/停止当前预览（文本输入时不触发）；视口内为平移拖拽修饰键 | 音效 / 视口 |

## 设计说明

- 每个快捷键带「上下文」：`global` 在任何面板生效；其它上下文（`script`、`scene`、`viewport` 等）仅在对应面板获得焦点时生效，避免与文本输入冲突（单键快捷键在文本输入期间自动禁用）。
- 场景工作区（场景 / 2D / 3D）同时承载视口与场景树，焦点上下文为 `scene` 时 `viewport` 与 `scene_tree` 上下文的快捷键（Q/W/E/R 切换 Gizmo、F2 重命名）同样生效。
- 同绑定且上下文重叠（相同面板，或任一方为 global）即判定为冲突：`ShortcutManager::FindConflicts()` 返回冲突 id 列表，帮助面板与设置中标红。
- 改键 GUI：菜单 **编辑器 → 编辑器设置**（或设置窗口内快捷键表）可点击每行的「改键」直接重新录入快捷键（Esc 取消），并在此处切换浅色主题 / UI 缩放滑块 / 个性化（强调色、欢迎页打字机）；无需手改 `user_settings.json`。
- 改键 API：`ShortcutManager::Rebind(id, ShortcutBinding::Parse("Ctrl+Alt+K"))`；`ResetToDefaults()` 恢复默认；`SaveToFile/LoadFromFile("user_settings.json")` 只写入被修改的快捷键。
- GEngine 4.1 新增工作区 `Animation=7` / `AudioLab=8` / `TileMap=9`：`workspace_7..10` 默认绑定 `Ctrl+7/8/9/0`，由 `EditorShell::RegisterWorkspaceSwitchShortcuts()` 注册（`workspace_1..6` 仍由 `ShortcutManager::RegisterDefaults()` 注册）；「帮助 → 快捷键」窗口自动列出全部条目并支持改键。
