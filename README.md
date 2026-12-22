# GEngine 4.2

> **创作，自由发生。** —— VeeStudio 出品的轻量、开源、2D / 3D 一体化游戏引擎

**GEngine 4.2.0** 是一个用 C++17 编写的 Windows 游戏引擎与完整创作工作台：从像素肉鸽到第一人称 3D，所有工具都在同一个窗口里。MIT 许可证，永久免费（含商用）。

## 4.2.0 更新重点

- **修复设置切换主题出现黑块且越点越大**：主题应用改为每次从基础样式重算，不再重复累加缩放；`WindowMinSize` 保持最小正值（1,1），高 DPI 下工具栏/状态栏不会被撑成黑色遮挡。
- **主界面精简**：移除欢迎页「创作工作台 · 快速进入」四列快捷入口。
- **MCP 修复**：AI 面板启动 HTTP MCP 后后台服务保持存活（不再随辅助进程结束被 Job Object 杀掉）；自动清理已退出服务的过期状态文件；安装包补齐 `查看MCP状态.bat`。
- **共享开发者账号**：主界面注册/登录的账号与官网共用云端账号目录，引擎注册后官网可直接登录，官网注册的账号也能在引擎登录；欢迎页右上角显示 `已登录 · 昵称`，旧本地账号可一键同步。
- **英文界面布局修复**：Dock 面板与弹窗改用不随语言变化的稳定窗口 ID，切换中英文后布局不再错乱；旧版 `editor_layout.ini` 自动迁移，快捷键名称与上下文同步支持中英文。
- **检查更新接入 GitHub Releases**：帮助/设置的「检查更新」默认请求 `qiudidia0327/GEngine` 最新 Release，解析版本、更新说明与安装包下载链接，并弹出更新对话框。

### 核心能力（4.1 起）

- **动画编辑器**：时间轴、多轨道关键帧、缓动曲线、实时预览，精灵动画数据直通运行时。
- **音效创作编辑器**：波形合成、ADSR 包络、音序器、试听与一键导出 WAV。
- **瓦片地图创作器**：图集切片、笔刷绘制、多图层、碰撞编辑、地图工程 `.getilemap` 与 Tiled `.tmx/.tsx` 导入查看。
- **实时光照系统**：方向光 / 点光源、实时阴影、环境光、曝光、HDR 辉光与夜景预设（OpenGL 与 Vulkan 回退）。
- **3D 物理引擎**：刚体、碰撞体、重力、冲量、射线检测，Lua API 可编程。
- **全能导入中心**：PNG / JPG / WebP、WAV / OGG / MP3、OBJ、glTF / GLB、Tiled TMX / TSX、TTF / OTF、GLSL、GEPAK —— 导入即转码、自动生成 `.geimport`、场景中直接可用。
- **AI 原生**：行内代码助手 `Ctrl+K`（单输入框改写代码并支持撤销）、AI 面板实时对话与 MCP 状态查看；MCP 同时支持 **STDIO 与 HTTP**，面向任意客户端（Claude / Cursor / Cline / Trae / Qoder / 豆包等）。
- **GEngine-CLI**：独立的通用命令行工具 `bin\GEngine-CLI.exe`（**不是 AI 客户端，也没有图形界面**），含 `version / help / doctor / init / template / run / test / export / lua / import / trace` 以及可选的 `mcp` 子命令组，共 13 个子命令；面向自动化脚本与 CI，双击可直接进入 `GEngine>` 交互模式。
- **线程级性能追踪 Profiler**：帧 / 线程时间线、热点调用栈、**源码文件:行号** 归因，可导出 Chrome Trace JSON。
- **自研 GUI 框架**：ECS 驱动的 retained-mode UI 框架（`ge::gui` / `GuiSystem::Get()`），实体-组件 + Layout→Input→Update→Render 阶段系统，支持锚点/Row/Column/Grid/Scroll 布局、按钮/复选框/滑块/进度条/滚动视图、焦点导航，绘制命令桥接到 `HudDrawList`，并提供 Lua `ge.gui.*` API。
- **更人性化的编辑器**：十个工作区标签、工作区切换快捷键、Workspace 菜单、重置布局确认、图标化工具栏、中文界面完善。
- **完整示例游戏**：2D 像素肉鸽《晶石地牢》PixelRogue 与 3D 第一人称射击《晶核突围》AetherBreach，全程手动操作、无自动演示。

## 技术栈与架构

- 语言/构建：C++17 + CMake（≥3.20）
- 渲染：OpenGL 3.3 Core + Vulkan 1.0（可 `--renderer auto|vulkan|opengl` 切换；无显卡驱动环境请用 OpenGL）
- 编辑器 UI：Dear ImGui（docking）+ Godot 风格深色主题
- 脚本：Lua 5.4（sol2）+ 蓝图可视化（解释执行），二者双向互通
- 物理：2D Box2D 2.4.1 + 自研 3D 物理
- 音频：miniaudio；AI：可插拔 Provider（OpenAI 兼容 / Anthropic / 本地 mock）+ MCP STDIO/HTTP 服务器
- 官网与文档：https://qiudidia0327.github.io/ （源码在 `website/`，GitHub Pages `gh-pages` 分支托管）；官方宣传片工程：`promo/`

详细设计见 `docs/` 与 `ARCHITECTURE.md`；版本变更见 `CHANGELOG.md`。

## 快速开始

### 方式一：常规工具链（推荐 VS2022 + CMake ≥ 3.20）

```powershell
# 隔离构建目录（不污染用户 build/）
cmake -B build_agent -S . -DCMAKE_BUILD_TYPE=Debug -DGE_AGENT_MODE=ON
cmake --build build_agent --config Debug --parallel 2

# 一条命令跑全部无头测试（Job Object 隔离、超时自杀）
powershell -NoProfile -ExecutionPolicy Bypass -File scripts\run_tests_isolated.ps1 -SkipBuild
```

### 方式二：仓库内便携工具链（无 VS2022 / 无管理员权限）

若系统未安装 CMake/编译器，可把便携版工具链放到仓库内 `.toolchain/`（已被 `.gitignore` 忽略，不会入库、不改系统 PATH/注册表）：

```
.toolchain/
├─ cmake/bin/cmake.exe            # 便携 CMake（PyPI cmake wheel 解包）
└─ mingw64/bin/g++.exe ...        # 便携 MinGW-w64（MSYS2 包解包）
```

`scripts/run_tests_isolated.ps1` 与 `scripts/dev_build.ps1` 会自动探测并仅在**当前进程内**注入 PATH。
布局约定详见 `docs/toolchain.md`。

### 人工查看编辑器（仅用户自行启动，AI 不得启动 GUI）

```powershell
cmake -B build -S . -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release --parallel 2
.\build\bin\GEEditor.exe
```

### Windows 安装包（Setup 向导）

```powershell
# 需要先构建 build_agent（或 -BuildDir 指定其它构建目录）
powershell -NoProfile -ExecutionPolicy Bypass -File scripts\build_installer.ps1
# 产物：dist\GEngine-Setup-4.2.0.exe（中文安装向导，含开始菜单/卸载/MCP 一键配置/可选 CLI 组件 gengine）
```

### GEngine 4.2.0 更新（2026-12-22）

- **主题切换黑块修复**：`GodotTheme::Apply()` 重置 `ImGuiStyle` 后再应用主题与缩放，重复切换主题/强调色/UI 缩放不再累加放大样式；`WindowMinSize=(1,1)` 避免高 DPI 下固定高度工具栏、状态栏被 ImGui 强行撑高形成黑色遮挡。
- **欢迎页精简**：移除主界面「创作工作台 · 快速进入」快捷入口及对应 i18n 文案，首屏更干净。
- **MCP HTTP 常驻修复**：`McpMonitor::StartHttp` 调用脚本时不再放进 kill-on-close 的 Job Object，后台 `pythonw` MCP 服务在 AI 面板启动后可长期存活并持续心跳；`ge_mcp.py` 启动/状态查询时自动清理已退出进程的过期状态快照；安装包补装 `查看MCP状态.bat`。
- **账号与官网同步**：新增 `DeveloperAccount`（Abacus 公共目录 `veestudio`）与官网 JS 镜像实现；欢迎页注册/登录/同步状态完整接入，官网导航与社区区显示当前登录账号，支持登录、注册、退出与旧账号迁移。
- **英文/布局修复**：`ui::StableWindowTitle()` 为全部 Dock 面板与弹窗提供稳定 `###id`；旧布局自动备份重建；快捷键名称、上下文与新增设置/更新文案完成中英文双语。
- **检查更新 GitHub 同步**：`UpdateChecker::DefaultFeedUrl()` 指向 GitHub Releases API，兼容 `tag_name/body/assets` 并选择安装包资产；编辑器更新弹窗展示当前/最新版本、更新说明与打开 Release 按钮。

### 4.1.0 起已有能力

- **动画编辑器**：时间轴（`.geanim` 片段）、轨道与关键帧插值、预览播放；Lua `ge.anim.*` 与 `AnimatorComponent`。
- **音效编辑器**：程序化音效合成（`SoundSynth`，振荡器/包络/噪声/滤波/延迟混响），试听与 Lua 导出。
- **光照升级**：Light V2（Directional/Point/Spot/Ambient）、多灯转发（GL）、阴影质量、`lighting.json` 热重载与 5 套预设、2D 一致性色调（`affect2D`）。
- **瓦片创作器**：瓦片集/图层画笔（`.getilemap`）、运行时渲染与 2D 物理碰撞、Tiled JSON 导入。
- **3D 物理**：`Physics3D`（球/盒/胶囊、刚体、碰撞体、角色控制器）、Lua 绑定与检查器。
- **导入增强**：glTF/GLB、图集切片、Font(.ttf/.otf)、BMP/TGA、FLAC/MP3 资源接入与 `AssetImport::Import` 统一入口。
- **AI + MCP + 行内 AI**：MCP 状态监控面板与 22 个工具（含 `ai_ask`）、代码编辑器 Ctrl+K 行内 AI、`安装/启动/停止/查看MCP状态.bat` 一键脚本。
- **性能与 Profiler**：`ge_core` 内置作用域 profiler，Profiler 面板 + Chrome Trace/摘要导出（`logs/profiler_trace.json`、`logs/profiler_summary.json`）。
- **GEngine-CLI**：`build_agent\bin\GEngine-CLI.exe`（通用命令行工具，非 AI 客户端；`version/doctor/init/template/run/test/export/lua/import/trace` + 可选 `mcp` 子命令组），见 `docs/cli.md`。
- **GUI 框架（`GUI`）**：`src/gui/` 自研 ECS 驱动 retained-mode UI 框架（`GuiSystem::Get()`），Layout/Input/Update/Render 四阶段、稀疏集 ECS、锚点与 Row/Column/Grid/Scroll 布局、按钮/复选框/滑块/进度条/滚动视图、Tab 焦点与键鼠交互、HUD 桥接与裁剪、Lua `ge.gui.*`；示例工程 `projects/GuiShowcase`，详见 `docs/gui.md`。
- **UI 人性化**：工作区标签图标、欢迎页与 1280 宽度响应式布局。

### GEngine-CLI 快速使用

`GEngine-CLI.exe` 是**命令行工具**（无图形界面，也不是 AI 客户端）；`mcp`/`trace` 只是其中可选的子命令组，与 AI 面板无关。两种打开方式：

1. **双击 `GEngine-CLI.exe`**（或开始菜单「GEngine 命令行 (CLI)」）：打印帮助并停在 `GEngine>` 提示符，直接输入命令（`version`、`doctor`、`template list`、`test cli` …），`exit` 或 `Ctrl+Z` 回车退出；`GEngine-CLI --repl` 也可强制进入该交互模式。
2. **在 PowerShell / cmd 中带参数运行**（脚本/CI 用法）：

```powershell
build_agent\bin\GEngine-CLI.exe version
build_agent\bin\GEngine-CLI.exe import <资源路径> --project <工程目录>
build_agent\bin\GEngine-CLI.exe --help
```

详细子命令见 `docs/cli.md`；各模块文档见 `docs/` 下 `gui.md`、`lighting.md`、`physics3d.md`、`asset_import.md`、`profiler.md`、`performance_baseline.md`、`ai_agent.md`、`MCP使用手册.md`、`installer.md`。

安装包只包含发布所需文件（`bin`、`assets`、`templates`、`docs`、`tools\mcp`、安装脚本、可选 Python 3.12 Embedded），暂存副本自动 `strip`；默认按当前用户安装到 `%LOCALAPPDATA%\Programs\GEngine`。安装向导的组件页可勾选/取消 **命令行工具 gengine**：勾选后安装 `bin\GEngine-CLI.exe` 与 `bin\gengine.cmd`，把 `<安装目录>\bin` 加入用户 PATH，新终端可直接运行 `gengine --version`；取消勾选则只安装编辑器与运行时，卸载时会自动清理 PATH。安装向导组件、MCP 配置、Python 兜底、静默安装/卸载与搬家说明见 `docs/installer.md`。

## 命令行开关（GEEditor / GERuntime）

| 开关 | 说明 |
|---|---|
| `--headless` | 无头模式：不建窗口、不初始化 GL/音频、不读真实键鼠 |
| `--run-tests [filter]` | 运行已注册测试并退出（退出码 0 = 全过） |
| `--smoke` | 无头自检：初始化模块 → 加载示例工程 → 跑 60 帧 → 退出 |
| `--benchmark` | 运行性能基准并输出 JSON 到 `logs/benchmark_report.json` |
| `--project <dir>` | 指定工程目录（`.geproj` 所在目录） |
| `--scene <file>` | 指定启动场景 `.gescene` |
| `--agent` | agent 模式（关闭热重载/弹窗，日志写 `logs/agent_<pid>.log`） |
| `--frames <n>` | 运行帧数上限（无头/离屏模式用） |
| `--offscreen [WxH]` | 零窗口离屏模式：创建**隐藏窗口** + 真实 GPU 渲染（默认 `1280x720`，隐含 `--no-editor`、固定 `1/60` 步进、默认 60 帧）；不会弹出任何可见窗口或任务栏图标 |
| `--capture-dir <dir>` | 每 N 帧把渲染结果（swapchain 回读）写成 `frame_%05d.png` 到该目录（Vulkan / OpenGL 均支持） |
| `--capture-every <n>` | 抓帧间隔（帧数，默认 1） |
| `--capture-start <n>` | 从第几帧开始抓（默认 0） |
| `--profile <n>` | 每 n 帧向日志输出一行 `[FRAME PROFILE]`（avg/update/render/present/max 毫秒与 fps，用于性能剖析） |

### 自带示例工程（`templates/`）

| 工程 | 启动脚本 | 说明 |
|---|---|---|
| `templates/fps_target` | `PlayNeonRange.cmd` | Neon Range：3D FPS 打靶小游戏 |
| `templates/neon_breaker` | `PlayNeonBreaker.cmd` | Neon Breaker：3D 霓虹打砖块（Vulkan 渲染 + Lua 玩法/HUD/自动驾驶演示/音效） |
| `templates/2d_platformer` | — | 2D 平台跳跃示例（Box2D 物理 + 精灵） |
| `templates/zombie_rogue` | `PlayDeadGrid.cmd` | Dead Grid：2D 僵尸肉鸽（波次/宝石升级九选一/空间哈希兽群挤压；`GE_ZOMBIE_COUNT=<n>` 可拉起上千僵尸压测，`GE_ZOMBIE_PROFILE=1` 输出子阶段计时） |

> 编辑器里的 Play（F5 / 工具栏▶）与 Godot 一样**在独立窗口里运行游戏**：编辑器会启动同目录的
> `GERuntime.exe --no-agent --project <当前工程> --scene <当前场景>`，Stop（F6）或直接关掉游戏窗口即结束；
> 找不到 `GERuntime.exe` 时回退为编辑器内模拟（`GE_EMBED_PLAY=1` 可强制使用旧行为，供自动化测试用）。

## 测试与验证（唯一允许的自动化入口）

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File scripts\run_tests_isolated.ps1
```

- 构建目录固定 `build_agent/`；
- Job Object 限额（1GB 内存 / 120s CPU / KILL_ON_JOB_CLOSE），整体 180s 超时；
- 日志写入 `logs/test_agent.log`，失败返回非零退出码。

僵尸同屏压力基准（Dead Grid，隐藏窗口离屏 OpenGL，空闲优先级 + Job Object 隔离，不影响正常用机）：

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File scripts\zombie_stress.ps1 -Report docs\horde_stress_report.md
```

结果表见 `docs/horde_stress_report.md`，说明见 `docs/performance_baseline.md`。

## 工程结构

见 `ARCHITECTURE.md` 与方案第 3 节。

## 许可证

第三方依赖许可证见 `third_party/README.md`。本项目源码采用 MIT 许可证。

- 作者/维护：VeeStudio（GEngine 引擎本体与编辑器）
- 联系邮箱：qiudidia@qq.com
