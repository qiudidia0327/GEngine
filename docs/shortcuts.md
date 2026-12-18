# GEngine 编辑器快捷键（对标 Godot）

快捷键集中注册在 `src/editor/shortcuts/ShortcutManager`，可在「帮助 → 快捷键」面板查看冲突（冲突项标红）；用户改键持久化到 `user_settings.json`（仅保存覆盖项）。

| 快捷键 | 功能 | 适用面板（上下文） |
|---|---|---|
| Ctrl+S | 保存当前场景/脚本/蓝图（按焦点判断） | 全局 |
| Ctrl+Shift+S | 另存为 | 全局 |
| Ctrl+Z / Ctrl+Y | 撤销 / 重做（场景、蓝图、脚本统一 UndoStack） | 全局 |
| Ctrl+D | 复制选中节点/蓝图节点 | 场景 / 蓝图 |
| Delete | 删除选中节点（可撤销） | 场景 / 蓝图 |
| F2 | 重命名节点 | 场景树 |
| F5 | 运行（Play 模式） | 全局 |
| F6 | 停止运行 | 全局 |
| F7 | 暂停/继续 | 全局（Play） |
| Ctrl+N | 新建场景/脚本/蓝图（按当前工作区） | 全局 |
| Ctrl+O | 打开工程/资源 | 全局 |
| Ctrl+F | 查找（脚本/蓝图/资源） | 脚本 / 蓝图 |
| Ctrl+G | 跳转到行 | 脚本 |
| Ctrl+/ | 注释/取消注释 | 脚本 |
| Ctrl+Space | 触发 Lua API 补全 | 脚本 |
| Q / W / E / R | 选择 / 移动 / 旋转 / 缩放 Gizmo | 视口 |
| F | 聚焦选中物体 | 视口 |
| 空格+左键拖拽 / 滚轮 / 右键拖拽 | 平移 / 缩放 / 旋转视口 | 视口 |
| Ctrl+Shift+F | 全局搜索资源/节点 | 全局 |
| Ctrl+1..6 | 切换工作区（场景/2D/3D/蓝图/脚本/AI） | 全局 |

## 设计说明

- 每个快捷键带「上下文」：`global` 在任何面板生效；其它上下文（`script`、`scene`、`viewport` 等）仅在对应面板获得焦点时生效，避免与文本输入冲突（单键快捷键在文本输入期间自动禁用）。
- 同绑定且上下文重叠（相同面板，或任一方为 global）即判定为冲突：`ShortcutManager::FindConflicts()` 返回冲突 id 列表，帮助面板与设置中标红。
- 改键 API：`ShortcutManager::Rebind(id, ShortcutBinding::Parse("Ctrl+Alt+K"))`；`ResetToDefaults()` 恢复默认；`SaveToFile/LoadFromFile("user_settings.json")` 只写入被修改的快捷键。
