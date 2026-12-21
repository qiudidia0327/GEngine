# 编辑器工具与平台抽象（阶段16.1）

本文件覆盖 v2.1 增补 16.1：国际化、资源导入向导、只读更新检查、首次启动新手引导与 Linux 平台抽象预留。

## 1. 国际化（i18n）

- 语言文件：`assets/i18n/zh-CN.json`（默认）、`assets/i18n/en-US.json`。
- 编辑器所有新增可见文案使用 `tr("key")`；缺失 key 回退 key 文本并 Warn（`I18n::Get()`）。
- 语言切换：菜单 **编辑器 → 语言 (Language)** → `简体中文 (zh-CN)` / `English (en-US)`；
  选择后立即调用 `I18n::Get().SetLanguage()` 并把 `"language"` 写入 `<ProjectRoot>/user_settings.json`，
  下次启动由 `EditorShell::OnInitialize` 读取该字段初始化语言。
- 测试 `packaging.i18n_languages_and_platform_isolation` 校验 zh-CN 与 en-US 的 key 集合完全一致、
  值非空，并验证运行时切换后 `tr("panel.ai")` 文案变化。

## 2. 资源导入向导（`.geimport`）

- 后端：`src/build/AssetImport.h/.cpp`（`AssetImport::Inspect(path, projectRoot)`）。
- 支持类型：
  - 贴图 `.png/.jpg/.jpeg/.bmp/.tga`（stb_image 头信息）
  - 模型 `.obj`（tinyobjloader）
  - 音频 `.wav/.ogg`（miniaudio 解码）
  - 其他扩展名 → `Error unsupported_format`
- 问题分级（`ImportSeverity`）：
  - **Error**：无法导入（文件缺失 `file_missing`、空文件 `file_empty`、解码失败
    `decode_failed`/`audio_decode_failed`、OBJ 无几何 `obj_no_geometry`/`obj_empty`、音频空
    `audio_empty`、不支持格式）；出现 Error 时 `report.ok=false`，不能生成 `.geimport`。
  - **Warn**：可继续但建议处理（贴图 >4096 px `large_texture`、贴图 >4MB `large_file`、
    OBJ 包围盒 <0.01 `too_small` 或 >1000 `too_large`、音频采样率非 44.1k/48k
    `unusual_sample_rate`、声道 >2 `too_many_channels`）。
  - **Tip**：建议（贴图非 2 次幂 `non_power_of_two` 并给出建议尺寸、RGBA `alpha_channel`、
    OBJ 缺法线 `missing_normals`/缺 UV `missing_uvs`/轴向确认 `axis_check`、音频 >60s
    `long_audio`/<50ms `short_audio`）。
- 输出设置：`AssetImport::SaveSettings(report)` 写入 `<asset 绝对路径>.geimport`：

```json
{
  "format_version": 1,
  "asset": "assets/player.png",
  "type": "texture",
  "ok": true,
  "settings": { "wrap": "clamp", "filter": "linear", "mipmaps": true },
  "stats": { "width": 100, "height": 50, "channels": 4, "file_bytes": 312 },
  "issues": [
    { "severity": "tip", "code": "non_power_of_two", "message": "...", "suggestion": "..." }
  ]
}
```

- 编辑器 UI：菜单 **文件 → 导入资源…** 打开“资源导入向导”窗口（`DrawImportWizard`）：
  输入或由选中资源带入路径 →「校验」显示 Error/Warn/Tip 计数与逐条消息/建议 → 无 Error 时可点
  「生成 .geimport」保存设置；结果通过 `AssetImport::LoadSettings` 可读回。

## 3. 更新检查（只读，失败静默）

- 后端：`src/build/UpdateChecker.h/.cpp`。
- 配置：`<ProjectRoot>/user_settings.json` 中的 `"update_url"`（默认空 = 关闭，不发任何网络请求；
  `UpdateChecker::LoadUrlFromSettings/SaveUrlToSettings` 会保留文件内其它键如 `shortcuts`/`language`）。
- 版本清单 JSON：`{"version":"x.y.z","url":"...","notes":"..."}`（兼容 `latest_version`/`download_url`）。
- `CheckForUpdates(url, currentVersion)` 通过 `platform::HttpSend` 只读 GET（连接 3s / 总超时默认 8s），
  比较语义化版本号（忽略前导 `v` 与 `-`/`+` 后缀），返回状态：
  `Disabled` / `UpToDate` / `UpdateAvailable` / `Failed`。
- **绝不自动下载或安装**；任何网络/HTTP/JSON 失败只写 `Warn` 日志（模块 `updater`，错误码 7002），
  UI 不弹窗、不提示错误（静默），不会阻挡编辑器。
- 菜单 **帮助 → 检查更新**（`RunUpdateCheckAction`）：成功时把结果写入状态栏（发现新版本 / 已是最新 /
  未配置），失败时状态栏保持不变。

## 4. 首次启动 5 步新手引导

- 状态管理：`src/editor/onboarding/Onboarding.h/.cpp`（单例 `Onboarding::Get()`，可无头测试）。
- 状态存于 `user_settings.json` 的 `"onboarding": {"step": n, "completed": bool, "skipped": bool}`；
  保存时合并已有 JSON，不覆盖 `shortcuts` / `language` / `update_url`。
- 5 步内容（i18n key `guide.stepN.title/body`）：
  1. 新建工程（文件→新建 Ctrl+N，选择模板）
  2. 拖节点（场景树/2D 视口 Q/W/E/R，检查器实时更新）
  3. 写一行 Lua（脚本工作区 Ctrl+5，`ge.log("hello")`，Ctrl+S 语法检查与热重载）
  4. 连一个蓝图（蓝图工作区 Ctrl+4，flow.start → debug.print，运行预览）
  5. 运行游戏（▶ / F5，F7 暂停，F6 停止；也可用 AI 助手面板）
- 流程：
  - 首次启动：`EditorShell::OnInitialize` 读取设置，`ShouldShowOnFirstRun()` 为真时自动打开引导窗口。
  - 窗口按钮：跳过（`Skip`）、上一步、下一步、完成（最后一步 `Complete`），每次操作持久化。
  - 帮助 → 新手引导：`ResetForReplay()` 回到第 1 步并重新显示，可反复重看。
  - 有效状态下 `ShouldShowOnFirstRun()` 为 false（已跳过或已完成均不再自动弹出）。

## 5. Linux 平台抽象预留

- 原则：Windows 专属 API 只允许出现在 `src/platform/`（以及构建脚本）；
  `src/` 其它目录不得 `#include <windows.h>` / `<winhttp.h>` / `<psapi.h>`，不得直接使用
  `WinHttp*` / `MiniDumpWriteDump` / Job Object / `CreateProcess` 等符号。
- 平台层文件：
  - `platform/CrashHandlerWin.cpp` / `CrashHandlerPosix.cpp`（minidump / 预留 stub）
  - `platform/HttpClientWin.cpp`（WinHTTP）/ `HttpClientPosix.cpp`（预留 stub）
  - `platform/ProcessWin.cpp`（当前进程 id、峰值内存 psapi、隐藏子进程 Job Object）/
    `ProcessPosix.cpp`（`getpid`/`getrusage` 与 `RunProcessHidden` stub）
  - `platform/GLHeaders.h`（Windows 下集中引入 `<windows.h>` + `<GL/gl.h>`，供 `render/GLRenderer.cpp` 使用）
  - `platform/FileSystem.cpp`、`Window.cpp`、`Input.cpp` 等平台实现
- 核心层通过 `core/CommandLine.cpp`（`platform::CurrentProcessId`）、`benchmark/Benchmark.cpp`
  （`platform::PeakMemoryMb`）、`render/GLRenderer.cpp`（`platform/GLHeaders.h`）等调用平台抽象。
- CMake：`ge_options` 在非 Windows 平台定义 `GE_PLATFORM_LINUX=1`；`WIN32` 分支链接
  `opengl32 dbghelp winhttp psapi`，`else()` 分支编译 `CrashHandlerPosix.cpp`、
  `HttpClientPosix.cpp`、`ProcessPosix.cpp`；配置阶段输出 `[ge_platform] ...` 状态信息。
  Linux 仅为预留分支：SDL2 等依赖可跨平台，但本阶段不承诺 Linux 构建/运行。
- 测试 `packaging.i18n_languages_and_platform_isolation` 扫描 `src/`（排除 `src/platform/`）
  确保无 Windows 头文件/API 泄漏，并校验 CMake 中存在 `GE_PLATFORM_LINUX=1`、
  `GERuntime` 与三个 POSIX 源文件分支。

## 6. 测试覆盖（`tests/unit/TestBuild.cpp`）

- `packaging.asset_import_wizard_grades_issues_and_writes_geimport`
- `packaging.update_checker_readonly_and_silent_failure`
- `packaging.onboarding_guide_state_and_settings_merge`
- `packaging.i18n_languages_and_platform_isolation`

## 7. 编辑器增强（v0.19.0 第二轮，14 项）

### 7.1 编辑器设置窗口（编辑器 → 编辑器设置）
- **外观**：UI 缩放滑块 0.75–3.0（松开鼠标即热应用 `applyUiScale`：`GodotTheme::Apply` + `LoadFonts` + 重建字体纹理并释放 GL/Vulkan 字体贴图）；浅色主题开关（`GodotTheme::SetLightTheme` + `applyTheme`，持久化到 `user_settings.json` 的 `theme: dark|light`）。
- **快捷键改键**：表格 4 列（名称/上下文/快捷键/动作），每行「改键」进入捕获模式（`ShortcutManager::SetCaptureMode(true)` + `PollPressedKey`，Esc 取消），成功后 `Rebind` 并保存 `user_settings.json` 的 `shortcuts`；「恢复默认快捷键」调用 `ResetToDefaults`。
- 启动时读取 `theme`、`ui_scale`（`GE_UI_SCALE` 环境变量优先）。诊断开关：`GE_SHOW_SETTINGS=1` 启动即打开设置窗口、`GE_LIGHT_THEME=1` 强制浅色主题。

### 7.2 自动保存与崩溃恢复
- 编辑中每 20s 写 `<ProjectRoot>/.autosave/`：`manifest.json`（`cleanExit:false`、时间、场景来源、脚本列表）+ `scene.gescene` + `scripts/<file>`。
- 正常退出（`EditorShell::OnShutdown`）将 manifest 标记 `cleanExit:true`。
- 启动时 `HasUncleanAutosave` 为真则弹出 **崩溃恢复** 模态框：恢复→`recoverAutosave` 载入场景与脚本（可 Undo）；放弃→仅关闭并把 manifest 标为干净。`GE_SHOW_RECOVERY=1` 可强制预览弹窗。

### 7.3 搜索、快捷键与拖放
- `Ctrl+D` 复制节点/蓝图节点（场景复制可撤销、位置 +0.5、UID 跨 Undo/Redo 稳定）；`F2` 场景树内联重命名；`Ctrl+Shift+F` 聚焦搜索面板。
- 搜索面板索引场景节点、`.gelua` 脚本行、`.gebp` 蓝图行与资源路径（每文件 ≤20 条、总计 ≤300 条、2.5s 缓存），双击跳转。
- 文件管理器 `.geprefab`/`.gescene` 行可拖拽（payload `GE_ASSET_PATH`）：场景树按悬停节点作父级；2D 视口按鼠标世界坐标落点；3D 视口射线投射到 y=0 地面。实例化统一走可撤销命令。
- 文件管理器缩略图：选中图片解码 RGBA 采样 28×28 色块；选中音频提供「试听/停止试听」（`AudioSystem::Play`）。

### 7.4 玩法与可视化工具
- `components/TileMapComponent.h`（header-only）：`columns/rows/cellSize/color/visible/tiles`，`Resize` 保持重叠区，`TileAt` 越界返回空串；`ComponentRegistry` 注册 + 检查器编辑（多行文本每行一 row、`;` 分隔单元格）；`SceneModule` 2D 渲染在精灵层前逐格贴图渲染；2D 编辑器视口实时预览。
- 2D 编辑器视口：BoxCollider2D/CircleCollider2D 线框叠加（绿色=实体、琥珀色=trigger、带角标）；统计/操作提示与锁定徽标改为统一胶囊条（3D 视口同步胶囊化，浅色主题自适应）。
- 蓝图：多选（Shift/Ctrl 点选、空画布左键框选、Ctrl 追加）、整体拖动、批量删除；注释框（添加/拖动/改名/删除，会话内状态）；空画布左键拖改为框选，平移改用中键/右键/Space 或 Alt+左键。
- 脚本：`ImGuiColorTextEdit::Render` 在错误行底部绘制红色波浪下划线（行内波浪线）。

### 7.5 Golden 截图冒烟测试
- 脚本：`scripts/ui_smoke_test.ps1`（`-UpdateBaseline` 更新基线，可选 `-W/-H`）。
- 全程 `Start-Process -WindowStyle Hidden` + `--offscreen-ui 1440x960 --no-agent`，绝不弹可见窗口。
- 用例：`welcome`、`editor_main`、`editor_2d`、`blueprint`、`settings`（`GE_SHOW_SETTINGS=1`）、`light_theme`（`GE_LIGHT_THEME=1`）；基线位于 `tests/golden/ui/*.png`。
- 比对：缩放到 320×214 后统计通道平均绝对差；通过阈值：差异像素（平均差 >14）≤6% 且全图平均差 ≤6.0。
- 结果：6/6 PASS（差异 0.00%–0.04%，平均差 0.00–0.02）。
- 欢迎页打字机为真实时间动画，`welcome` 用例以 `GE_REDUCED_MOTION=1` 直接显示完整标语，保证截图基线确定。

## 8. 零代码新手方式（GEBehavior / GESheet / 事件表工作区）

面向「连蓝图都不会用」的新手：不写 Lua、不连连线，靠**选行为 + 填表单**就能做出会动的游戏逻辑。

### 8.1 GEBehavior 预设行为组件（`components/BehaviorComponent`）
- 组件名 `BehaviorComponent`，`behavior` 字段取 7 种预设之一，其余字段按行为解释：
  `spin`（绕轴自转，speed 度/秒）、`bob`（上下浮动，amplitude/frequency）、`patrol`（往返移动，axis/distance/speed）、
  `chase`（追 `targetName` 节点，停在 `stopDistance`）、`keyboard_move`（WASD/方向键移动，speed 像素或单位/秒）、
  `pulse`（缩放脉冲，amplitude/frequency）、`lifetime`（存活 `lifetime` 秒后自动销毁）。
- OnAttach 记录基准位置/缩放；OnUpdate 在基准上叠加，不改用户手动摆的场景初始值；找不到目标只 Warn 一次。

### 8.2 GESheet 事件表组件（`components/EventSheetComponent`）
- 组件名 `EventSheetComponent`，`rules` 数组每条是「当 <事件>… 就 <动作>…」：
  事件 `start` / `update` / `key_pressed` / `key_down` / `timer`（`value` 秒周期）/ `near`（`param` 节点距离 ≤ `value` 时边沿触发）；
  动作 `print`（`text`）/ `move` / `rotate` / `set_position`（`x,y,z`，`update`/`key_down` 下按每秒乘 dt）/ `set_active`（`x>=0.5` 显示/隐藏，`target` 留空 = 自己）/ `destroy` / `play_sound`（`text` 为 .ogg 路径）。
- 每个缺失目标/未知键/未知动作只 Warn 一次，不崩溃；ToJson/FromJson 全字段序列化（可撤销、可保存进场景）。

### 8.3 事件表工作区（`Workspace::Sheet`，工具栏「事件表」/ Ctrl+7）
- 左侧 250px 场景节点树（节点名后显示 `[规则数]`，选中同步到场景树/检查器）；右侧规则编辑器：
  「+ 添加规则」（默认 start → 打印「你好，GEngine！」）、每条规则卡片「当 [事件] [参数] [启用] [删除规则]」+「然后」动作行
  （动作类型、目标、参数：print 文本 / move·rotate·set_position xyz / set_active 显示勾选 / play_sound 路径 / 删除 / 添加动作）。
- 所有编辑经 `SceneEditor::ApplyComponentJson` 进入撤销栈（Drag/文本框在失焦时合并为一步 Undo）；Play 运行时只读锁定。
- 行内控件按剩余宽度自适应换行（`SameLineIfRoom`），右侧 AI 面板展开时也不会被裁切。
- 诊断钩子：`GE_EDITOR_WORKSPACE=6` 直达事件表工作区，`GE_SHEET_PREVIEW=1` 自动选中首个带事件表的节点，`GE_HIDE_ONBOARDING=1` 跳过首次引导。

### 8.4 设置 → 个性化 与欢迎页打字机
- 设置窗口「个性化」节：6 个圆角预设强调色（Godot 蓝/薄荷/樱花/琥珀/紫罗兰/绯红）+ 自定义取色（ColorEdit3）+ 恢复默认；
  强调色写入 `user_settings.json` 的 `accent_color`，`GodotTheme` 自动派生 Hover/Active/Selection 色；非法 hex 回退默认并 Warn。
- 欢迎页打字机：`welcome.tagline` 先延迟 0.45s，再按 0.115s/字逐字淡入并上滑 5px，打字中光标常亮、完成后 2Hz 闪烁；
  设置里可开关与调速（0.5–2.5x，写 `welcome_typewriter` / `welcome_typewriter_speed`）；回到欢迎页会重播；
  `GE_REDUCED_MOTION=1` 直接显示完整标语（减少动画/确定性截图）。
- 截图存档：`docs/showcase/ui/16_welcome_typewriter.png`、`17_editor_settings_personalization.png`、`18_event_sheet_workspace.png`、`19_welcome_typed_done.png`。

### 8.5 测试覆盖（`tests/unit/TestBeginnerFlow.cpp`）
- `beginner.behavior_registry_roundtrip` / `behavior_spin_and_bob` / `behavior_chase_stops_at_distance` / `behavior_keyboard_move_and_lifetime`
- `beginner.sheet_start_actions_and_serialization` / `sheet_key_events` / `sheet_timer_near_and_destroy` / `sheet_bad_parameters_warn_without_crashing`
- `beginner.accent_color_override`

## 9. 4.2.0 操作与 UI 人性化打磨（`src/editor/shell`、`src/editor/ui`、`src/editor/welcome`）

### 9.1 十个工作区标签栏与响应式
- 顶栏工作区标签按 `Workspace` 枚举索引直接取图标（`ui::WorkspaceIcon(i)`，10 项表 + 越界保护），修复旧实现 `i % 6` 导致的图标错位。
- 标签栏三态自适应（纯函数 `ui::ComputeTabBarLayout`，可单测）：宽度充足→图标+中文标签；中等→仅图标紧凑模式；极窄→只显示前若干图标，其余收进「更多工作区」弹出菜单，保证 1280×800 / 1366×768 下不截断、不与播放控件重叠。
- 每个标签 tooltip 为「中文名 (Ctrl+N)」；当前激活标签高亮（Godot 主题选中态）。
- 菜单栏新增「工作区」菜单：10 个工作区逐项列出，当前项勾选，右侧显示 `Ctrl+1..9 / Ctrl+0`，窄屏标签栏溢出时仍可从菜单切换。

### 9.2 快捷键与外壳反馈
- `workspace_7..10`（事件表/动画/音效/瓦片地图）默认绑定 `Ctrl+7/8/9/0`，由 `EditorShell::RegisterWorkspaceSwitchShortcuts()` 注册；`workspace_1..6` 仍由 `ShortcutManager::RegisterDefaults()` 提供。「帮助 → 快捷键」窗口自动列出。
- 「编辑器 → 重置界面布局」改为先弹 `ui::ConfirmModal` 确认，避免误操作丢失自定义停靠布局。
- 窄屏（<1366px）默认 Dock 左右栏比例由 21%/25% 调整为 20%/23%，中央工作区保留更多宽度；用户拖动分隔条后的布局仍持久化。
- 工作区内容缺失时显示 `ui::EmptyState`（图标 + 中文标题 + 提示），替代原来的单行裸文本。

### 9.3 欢迎页快速入口
- 欢迎主界面新增「创作工作台 · 快速进入」区块：动画编辑器 / 音效创作台 / 瓦片地图创作器三张紧凑卡片（图标 + 标题 + 一句话说明 + 悬停抬升/描边），点击后优先打开 `projects/MyGame` 示例工程并切换到对应 `Workspace`，无工程时也可直接进入空场景。
- 区块位于主操作卡片与「从文件夹打开」之间，高度受限时最近工程列表自动少显示行，1440×960 与 1280×800 均无纵向溢出。

### 9.4 通用控件（`src/editor/ui/Widgets.h/.cpp`）
- `ui::SectionHeader(id, icon, title, tooltip)`：Godot 风格图标标题行（悬停高亮）。
- `ui::EmptyState(icon, title, hint, buttonLabel, id)`：居中空状态占位，可选操作按钮，返回是否点击。
- `ui::ConfirmModal(id, title, message, confirm, cancel, danger)`：模态确认弹窗，返回是否确认。
- `ui::WorkspaceIcon(index)` / `kWorkspaceIconCount`：工作区图标单一来源（与 `Workspace::Count` 编译期断言一致）。
- `ui::ComputeTabBarLayout(...)` / `TabBarLayout` / `TabBarMode`：标签栏响应式布局纯函数。
- 新增图标 `More`（溢出菜单）、`Film`（动画）、`Wave`（音效）、`Grid`（瓦片地图）。

### 9.5 i18n 与检查脚本
- 新增片段 `src/editor/ui/i18n/zh-CN.json`、`en-US.json`（`ui.` 前缀，共 14 键），由协调者合并进 `assets/i18n/*.json`；合并前本地截图中新键会显示为键名，属预期。
- `scripts/check_i18n_keys.py`（仅标准库）：校验 zh/en 键集一致、值非空；扫描 `src/**/*.cpp|*.h` 中字面量 `tr("...")`/`trf("...")` 是否存在于主表+片段合并视图；`--strict` 时发现问题返回非零。

### 9.6 测试与截图
- 单测 `tests/unit/TestUiUx.cpp`（suite=`uiux`）：zh/en 键对齐非空、`Workspace` 数量与 `WorkspaceKey`/`WorkspaceShortcutText` 映射、工作区图标表长度、快捷键表无冲突且 `workspace_1..10` 绑定齐全、`ComputeTabBarLayout` 三态。
- 截图证据：`build_agent/_shots/ui/` 下 `welcome_*` 与 `ws0_*`..`ws9_*`（1440×960）及 `ws0/ws7/ws8/ws9` 的 1280×800 窄屏组。
