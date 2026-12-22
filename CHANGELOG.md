# CHANGELOG

本项目遵循语义化版本（`v0.1.0` 起），提交遵循 Conventional Commits（`type(scope): 描述`）。

## [4.2.0] - 2026-12-22（主题切换黑块 / 欢迎页精简 / MCP 常驻 / 账号同步 / 英文布局 / GitHub 更新检查）

### Fixed
- **编辑器设置切换主题出现黑色遮挡且越点越大**：`GodotTheme::Apply()` 之前每次调用都在上一次的 `ImGuiStyle` 上再次 `ScaleAllSizes(uiScale)`；在高 DPI（如 150%）下反复切换主题会把 `WindowMinSize` 等未重置字段指数级放大，ImGui 随即把 44px 工具栏/24px 状态栏强行撑高成巨大深色遮挡层。现在每次 `Apply()` 先重置为 `ImGuiStyle()` 默认样式并将 `WindowMinSize` 固定为最小正值 `(1,1)`，再设置主题度量并缩放一次，重复切换完全幂等；新增 `TestEditor` 回归断言。
- **欢迎页「创作工作台 · 快速进入」入口移除**：删除四列快捷入口、`QuickWorkspaceCard` 辅助函数与相关中英文 i18n 文案，欢迎页恢复「新建工程 / 打开示例工程 / 打开目录 / 最近工程」简洁布局。
- **AI 面板启动 HTTP MCP 后后台服务立即消失**：`McpMonitor::StartHttp()` 通过 `RunProcessHidden` 启动 PowerShell 辅助脚本时，子进程 `pythonw` 继承 kill-on-close Job Object，脚本返回后整个 Job 关闭把 MCP 服务一起杀掉（表现为日志刚写 `starting` 与一次 `/health` 就再无心跳）。新增 `RunProcessHidden(..., containInJob=false)` 选项供启动常驻后台服务的脚本使用，MCP HTTP 启动后可持续运行并保持 5 秒心跳。
- **MCP 过期状态快照残留**：`ge_mcp.py` 在 stdio/HTTP 启动与 `--status` 时清理 PID 已不存在的 `logs/mcp_status/*.json`，`--status` 同时结合 PID 存活判断状态，AI 面板不再长期显示已退出服务的红色「过期」记录。
- **安装包补齐 `查看MCP状态.bat`**：`installer/GEngine.iss` 的 mcp 组件补入该脚本（此前已暂存但未安装）。
- **主界面注册账号不与官网同步、无登录态**：新增 `src/editor/welcome/DeveloperAccount.*`，引擎与官网共用 Abacus 公共目录 `veestudio` 保存账号（`g4u_<hash>` 存在标记、元数据与 UTF-16 分块），两端使用一致的邮箱归一化、FNV-1a 哈希、`VEE-GE4-xxxx` 通行证与资料编解码；欢迎页重做注册/登录双标签、同步状态与退出登录，旧本地账号可一键同步。用户现有账号 `kali` 已发布并验证官网登录成功。
- **切换英文后界面布局乱套**：新增 `ui::StableWindowTitle()`，全部 Dock 面板与弹窗使用不随语言变化的 `###stable_id` 窗口标识；`EditorShell` 启动时自动迁移旧 `editor_layout.ini`（备份为 `.legacy.bak`）并按默认布局重建；快捷键名称与上下文补齐中英文翻译。
- **检查更新接入 GitHub Releases**：`UpdateChecker::DefaultFeedUrl()` 指向 `https://api.github.com/repos/qiudidia0327/GEngine/releases/latest`，解析 `tag_name` / `body` / `assets` 并优先选择 Setup 安装包下载地址；编辑器设置页检查更新失败不再静默，发现新版本弹出对话框展示版本、更新说明与打开 Release 按钮。

### Added
- `assets/i18n/zh-CN.json`、`en-US.json` 扩至 953 键（快捷键 28 项 + 上下文 5 项、更新对话框、账号注册/登录/同步文案），中英文键集合保持一致；`website/README.md` 更新为共享账号目录说明。

### Changed
- **编辑器界面重排（解决“太乱”）**：工具栏容器改为低对比面板底 + 细分隔线，工具按钮/暂停/停止改为平铺风格，工作区标签改用无边框 `TabButton`；默认 Dock 比例调整（左侧 19–20%、右侧 24%，窄屏/高 DPI 下右侧 26% 保证检查器可读，底部输出面板由 24% 压到 19%，左列上下 58/42），并在引擎根 `user_settings.json` 记录 `layout_version=2`，旧布局/旧语言 INI 首次启动自动备份为 `.legacy.bak` 并重建一次。
- **主界面精简**：欢迎页最大内容宽度 1120px，顶部收敛为单行紧凑栏（Logo + 字标 + 版本胶囊 + 账号胶囊），移除右侧装饰圆环与重复副标题，主操作卡 104px、特性卡 78px，最近工程保持紧凑列表。
- **切换过渡动画**：工作区标签增加 22/s 指数平滑滑动高亮胶囊 + 底部强调短线，工作区内容切换叠加 170ms 淡出遮罩与顶部扫光；主题切换对整屏做 220ms 基色淡出；欢迎页「主页 ↔ 新建工程」180ms 淡入淡出；按钮/卡片/列表行悬停、开关拨钮均为平滑过渡，并遵守 `GE_REDUCED_MOTION`（直接跳到终态）。
- **主题度量收敛与场景画布降噪**：窗口纵向内边距 10→8、FramePaddingY 5→4、ItemSpacingY 6→5、Dock 分隔条 3→4、边框透明度收敛；场景画布由密实网格改为暗色点阵 + 淡主网格线 + 细坐标轴，HUD 胶囊改为更轻的圆角与透明度。
- 版本号统一升至 **4.2.0**：`src/core/Version.h`、`CMakeLists.txt`、`cmake/modules/module_cli.cmake`、`src/cli/CliCore.cpp`、`src/profiler/Profiler.*`、`installer/GEngine.iss`、`installer/LICENSE.txt`、`scripts/build_installer.ps1`、全部模板/示例工程 `project.geproj`、README、CHANGELOG 之外的文档与官网版本标注同步更新；历史 CHANGELOG 条目保留。

### Tests
- 全量引擎单元测试 **293/293 PASS**（新增账号哈希/通行证/资料分块往返与 GitHub Release JSON 解析断言，保留 `editor.godot_theme_palette_and_style` 回归），`scripts\run_tests_isolated.ps1 -SkipBuild -Mode smoke` 通过（60 帧）。
- 构建 `BUILD_EXIT=0`：`GEEditor.exe` / `GERuntime.exe` / `GEngine-CLI.exe` 均输出 `4.2.0`。
- 安装包 `dist\GEngine-Setup-4.2.0.exe`（约 18.1 MB，SHA-256 以 GitHub Release `v4.2.0` 资产页为准）；静默安装含 `core,cli,examples,mcp,python` 退出码 0，安装目录 `bin\GEngine-CLI.exe version` 输出 `4.2.0`，`gengine.cmd` 与 `查看MCP状态.bat` 均存在。
- MCP HTTP 常驻实测：使用 `RunProcessHidden(..., containInJob=false)` 调用 `start_mcp_http.ps1`，脚本返回 7 秒后 `/health` 仍返回 200 且心跳持续更新；`-Stop` 可正常停止并清理状态文件。
- 截图验证（`build_agent\_shots\welcome_420`、`settings_420_dpi15`、`settings_420_light`、`en_fix_editor`、`en_fix_welcome`、`en_fix_settings`、`zh_after_en_layout`）：欢迎页无「快速进入」入口；150% 缩放深浅主题设置窗口布局正常；英文欢迎页显示 `Signed in · kali`，英文编辑器 Dock 布局正常、设置快捷键表全英文，中英文来回切换后布局保持一致。
- UI 重排验收截图（`build_agent\_shots\ui_welcome`、`ui_final_1440`、`ui_final_720`、`ui_final_scale15`、`ui_en_editor`、`ui_en_welcome`、`ui_light_editor`、`ui_light_settings`）：中英文主界面与编辑器在 1440×960 / 1280×720 / 150% 缩放下布局稳定无溢出；切换主题与布局迁移后无黑块。
- 实时验证：C++ `PublishDeveloperAccount/FetchDeveloperAccount` 发布并读回 `kali`（`VEE-GE4-5714`、roleIndex=2），官网 JS 使用同账号登录成功显示 `已登录 · kali`；`UpdateChecker::CheckForUpdates(DefaultFeedUrl(), "4.2.0")` 真实请求 GitHub API 返回 `UpToDate`、latest=`v4.2.0` 及安装包 URL。

## [4.1.0] - 2026-12-21（引擎本体与编辑器大版本：动画/音效/光照/瓦片/3D 物理/导入/AI+MCP/Profiler/CLI）

### Added
- **动画编辑器**（`src/animation/*`、`src/editor/anim_editor/*`、`src/components/AnimatorComponent.*`）：时间轴、轨道/关键帧插值（`.geanim`）、播放预览，`AnimationClip` 资源与 `AnimatorComponent`，Lua `ge.anim.*`（play/stop/pause/resume/set_time/time/duration/is_playing/add_clip/current_clip/clip_count），编辑器 Workspace 入口。
- **音效编辑器**（`src/audio/SoundSynth.*`、`src/editor/audio_editor/*`）：程序化音效合成（振荡器/包络/噪声/滤波/延迟混响），试听与导出，i18n 54 键。
- **光照升级**（`src/components/LightComponent.*`、`src/render/LightingSettings.*`、`src/editor/lighting/*`）：Light V2（Directional/Point/Spot、强度/颜色/阴影/范围）、环境光/曝光/阴影质量（FBO 512/1024/2048）、`<project>/lighting.json` mtime 热重载与 Day/Sunset/Night/Studio/Default 预设、2D 一致性色调 `Compute2DTint`（`affect2D`，clamp 0.65–1.6，默认 1.0）、`DrawLightingOverlay` 顶层光照面板。
- **瓦片创作器**（`src/tilemap/*`、`src/editor/tilemap_editor/*`、`src/components/TileMapComponent.*`）：瓦片集/图层编辑（`.getilemap`，Workspace 9）、运行时渲染、增量 2D 物理碰撞（静态盒 fixture + 射线命中）、Tiled JSON 导入（`TileMapData::ImportTiled`），演示工程资源 `projects/MyGame/assets/maps/demo.getilemap` 与 `tileset_demo.png`。
- **3D 物理**（`src/physics/Physics3D.*`、`src/components/{RigidBody3D,Collider3D,CharacterController3D}Component.*`、`src/editor/physics3d/*`）：球/盒/胶囊、刚体与静态碰撞、角色控制器、Lua 绑定与检查器，文档 `docs/physics3d.md`。
- **导入增强**（`src/import/*`、`src/build/AssetImport.*`、`src/resource/*`）：glTF/GLB、图集切片（AtlasSlice）、Font(.ttf/.otf)、BMP/TGA、FLAC/MP3 资源支持；统一入口 `AssetImport::Import(sourcePath, projectRoot, options)` + `ImportReport.importedTo`，文档 `docs/asset_import.md`。
- **AI + MCP + 行内 AI**：MCP 状态监控（`McpMonitor`、`logs/mcp_status/<pid>.json`、`--status [--json]`、`ge_mcp.py --project/--client/--stop-http`）、AI 面板 MCP 区块、`ai_ask` 工具（工具总数 22）、代码编辑器 Ctrl+K 行内 AI（`InlineAi`）、`scripts/install_mcp.ps1`（-Client auto|doubao|claude|cursor|windsurf|qoder|trae|workbuddy|vscode|claude-code|all、-DryRun、-ListClients、-SmokeTest）、`scripts/start_mcp_http.ps1`（-Status/-Stop）、仓库根 `安装MCP.bat`/`启动MCP服务.bat`/`停止MCP服务.bat`/`查看MCP状态.bat`，文档 `docs/MCP使用手册.md`、`docs/ai_agent.md`。
- **性能与 Profiler**（`src/profiler/*`、`src/editor/panels/ProfilerPanel.*`）：`ge_core` 内置作用域 profiler（禁用 15ns/启用 206ns 每作用域微基准）、Lua 钩子统计、Profiler 面板、Chrome Trace（`logs/profiler_trace.json`）与摘要（`logs/profiler_summary.json`）导出、环境变量 `GE_PROFILE/GE_PROFILE_TRACE/GE_PROFILE_FRAMES`；SpriteBatchRenderer 平移快速路径与 reserve 8192；文档 `docs/profiler.md`、`docs/performance_baseline.md`。
- **GEngine-CLI**（`src/cli/*`、`cmake/modules/module_cli.cmake`，产物 `bin\GEngine-CLI.exe`）：13 个子命令（含 version/build/run/test/import/export 等），`import` 走 `AssetImport::Import`，`version` 读取 `kEngineVersion`，文档 `docs/cli.md`。
- **UI 人性化**：欢迎页与 1280 宽度响应式布局、面板/主题与 i18n 扩充（zh/en 各 900+ 键）。
- **Fusion 风格 UI 重做**：参考 `fusion-engine` 的深蓝舰队色板（#080c14 底色 / #0d1420 面板 / #39d3ff 青色强调 / #8b7bff 紫罗兰），欢迎页新增菱形徽标、深色玻璃卡片、四列「创作工作台 · 快速进入」（事件表/动画/音效/地图）；工具栏、面板、状态栏、按钮、标签与排行榜式控件全量换肤；`ui_style_version=2` 自动迁移旧玫瑰色 `e05a6a` 到新青色主题。
- **引擎内置开发者注册 / VeeStudio 通行证**：欢迎页右上角「开发者注册」按钮与「帮助 → 开发者注册」菜单打开注册弹窗（称呼、邮箱、身份、创作方向），本地生成并保存 `VEE-GE4-XXXX` 开发者通行证到 `developer_profile.json`。
- **可选 CLI 组件（`gengine` 命令）**：安装包新增 `cli` 可选组件，安装 `GEngine-CLI.exe` + `gengine.cmd` 并将 `<安装目录>\bin` 加入当前用户 PATH（卸载时自动清理并广播环境变量变更）；自定义安装可取消 CLI，新终端直接执行 `gengine --version`。
- **安装包 `dist\GEngine-Setup-4.1.0.exe`**：由 `scripts\build_installer.ps1 -Version 4.1.0` 生成（Inno Setup 6.7.4 / LZMA2 max），含 GEEditor/GERuntime、可选 GEngine-CLI、模板、文档与 MCP 工具/脚本。

### Changed
- 版本号统一升至 **4.1.0**：`src/core/Version.h`、`CMakeLists.txt`、`installer/GEngine.iss`、`installer/LICENSE.txt`、`scripts/build_installer.ps1`、全部模板 `project.geproj` 与生成脚本、`docs/installer.md`、`docs/MCP使用手册.md`、`docs/cli.md`、`tools/mcp/README.md`、`TestVulkan.cpp`、`TestMcpProtocol.cpp`；历史 CHANGELOG 与 dist 旧安装包保留。

### Fixed
- **地图图标缺失**：`DrawIcon(Icon::Grid)` 的内层循环变量 `col` 遮蔽了颜色参数 `ImU32 col`，导致网格/地图图标以接近黑色的颜色绘制；已重命名循环变量并新增清晰的折叠地图+定位针 `Icon::Map`，用于工作区标签、欢迎页快速入口和标题。
- **ResourceManager Shutdown 后的悬空句柄崩溃（UAF）**：`Clear()/Shutdown()` 原本无条件释放缓存资源，外部仍持有 `ResourceHandle` 时再次析构会在 `Release()` 中访问已释放内存；新增 orphan 池延迟到最后一次 `Reset()` 再释放，修复 `import4` 等测试在退出时 0xC0000005 崩溃，并新增 `import4.handle_survives_resource_manager_shutdown` 回归测试。
- 光照 2D 色调 `kMinTint` 调为 0.65（极暗环境光下不压黑精灵），`TestLighting.cpp` 亮白上限断言修正为 1.6；`TestUpgrade018.cpp` 版本断言改为 4.1。
- **GEngine-CLI 双击打不开/一闪而过**：`src/cli/main.cpp` 改为独占新控制台（双击或开始菜单快捷方式）且无参数时打印帮助并进入 `GEngine>` 交互模式（`exit`/`quit`/EOF 退出，支持 `cls`/`cd`、双引号参数）；同时修正 Windows 命令行重解析后 `argc` 多算 1 的问题；新增 `--repl`/`-i` 强制交互。帮助文本按「工程与构建 / 性能诊断 / AI·MCP（可选子命令组）」分组，并明确 CLI 是通用命令行工具、不是 AI 客户端；安装包开始菜单新增「GEngine 命令行 (CLI)」快捷方式；同步更新 README 与 `docs/cli.md`。

### Tests
- 全量引擎单元测试 **276/276 PASS**（约 31s；v2.8.1 基线 175/175）：新增 animation 7、sfx 11、physics3d 15、import4 11、tilemap 11、lighting 11、profiler 10、ai 16、mcp 2、cli 14、beginner/主题/开发者通行证等；日志 `logs\test_agent.log`。
- CLI 交互验证：在资源管理器/开始菜单方式启动（`cmd /c start` 与 `explorer.exe` 各一次）窗口保持存活（标题为 exe 路径）；`--repl` 管道输入 `version` / `help trace` / `exit` 正常输出并退出码 0；PowerShell 中无参数仍输出帮助并退出码 0。
- 构建 `BUILD_EXIT=0`：GEEditor.exe / GERuntime.exe / GEngine-CLI.exe 均输出 `4.1.0`。
- 各模块截图证据见 `build_agent\_shots\`（anim、audio2、tilemap、lighting_final_ws2、profiler、ai、inline 等）。

### Known Issues
- 光照 2D 一致性色调（`Compute2DTint`）已实现并有单测，但尚未接入 `SpriteBatchRenderer` 的 2D 渲染路径；Vulkan 渲染器未接 ambient/exposure；Point/Spot 阴影仅有字段。
- 3D 光照 GL 多灯转发可用；Vulkan 仅最小安全同步。
- 动画编辑器关键帧拖动不走 Undo、预览不落盘；瓦片编辑器画布为色块 + gid 编号、Tiled 不支持压缩 base64 与独立 .tsx 地图；瓦片碰撞为 sentinel fixture（阻挡+Raycast 命中但不触发 Collider2D 回调）。
- 3D 物理：标量惯量、O(n²) 宽相、胶囊近似、无台阶攀爬；MP3/FLAC 仅识别与坏文件报错，未用真实样本实测。
- `GEngine-CLI export` 未跑真实重型打包；Golden UI 基线与 PixelRogue/AetherBreach OpenGL 全量回归未在 4.1.0 下重录/重跑；2D 一致性色调尚未接入 SpriteBatchRenderer。
- 文档缺口：tilemap / animation / audio 编辑器暂无独立文档（功能点见本条目与代码注释）。

## [Unreleased] - 2026-12-21（v2.8.1 Lua 5.4 兼容 / UTF-8 BOM / 场景感知 MCP lua_eval / 新安装包）

### Added
- **MCP `lua_eval` 支持场景上下文与确定性帧推进**：`GEEditor --run-lua` 新增 `--with-scene` 与 `--lua-frames <n>`；MCP `lua_eval` 新增可选参数 `load_scene`、`frames`（`frames>0` 隐含 `load_scene`，范围 0–36000）。启用后先执行 1 个 1/60s 无头帧，让 `SceneModule` 加载工程起始场景并由 `ScriptModule` 把场景挂到 `LuaVM`（`ge.get_root()`、`ge.find_node()`、`ge.spawn_prefab()` 与节点挂载脚本均可用），随后执行脚本并推进 N 帧，让计时器/节点脚本/物理继续运行。无需在游戏脚本里额外埋 QA 钩子即可从 MCP 检查与驱动真实场景。同步更新 `docs/MCP使用手册.md`、`tools/mcp/README.md`。
- **Lua 5.1/5.3 常见 API 兼容层**：`LuaVM::Initialize` 在 Lua 5.4 中补齐 `math.atan2`、`math.pow`、`math.log10`、`math.ldexp`、`math.mod`、`math.cosh`、`math.sinh`、`math.tanh` 与全局 `unpack` 别名；`os.execute/os.exit/os.getenv` 等沙箱移除保持不变。`docs/lua_api.md` 生成器加入兼容说明并重新生成文档。
- **新安装包 `dist\GEngine-Setup-2.8.1.exe`**：由 `scripts\build_installer.ps1 -Version 2.8.1` 生成，Inno Setup 6.7.4 / LZMA2 max，含更新后的 GEEditor/GERuntime、模板、文档与 MCP 工具，版本号统一升至 2.8.1。

### Fixed
- **UTF-8 BOM 导致 Lua 脚本编译失败**：`LuaVM::RunString`（含 `RunFile`）与编辑器语法检查 `LuaVM::CheckSyntax` 统一剥离 UTF-8 BOM，修复 Windows 编辑器/PowerShell `Set-Content -Encoding UTF8` 保存的 `.gelua` 报 `unexpected symbol near '<\239>'` 的问题。
- **版本号统一为 2.8.1**：`src/core/Version.h`、`CMakeLists.txt`、全部模板 `project.geproj` 与两个模板生成脚本、`installer/GEngine.iss`、`scripts/build_installer.ps1`、`installer/LICENSE.txt`、README/安装与 MCP 文档以及 `TestVulkan.cpp`/`TestMcpProtocol.cpp` 的版本断言同步更新（历史 CHANGELOG 条目保持原样）。

### Tests
- 全量引擎单元测试 **175/175 PASS**（新增 `lua.math_54_compat_shims`、`lua.utf8_bom_is_tolerated` 与 `TestCommandLine` 的 `--with-scene/--lua-frames` 解析断言）；Golden UI 隐藏窗口冒烟 **6/6 PASS**。
- 场景感知 MCP 实测：`lua_eval(code=..., load_scene=true, frames=3)` 在 AetherBreach 上返回 `ok=true, ran=true, load_scene=true, frames=3`，输出 `MCP root=true nodes=79`；CLI `--with-scene` 探针加载 79 节点场景、找到 `Player`、`ge.spawn_prefab` 生成无人机后节点数 84；`--lua-frames 12` 在 PixelRogue 上按 1/60s 推进并触发 4 次 0.05s 计时器；带 BOM 的脚本输出 `BOM_OK 0.785 unpack=3` 且 `GE_LUA_RESULT ok=1`。
- 游戏回归：AetherBreach 真实场景功能测试 **74/74 PASS**；PixelRogue 与 AetherBreach 在 OpenGL 离屏模式 45 帧退出码均为 0。
- 新安装包实测（2026-12-21）：静默安装退出码 0，安装后 126 个文件（暂存 123 + `unins000.exe` + `unins000.dat` + `.mcp.json`）；`bin\GEEditor.exe --version` 与 `bin\GERuntime.exe --version` 均输出 `GEngine v2.8.1 - 游戏引擎，难点消失`；`HKCU\Software\GEngine` 的 `Version=2.8.1`；桌面 `GEngine MCP 一键启动.lnk` 指向 `<安装目录>\启动MCP服务.bat`、开始菜单 6 项正常；安装目录跑 `--headless --run-tests templates` **4/4 PASS**；安装目录探针 `--with-scene` 加载 `templates\fps_target` 得 `root=true nodes=91`、BOM/atan2/unpack 全部正常；`scripts\install_mcp.ps1 -SmokeTest -Force` 退出码 0；静默卸载退出码 0，安装目录、桌面/开始菜单快捷方式、`HKCU\Software\GEngine` 与卸载注册项全部清理。

## [Unreleased] - 2026-12-20（3D 完整游戏《晶核突围》/ 第一人称竞技场生存射击）

### Added
- **完整 3D 第一人称竞技场生存射击工程《晶核突围 / Aether Breach》**（`projects/AetherBreach`）：纯 Lua 脚本 + `.gescene` 主场景（70 个顶层节点）+ 8 个 `.geprefab` 预制体（玩家/敌方弹丸、无人机、炮台、重装守卫、BOSS、治疗/超能拾取物），场景与预制体由 `tools/gen_scene.js` 生成。30×30 霓虹蓝紫竞技场、4 角柱、晶核祭坛、1 方向光 + 4 点光源、第一人称 Camera3D 与枪械挂点。8 个状态：标题主菜单/操作说明/战斗/暂停/波次补给三选一/失败/胜利；普通与困难难度；五波敌潮（无人机自爆、浮游炮台追踪弹、重装守卫近战、最终 BOSS 棱镜巨像三阶段环形弹幕/瞄准齐射/75%-50%-25% 血量召唤增援）；4 种补给升级随机三选一；治疗/超能拾取；HUD（血条/冲刺条/波次/得分/击杀/命中率/BOSS 阶段血条/横幅/准星/飘字/受击红边）；暂停面板、失败与胜利结算（再来一局/返回主菜单/`R` 快速重开）；8 个 WAV 音效。全部手动瞄准、手动射击、手动走位与冲刺，**无自动瞄准、自动开火或自动演示**。提供 `projects/AetherBreach/README.md`。

### Tests
- 3D 真实场景 headless 功能测试（`AB_AUTOTEST=flow` 虚拟键鼠驱动真实 `OnUpdate`）：**74 PASS / 0 FAIL**（标题菜单/帮助/难度/音效；移动/鼠标视角/冲刺无敌与冷却；手动射击击杀/松开不自动开火/弹丸清理/拾取/敌弹伤害；四波清场升级三选一及效果；BOSS 弹幕与两阶段召唤/胜利；暂停/失败/胜利全部按钮与 `R` 重开；最佳战绩保留），日志 `projects/AetherBreach/build_verify/autotest_flow.log`。
- 3D 模拟玩家全流程通关（`AB_AUTOTEST=bot` / `bot_hard`，仅通过虚拟键鼠输入操作，游戏内无自动逻辑）：普通难度 22.1s / 1328 帧 / 37 杀 / 9360 分 / HP 125；困难难度 29.9s / 1797 帧 / 46 杀 / 14380 分 / HP 100，均到达 `victory`；日志 `build_verify/autotest_bot_normal.log`、`autotest_bot_hard.log`。
- OpenGL 离屏截图（1280×720）逐张核对主菜单、操作说明、战斗、BOSS 战、补给三选一、暂停、失败结算、胜利结算（`projects/AetherBreach/build_verify/<state>/frame_00030.png`）。
- MCP `export_game` 导出 `projects/AetherBreach/dist/晶核突围/AetherBreach.exe + AetherBreach.gepak`（23 文件、22 压缩、170,824 字节、`runtime_verified=true`）；导出包不传 `--renderer` 默认 OpenGL 离屏 60 帧退出码 **0**，真实主菜单截图 `build_verify/exported_title/frame_00030.png` 正常。

### Notes
- 3D 脚本开发中发现 Lua 5.4 不提供 `math.atan2`（改用 `math.atan(y, x)`）以及局部函数前向引用为 nil 全局的问题，均已修正；MCP `lua_eval` 不加载场景，3D 逻辑测试改用真实场景 headless 运行。引擎源码无需新增修改，全量单测保持 173/173 PASS。

## [Unreleased] - 2026-12-20（像素肉鸽《晶石地牢》/ HUD 混合 alpha 与像素最近邻修复）

### Added
- **完整像素风肉鸽工程《晶石地牢 / PixelCrypt》**（`projects/PixelRogue`）：256×32 像素图集（纯 Node 生成）、8 个 WAV 音效、8 个界面状态（主菜单/操作说明/三职业选择/战斗/暂停/升级三选一/失败/胜利）；铁甲骑士、暗影游侠、星辉法师三职业（法师法球自带爆炸与冰冻减速），普通/困难难度；五层 6~9 房程序地牢、四类敌人、宝箱房、14 种可叠加升级、深渊领主 BOSS（冲撞/召唤/环形弹幕）、出口传送门、HUD/小地图/BOSS 血条/最佳战绩。全部手动瞄准与射击，无自动演示/自动瞄准/自动开火。提供 `projects/PixelRogue/README.md`。

### Fixed
- **HUD 半透明矩形污染 framebuffer alpha**：`SpriteBatchRenderer` 仅调用 `glBlendFunc`，半透明 `ge.draw_rect` 把目标 alpha 压低导致离屏截图整片发灰。GL2 结构动态加载 `glBlendFuncSeparate`（无扩展回退 `glBlendFunc`），`EnsureBlend`/`Begin`/`BeginHud` 对普通与加性混合分别设置 RGB/A 通道；同步在 `docs/lua_api.md` 说明。
- **像素贴图被双线性过滤模糊**：`TextureData` 新增 `nearestFilter`（`Resource.h`，`CopyDataFrom` 复制），`ResourceLoaders.cpp` 对路径含 `pixel_` / `.pixel.` 的贴图自动开启；`SpriteBatchRenderer::EnsureTexture`（新建与热重载）按标记设置 `GL_NEAREST`/`GL_LINEAR`。`docs/lua_api.md` 补充像素贴图命名约定。
- **《晶石地牢》平衡修正**：星辉法师生命 8→9，并自带法球冰冻减速（`slowPower=1`），解决原版本在最终 BOSS 前容错过低的问题。

### Tests
- 新增 `tests/unit/TestResource.cpp: resource.pixel_art_nearest_filter`（`pixel_` 命名命中最近邻、普通贴图保持线性、`CopyDataFrom` 保留标记）。全量 `MCP run_tests` **173/173 PASS**。
- 《晶石地牢》使用 OpenGL 离屏截图逐张核对八个界面；MCP `lua_eval` 功能测试通过（菜单/暂停/重开/房门/宝箱/升级/下层/BOSS/传送门/胜利/失败/站桩无自动开火）；三职业走位模拟全流程均通关（骑士普通 5639/99杀/94s，游侠普通 5173/91杀/99s，法师普通 4238/73杀/88s，骑士困难 7034/105杀/110s）。
- MCP `export_game` 导出 `projects/PixelRogue/dist/晶石地牢/PixelRogue.exe + PixelRogue.gepak`（12 文件、10 压缩、141,053 字节、`runtime_verified=true`）；导出包默认 OpenGL 离屏 60 帧退出码 0，真实主菜单截图 `projects/PixelRogue/build_verify/exported_title/frame_00030.png` 正常。

## [Unreleased] - 2026-12-20（霓虹守卫 2D 游戏 / 运行时 OpenGL 默认 / 5 项引擎缺陷修复）

### Added
- **完整 2D 示例工程《霓虹守卫》**（`projects/NeonGuardian`）：主菜单、操作说明、普通/困难难度、10 波 + 无尽生存战斗、四类敌人、敌方子弹、恢复晶体、HUD、暂停/失败/胜利结算、重开/返回主菜单、8 个程序化 WAV 音效；全部手工操作，无自动瞄准/自动开火/自动演示。提供 `README.md` 操作与验证说明。

### Fixed
- **2D 正交相机仍渲染 3D 天空**：`SceneRenderer::RenderScene` 无条件绘制 sky，导致正交相机 `clearColor` 失效；新增 `SceneRenderer::IsOrthographicProjection`（按投影矩阵 `m[15]` 判定），OpenGL / Vulkan 两条后端在正交投影时跳过 sky。`TestRender3D` 新增 `render3d.orthographic_projection_detection`。
- **Lua `OnRender` 立即模式绘制延迟一帧**：`SceneModule` 原先在 `ScriptModule::OnRender` 之前 flush 绘制列表；新增 `SceneModule::SetPreRenderHook`，`ScriptModule` 在场景渲染后、flush 前执行 Lua 渲染，并调整菜单/战斗 UI 为绘制与输入判定分离。
- **中文路径 `.gepak` 写入失败**：`PakArchive` 全部 `ofstream/ifstream` 改用 `fs::ToNativePath`（`u8path`），`TestBuild` 增加中文目录/包名 `.gepak` 读写解包用例。
- **导出运行时中文命令行崩溃 / 默认 headless**：`main_runtime.cpp` 通过平台层 `ge::platform::ConvertCommandLineToUtf8`（`GetCommandLineW` + `CommandLineToArgvW`）转 UTF-8，且仅在显式 `--agent` 时启用 agent 模式；保持 `src/platform` 之外零 Windows API 泄漏（`packaging.i18n_languages_and_platform_isolation`）。
- **独立运行时默认 OpenGL**：`main_runtime.cpp` 未显式传 `--renderer` 时强制 `opengl`，避免无 Vulkan 显卡驱动的机器双击导出包崩溃；显式 `--renderer vulkan/auto` 保留。
- **Vulkan 2D 渲染器退出双重销毁**：`SpriteBatchRenderer::Shutdown` 不再重复调用 `vksprite::Shutdown`（`Destroy` 内部已调用），并在 Vulkan `State::Shutdown` 清空 `additivePipeline`，修复窗口退出 `0xC0000409`。

### Tests
- 修复后全量单元测试 **172/172 PASS**（含平台隔离测试），MCP `run_smoke` PASS；MCP `export_game` 重新导出 13 文件 / `NeonGuardian.gepak` 123,506 字节，导出 exe 在默认 OpenGL 下离屏 90 帧退出码 **0**，截图 `build_verify/exported4/frame_00060.png` 显示主菜单正常；开发版 `GERuntime` 默认 OpenGL 退出码 0。

## [Unreleased] - 2026-12-20（v2.8.0 版本号 / MCP 自定位与一键安装 / 豆包工作 HTTP 连接器 / Windows 安装包）

### Added
- **安装包桌面“GEngine MCP 一键启动”快捷方式（按 MCP 组件条件显示）**：`installer\GEngine.iss` 的 `[Tasks]` 新增 `desktopmcpicon`（`Description: 在桌面创建“GEngine MCP 一键启动”快捷方式`，`Components: mcp`，默认勾选），`[Icons]` 新增 `{userdesktop}\GEngine MCP 一键启动`（Target=`{app}\启动MCP服务.bat`，WorkingDir=`{app}`，Icon=`{app}\bin\GEEditor.exe`）；仅当组件页勾选 `MCP AI 开发支持` 时在附加任务页显示，取消勾选 MCP 组件时隐藏且即使命令行传入该任务也不会创建；卸载时由 Inno Setup 自动删除。同步更新 `docs\installer.md` 与 `docs\MCP使用手册.md`。
- **Windows 安装包（GEngine Setup 2.8.0，Inno Setup 6.7.4）**：新增 `scripts\build_installer.ps1`、`installer\GEngine.iss`、`installer\ChineseSimplified.isl`（官方简体中文语言文件）、`installer\LICENSE.txt`（MIT + 第三方组件 + 安装说明）与 `docs\installer.md`，可重复构建单文件中文安装向导 `dist\GEngine-Setup-2.8.0.exe`（约 16 MB，LZMA2/max）。向导页：欢迎 → 许可/说明 → 安装目录（默认 `%LOCALAPPDATA%\Programs\GEngine`，按当前用户安装免 UAC）→ 组件勾选（`core` 编辑器与运行时必需、`examples` 示例模板与文档、`mcp` MCP 支持、`python` 捆绑 Python 3.12 Embedded 约 25 MB）→ 附加任务（开始菜单、桌面快捷方式、安装时自动配置 stdio MCP 写入 `.mcp.json`）→ 进度 → 完成页（默认勾选立即启动 `GEEditor.exe --no-agent`，可选启动 MCP HTTP 服务）。生成开始菜单 `GEngine` 组 6 个快捷方式（含卸载）、控制面板/设置应用卸载注册项与 `HKCU\Software\GEngine`（InstallPath/Version/EditorExe）；静默卸载会清理安装目录及运行期生成的 `.mcp.json`、`build_agent\`、`logs\`、`user_settings.json`、`editor_layout.ini`。
- **安装包发布内容控制与体积优化**：`build_installer.ps1` 只暂存 `bin\`（GEEditor/GERuntime + 3 个 MinGW 运行时 DLL）、`assets\`、`templates\`、`docs\` 顶层文档、`tools\mcp\`、`scripts\install_mcp.ps1`、`scripts\start_mcp_http.ps1`、根目录 MCP bats/README/CHANGELOG/CMakeLists.txt/LICENSE/THIRD_PARTY_NOTICES 与可选 `python\`，排除 `build_agent\`、`.toolchain\`、`tests\`、`.git\`、`projects\`、`logs\`、`docs\showcase` 与开发用 `Play*.cmd`/`StartEditor.cmd`；仅在暂存副本上执行 `strip --strip-all`（`GEEditor.exe` 225.4 MB → 17.7 MB，`GERuntime.exe` 99.5 MB → 10.4 MB），不修改 `build_agent\bin` 原文件。首轮自动下载并缓存 Inno Setup 6.7.4 到 `.tools\innosetup\app` 与 Python 3.12.10 Embedded zip 到 `.tools\python-embed`，之后可离线重复构建。
- **MCP 安装组件与无 Python 兜底**：安装向导在 `ssPostInstall` 检测系统 Python（`%LOCALAPPDATA%\Programs\Python\Python3xx`、`C:\Python3xx`、注册表 `PythonCore`、`PATH`），找不到时使用已安装的 `{app}\python\python.exe`，调用 `install_mcp.ps1 -PythonExe <python> -SmokeTest -Force` 生成 `.mcp.json` 并验证 `engine_info`；系统与捆绑 Python 均缺失时弹出中文提示并说明安装 Python / 重装勾选捆绑组件 / 之后双击 `安装MCP.bat`。`install_mcp.ps1`、`start_mcp_http.ps1` 与 `安装MCP.bat` 增加 `{root}\python\python.exe` 兜底；`install_mcp.ps1` 的 `Find-Runtime` 支持安装布局 `bin\GERuntime.exe`。安装目录必须携带 `CMakeLists.txt` 作为 `ge::paths::EngineRoot()` 引擎根标记（与 `assets\` 配合），保证模板列表/创建在安装后正常工作。
- **MCP 豆包工作 HTTP 传输模式**：`tools/mcp/ge_mcp.py` 抽出 `build_response()` 核心，新增 `--http [port]`（默认 `127.0.0.1:8765`，端点 `/mcp`）Streamable-HTTP 传输：POST JSON-RPC 返回 `application/json`（`Accept` 仅要 `text/event-stream` 时回 SSE 帧），通知回 `202`，`GET /health` 返回服务/引擎信息，`OPTIONS` 支持 CORS，请求串行加锁；`initialize` 回显客户端协议版本并声明 tools/resources/prompts 能力。新增 `scripts/start_mcp_http.ps1`（自动找 Python，`pythonw` 后台启动，健康检查，`-Port`/`-Restart`/`-Stop`）、根目录 `启动MCP服务.bat` 与 `停止MCP服务.bat`（可从任意目录调用，引擎搬家免改路径）。`docs/MCP使用手册.md` 新增 4.1 节「豆包工作自定义 HTTP 连接器」填表说明，README/环境变量/限制同步更新。
- **MCP 零路径配置 + 一键安装**：`tools/mcp/ge_mcp.py` 改为从自身位置推导引擎根（`Path(__file__).resolve().parents[2]`），默认工程根即引擎根；`GE_PROJECT_ROOT` / `GE_EDITOR_EXE` / `GE_RUNTIME_EXE` 仅在显式设置时覆盖；自动在 `build_agent\bin`、`build\bin`、`build\*\Debug|Release`、`dist`、`builds`、`out` 及深度 4 的有限递归中搜索 `GEEditor.exe` / `GERuntime.exe`（优先最新构建）。修复 `project_open` 后根目录被默认发现逻辑覆盖的问题；`engine_info` 新增 `engine_root`、`root_source`、`python_exe`、`engine_version` 字段；默认工程根切到独立工程时仍从脚本所在引擎目录查找编辑器。`scripts/install_mcp.ps1` 基于 `$PSScriptRoot` 可在任意目录运行，生成的 `.mcp.json` 只保留 `command` + `args`（显式 `-ProjectRoot`/`-EditorExe` 时才写 `env`），优先官方 Python（含 `%LOCALAPPDATA%\Programs\Python\Python312`），`-SmokeTest` 真实调用 `initialize + tools/list + engine_info` 并校验引擎版本；失败返回非零退出码。新增根目录 `安装MCP.bat`，双击自动找 Python 并执行安装/冒烟，失败 `pause` 显示原因。更新 `tools/mcp/README.md`、`docs/MCP使用手册.md`、`tools/mcp/mcp.json.example`（去掉写死路径，补充引擎搬家/打包目录/独立工程说明）。

### Fixed
- **引擎版本号更新到 `2.8.0`**：`src/core/Version.h` 的 `kEngineVersion`、`CMakeLists.txt` 的 `project(GEngine VERSION ...)`、全部模板 `templates/*/project.geproj` 的 `engine_version`（以及 `templates/zombie_rogue/tools/gen_assets.py`、`templates/neon_breaker/tools/gen_scene.py` 中的生成值）统一为 `2.8.0`。欢迎页、编辑器状态栏、运行时标题、Lua `ge.version()`、`--version` 与 MCP `engine_info` 均随 `kEngineVersion` 显示 `2.8.0`；同步更新 `TestVulkan.cpp` 与 `TestUpgrade018.cpp` 的版本断言。

### Tests
- `TestMcpProtocol.cpp` 新增 `engine_info` 工具调用断言：从无关临时工作目录启动 MCP，返回中必须包含 `engine_root`、`engine_version` 与 `2.8.0`。全量单测 **171/171 PASS**，Golden UI **6/6 PASS**（welcome 变化像素 5.55%、平均绝对差 4.41，来自版本号文字变化）；使用 Python 3.12.10 重跑 `scripts/install_mcp.ps1 -SmokeTest -Force` 与根目录 `安装MCP.bat`（从其他目录调用）均成功，`.mcp.json` 的 `command` 指向 `C:\Users\zhu\AppData\Local\Programs\Python\Python312\python.exe`，`engine_info` 返回 `engine_version=2.8.0`。HTTP 模式实测：`启动MCP服务.bat -Restart` 拉起 `http://127.0.0.1:8765/mcp`，`initialize`（回显 `2025-03-26`）/`notifications/initialized`（202）/`tools/list`（21 工具）/`tools/call engine_info`（`engine_version=2.8.0`）/SSE `ping`/`GET /health` 全部通过；改后全量单测再次 **171/171 PASS**。
- 安装包实测（2026-12-20）：`scripts\build_installer.ps1` 编译成功，暂存 123 文件约 55.1 MB → `dist\GEngine-Setup-2.8.0.exe` 约 16 MB。静默安装到临时目录退出码 0，安装后 126 个文件（123 + `unins000.exe` + `unins000.dat` + `.mcp.json`）；`bin\GEEditor.exe --version` 与 `bin\GERuntime.exe --version` 均输出 `GEngine v2.8.0 - 游戏引擎，难点消失`；安装目录内 `GEEditor.exe --headless --run-tests templates` **4/4 PASS**；`.mcp.json` 正确，`scripts\install_mcp.ps1 -SmokeTest` 与 `安装MCP.bat` 从其他目录重跑成功（`engine_info` 返回安装目录、`bin\GEEditor.exe`、`2.8.0`）；捆绑 Python 3.12.10 的 stdio 冒烟与 HTTP 服务（`python\pythonw.exe` 进程）均通过，`启动MCP服务.bat`/`停止MCP服务.bat` 健康检查 200 且停止正常。静默卸载退出码 0：安装目录（含生成的 `build_agent\`、`logs\`、`user_settings.json`、`editor_layout.ini`、`.mcp.json`）、开始菜单组、桌面快捷方式、`HKCU\Software\GEngine` 与卸载注册项均清理干净。GUI 向导实测截图欢迎、许可、目录、组件、任务、准备、进度、完成页全部正常（`build_agent\installer\gui\`），完成页启动的已安装 `GEEditor.exe` 正常显示 `v2.8.0` 欢迎页。
- 桌面 MCP 快捷方式实测（2026-12-20）：installer\GEngine.iss 新增 desktopmcpicon 任务与 {userdesktop}\GEngine MCP 一键启动 图标项。勾选 MCP 组件静默/GUI 安装后桌面出现 GEngine MCP 一键启动.lnk（TargetPath=<安装目录>\启动MCP服务.bat，IconLocation=<安装目录>\bin\GEEditor.exe,0），通过 Shell 执行该快捷方式后 GET http://127.0.0.1:8765/health 返回 200 且 engine_root=<安装目录>，停止后端口关闭；未勾选 MCP 组件（/COMPONENTS=core,examples,python）安装后桌面无该快捷方式，也无 启动MCP服务.bat/	ools\mcp/.mcp.json 与开始菜单 MCP 项。GUI 实测附加任务页在完成装（MCP 勾选）时显示并默认勾选该项（10_tasks_mcp_selected.png），自定义取消 MCP 后仅剩开始菜单/桌面快捷方式、不显示 MCP 分组（14_tasks_mcp_hidden.png）；两种方式卸载后桌面 MCP 快捷方式、安装目录、开始菜单组与注册表项均清理干净。

## [Unreleased] - 2026-12-20（字体缺字 / 打包控制台 / 导出面板 / MCP / 粒子渲染优化）

### Fixed
- **创建工程页部分中文显示为 `?`（字形覆盖不全）**：字体图集原先只包含 ImGui 2500 常用汉字、`zh-CN.json` 与少量硬编码词，而模板名/描述（如「霓虹靶场」「命中反馈」「屏幕」「瞄准」）及部分脚本注释中的生僻字不在其中。新增构建期字形收集脚本 `scripts/collect_font_glyphs.py`（纯标准库，扫描 `src/`、`assets/i18n/`、`templates/` 全部文本，UTF-8/GB18030 容错），由 CMake 自定义命令生成 `font_glyphs_generated.h`（排序去重码点 + 压缩区间），`GodotTheme::UiGlyphRanges()` 合并该表；标题字体也改用完整字符范围（原 `nullptr` 仅拉丁）。Python 不可用时条件编译回退到原常用表，不影响构建。

### Added
- **打包可选隐藏 CMD 控制台窗口（`hide_console`）**：`BuildConfig` 新增 `hideConsole`（默认 `false`，不影响开发调试），`.gebuild` 序列化键 `hide_console`（格式版本仍为 1，旧配置兼容）。`BuildPipeline::Export` 在复制运行时到 dist 后，仅对**导出副本**做 PE 子系统改写：`IMAGE_SUBSYSTEM_WINDOWS_CUI(3)` → `WINDOWS_GUI(2)`，绝不修改开发用 `GERuntime.exe`；若输出路径与运行时源文件相同则跳过并在阶段日志告警。PE 解析/补丁抽成可测纯函数 `src/build/PeSubsystem.{h,cpp}`（校验 MZ/PE 签名、PE32/PE32+ 魔数与 `OptionalHeader.Subsystem` 偏移 68），并保留日志文件落盘。

- **导出/打包面板升级（`ExtraPanels.cpp`）**：新增「压缩资源包」（`compress_pak`）与「隐藏控制台」（`hide_console`）两个开关及说明；输入改动后用 const `BuildConfig::Validate` 实时校验，未通过时禁用导出按钮并红字显示首条错误（点击导出仍走 `NormalizeAndValidate` 兜底）；结果区新增构建阶段列表（成功/失败均展示，失败默认展开）、试跑退出码、捆绑运行时 DLL 数量；`compressPak`/`hideConsole` 随 `.gebuild` 持久化。所有新增文案同步 `zh-CN.json`/`en-US.json`（字体生成表随之扩充到 784 码点）。图标/版本号自定义因需 PE 资源编辑（无 VS/editbin）暂未接入，列为已知限制。

- **引擎配套 MCP 服务器（`tools/mcp/ge_mcp.py`，纯 Python 3.8+ 标准库）**：以 stdio + newline-delimited JSON-RPC 2.0 暴露 21 个粗粒度工具（`engine_info`/`project_open`/`project_get`/`scene_list`/`scene_read`/`node_find`/`node_create`/`node_delete`/`node_rename`/`node_set_transform`/`component_add`/`component_set_property`/`component_remove`/`file_read`/`file_write`/`asset_list`/`lua_eval`/`run_tests`/`run_smoke`/`export_game`/`read_logs`），供 Qoder/Trae/WorkBuddy 等 AI 直接建节点、加组件、改属性、执行 Lua、跑测试与打包。写场景前校验名称/uid/变换/组件/递归深度，原子写入 UTF-8 无 BOM JSON；文件访问限制在工程根内，拒绝路径逃逸；子进程默认 `CREATE_NO_WINDOW`，输出按 GB18030/CP936 兜底解码并截断。新增 `--run-lua <file>` 无头执行模式（`GE_LUA_RESULT`/`GE_LUA_ERROR`），供 MCP 的 `lua_eval` 复用。提供 `scripts/install_mcp.ps1`（自动定位 Python/编辑器/运行时、生成 `.mcp.json`、可选烟雾测试）、`tools/mcp/mcp.json.example` 与 `tools/mcp/README.md`（客户端配置、环境变量、工具清单、故障排查）。

- **新增 CPU 固定池粒子系统（`src/particles/ParticleSystem.{h,cpp}`）**：支持一次性 `Burst` 与持续发射器（点/矩形/圆环）、初速度/角度/扩散、寿命与抖动、大小和颜色生命曲线、阻尼/重力/加速度、旋转、加性混合；粒子池复用并覆盖最旧槽位，避免每帧 `new/delete`。`GE_PARTICLES_MAX` 可覆盖默认 8192 容量；`Update` 钳制超大 `dt`、忽略 NaN/Inf，单帧发射量封顶。粒子经 `WorldDrawList::DrawParticle` 提交，`WorldSpriteCmd` 增加 `additive` 标记；OpenGL 与 Vulkan 批次渲染器均在混合状态变化时 `Flush()` 并切换普通 Alpha/加性混合，Vulkan 额外创建加性 pipeline（失败回退普通 pipeline）。Lua 暴露 `ge.particle_burst`、`ge.particle_add_emitter`、`ge.particle_remove_emitter`、`ge.particle_update`、`ge.particle_draw`、`ge.particle_clear`、`ge.particle_count`，并同步 `docs/lua_api_registry.json`、重新生成 `docs/lua_api.md`。`templates/zombie_rogue` 在 `GE_PARTICLES_ENGINE=1` 时把命中、死亡、拾取、枪口火光等特效接入 C++ 粒子，关闭时保留原 Lua 粒子回退。新增 `docs/particles.md`。

### Performance

- 粒子基准（headless `NullRenderer`、20000 个粒子、600 帧更新、一次绘制提交）：生成 4.000 ms，更新 748.000 ms（约 1.247 ms/帧），绘制命令提交 2.000 ms。该数据不代表真实 GPU 帧时间；当前粒子为白色顶点色四边形，尚未实现贴图/图集分组，Vulkan 加性管线仍需真实显卡运行确认。

### Tests
- 新增 `tests/unit/TestFontGlyphs.cpp`：校验生成表码点有序唯一、覆盖「霓/馈/屏/瞄/畸/跚/蹒/靴」等历史缺字、压缩区间合法且覆盖全部码点。
- 新增 `tests/unit/TestPeSubsystem.cpp`（5 项）：PE32/PE32+ 子系统改写、幂等、非目标字节不变、畸形镜像（空/MZ/PE 签名/魔数/e_lfanew 越界）拒绝。
- `TestBuild.cpp` 增补：`compress_pak`/`hide_console` 序列化往返、旧配置缺省值、const `Validate` 不修改字段且能拒绝空名称。
- 新增 `tests/unit/TestMcpProtocol.cpp`：用 `CreateProcess` + 标准句柄重定向启动真实 MCP 进程，验证 `initialize` 返回 `ge-mcp`/协议版本、坏 JSON 行返回 `-32700` 且进程不退出、`tools/list` 返回 21 个工具且关键工具均带 `inputSchema`（Windows 含空格 Python 路径不再被 cmd 截断）。
- 新增 `tests/unit/TestParticles.cpp`（6 项）：发射与寿命、重力/阻尼、池回收与覆盖、颜色/大小插值、发射器速率、加性标志与非法输入防护。
- 全量 **171/171** 单测通过；粒子改动后的 Golden UI 冒烟 **6/6 PASS**（welcome 平均绝对差 4.38%、变化像素 5.50%，仍在阈值内；该差异来自字形表扩充后中文渲染变化）。

## [Unreleased] - 2026-12-20（全面深度 Bug 审计与修复）

### Fixed
- **蓝图 VM 步数预算永不复位**（`BlueprintVM.cpp`）：`m_steps` 原先整个生命周期只增不减，含 `flow.update` 或 `delay` 的蓝图累计 10000 步后永久停机（`execution step budget exceeded`）。现于 `Update()` / `StartWithVariables()` / `ExecuteFromPin()` / `ExecuteNode()` 入口重置，步数上限改为「单次更新」保护
- **`Uid::Generate()` 固定种子**（`Uid.cpp`）：原固定 `0x5EED1234ABCD9876` 使每个新进程生成完全相同的 uid 序列，加载旧场景后再新建节点会与场景内已有 uid 冲突（查找/选择/撤销错乱，模板工程重新生成的 uid 也不唯一）。现改为高精度时钟 + `random_device` + pid + 地址 + 原子计数器混合播种（新增 `UidEntropySeed()` 供测试校验）
- **Lua 调起的纯 `flow.update` 蓝图被丢弃**（`BlueprintLuaInterop.cpp`）：`ge.run_blueprint` 仅保留有待执行 `delay` 的运行实例，纯每帧事件蓝图首个 `Tick` 后即被移除。现保留条件为「有待执行延迟 **或** 有 `flow.update` 节点」；`Tick()` 改为按索引快照遍历，修复 Lua 回调内再调 `ge.run_blueprint` 追加 `m_runs` 导致的迭代器失效
- **Lua 持有已销毁节点的悬垂指针**（`Node.{h,cpp}` / `LuaBindings.cpp`）：新增全局存活节点表与 `Node::IsAlive()`；Node 所有脚本方法与 `ge.create_node` / `ge.destroy_node` / `ge.spawn_prefab` 对已销毁句柄输出 Warn 并返回安全默认值（不再 UAF 崩溃）
- **节点重挂父节点时的双重所有权与过期世界矩阵**（`Node.cpp`）：`AddChild` 对已有父节点的孩子先 `release` 再接管 `DetachChild` 返回的所有权（原代码直接丢弃返回值导致节点被提前析构）；挂载/摘除时显式把子树标脏，修复 `WorldPosition/WorldMatrix` 返回旧父节点缓存的问题
- **追逐/靠近判定使用局部坐标**（`BehaviorComponent.cpp` / `EventSheetComponent.cpp`）：`chase` 与事件表 `near` 改为基于 `WorldPosition()` 计算距离，`chase` 的世界位移换算回节点父空间，父节点带平移/旋转时结果正确
- **`SDL_TEXTINPUT` 只解码首个码点**（`Input.{h,cpp}`）：新增 `Input::OnTextInputUtf8()` 完整遍历 UTF-8 字符串（中文输入法一次提交多字 / 粘贴不再丢字），对截断与非法字节安全跳过
- **创建工程的目标目录检查遗漏子目录**（`ProjectTemplate.cpp`）：仅含空子目录的目标目录现在也会被判定为非空并拒绝，避免与已有文件夹混写

### Tests
- 新增 `tests/unit/TestAuditFixes.cpp`（8 项回归：蓝图步数预算、uid 熵与唯一性、Lua 纯 `flow.update` 蓝图存活与每帧触发、节点重挂/摘除世界矩阵与存活表、Lua 悬垂句柄拒绝、behavior/sheet 世界坐标、UTF-8 多字文本输入、创建工程子目录检查）；全量 **158/158** 单测通过，Golden UI 冒烟 **6/6 PASS**

## [Unreleased] - 2026-12-19

### Added
- **零代码新手三件套（GEBehavior / GESheet / 事件表）**：
  - `components/BehaviorComponent`：7 种预设行为（`spin` / `bob` / `patrol` / `chase` / `keyboard_move` / `pulse` / `lifetime`），检查器下拉选择 + 参数编辑（可撤销），OnAttach 记基准、OnUpdate 叠加，缺失目标只 Warn 一次
  - `components/EventSheetComponent`：事件表规则「当 <start/update/key_pressed/key_down/timer/near> 就 <print/move/rotate/set_position/set_active/destroy/play_sound>」，时间类动作按 dt 换算每秒量，非法参数 Warn 不崩溃，全字段 JSON 序列化（可保存进 `.gescene`）
  - 编辑器「事件表」工作区（`Workspace::Sheet` = 6，工具栏第 7 个标签 / Ctrl+7）：左侧节点树（显示 `[规则数]`）+ 右侧规则卡片编辑器（添加/删除规则与动作、启用、参数表单）；全部编辑进入撤销栈（Drag/文本失焦合并一步），Play 锁定；窄面板下控件按剩余宽度自动换行不裁切
  - 检查器新增两组件编辑分支；`GE_EDITOR_WORKSPACE=6` / `GE_SHEET_PREVIEW=1` / `GE_HIDE_ONBOARDING=1` 诊断钩子
- **设置 → 个性化 + 欢迎页打字机动画**：设置窗口新增「个性化」节（6 个圆角预设强调色 + 自定义取色 + 恢复默认；`GodotTheme` 强调色 override 派生 Hover/Active/Selection；写 `user_settings.json` 的 `accent_color`）与欢迎页打字机开关/速度滑块（0.5–2.5x）；欢迎页标语重写为真实逐字动画（0.45s 延迟 + 0.115s/字，逐字淡入上滑 5px，打字中光标常亮、完成后 2Hz 闪烁，返回欢迎页重播）；设置窗口默认尺寸按视口钳制并居中（1280x720 不裁切）；`GE_REDUCED_MOTION=1` 直接显示完整标语
- 测试：新增 `tests/unit/TestBeginnerFlow.cpp`（9 项：behavior 注册往返/spin·bob/chase 停距/keyboard_move·lifetime、sheet start 动作与序列化/按键事件/timer·near·destroy/非法参数告警不崩溃、强调色 override），全量 150 个测试通过；Golden UI 冒烟基线更新为 6/6 PASS
- 文档：`docs/editor_tools.md` 新增第 8 节（GEBehavior / GESheet / 事件表工作区 / 个性化 / 打字机）、`docs/shortcuts.md` Ctrl+1..7 增补事件表、`docs/showcase/ui/16–19_*.png` 截图存档
- **运行时中文字体**：新增 `RuntimeTextFont`，通过 stb_truetype 从系统字体或 `assets/fonts` 加载 CJK 字形，动态图集缓存并同时接入 OpenGL/Vulkan HUD；新增 `ge.text_width(text, size?)` 用于中文居中/右对齐。FPS、Dead Grid、Neon Breaker 的 HUD、结算、升级卡和操作提示已中文化
- **纯净空白工程模板**：新增 `templates/blank`，只保留场景根节点与正交相机，不包含玩法脚本、预制体或示例素材；模板列表默认选中，新增模板创建回归测试
- **欢迎页文案与品牌图标**：主标语改为「今天你想创造什么？」并以打字机光标逐字显示，页脚保留原 slogan；Logo 改为节点连线 + 播放三角的几何图形，新增 `assets/branding/ge-icon.png/.ico`，运行时窗口标题栏与任务栏使用该图标
- **主界面（欢迎页）UI 修复**：WelcomeScreen 新增 AddRoundedGradientV 让主操作卡片/Logo 渐变带真实圆角，次卡片改用顶部圆角高光；最近工程列表的置顶/移除按钮改为图标按钮（新增 ui::Icon::Pin 矢量图标），宽度按最宽文案「取消置顶」自适应，置顶态高亮；新建工程页重排为底部自适应压缩模板行高与间距，修复底部文字被 footer 裁切
- **Neon Range FPS 模板重做（	emplates/fps_target）**：夜色霓虹竞技场（82 顶层节点：发光灯带/拱门/立柱/地灯/天际线剪影 + 方向光与 4 路点光 + 阴影），5 个会移动的球靶预制体；全新 ps_controller.gelua：点击/Space/Enter 开局并捕获鼠标、WASD+Shift 冲刺、鼠标/方向键视角、射线射击+5.5° 辅助瞄准、后坐力/散布/枪口火焰、命中标记+飘字+火花+连击倍率、60 秒计时回合、全灭波次奖励与重生、暂停/结算覆盖层、完整 HUD（分数/连击/时间条/准确率/准星/热条）；Esc 首次释放鼠标捕获（暂停）再按退出；scripts/gen_fps_range_scene.py 可重新生成场景与预制体
- **引擎 3D 脚本能力**：ge.raycast3d(ox,oy,oz,dx,dy,dz,maxDist?,ignoreName?)（Raycast3D：OBB slab 场景射线，跳过 ignore 子树）；Node:set_mesh_color(r,g,b,a?)、Node:set_emissive(v)；HUD 线段 ge.draw_line(...)（HudDrawList/SpriteBatchRenderer OpenGL+Vulkan）；新增 	ests/unit/TestRaycast3D.cpp（3 项），全量 137 个测试通过
- **3D 视口 Gizmo 旋转/缩放**：Scene3DViewport 按 gizmoMode（移动/旋转/缩放）分模式绘制与拖拽：旋转模式三条世界轴圆环（射线与环平面求交算角度，四元数绕世界轴旋转后再转回节点局部欧拉角，兼容父节点旋转）、缩放模式沿节点局部轴的方块手柄（等比增长因子 0.05~50）；旋转/缩放数学抽到 GizmoMath3D.h（QuatToEulerDegYXZ/RingBasis/WrapAnglePi）并新增 	ests/unit/TestGizmo3D.cpp（4 项），全量 141 个测试通过；Esc 取消拖拽，松手走 CommitTransforms 支持撤销/重做；docs/lua_api_registry.json/docs/lua_api.md 重新导出
- **Godot 风格独立游戏窗口（编辑器 Play 新窗口运行）**：编辑器视口只画自己的场景预览（编辑器模式下 `SceneModule` 会丢弃 Lua `WorldDrawList`/HUD 绘制命令，所以 `zombie_rogue` 这类纯 Lua 绘制的游戏在编辑器里按 Play 看不到画面、只有逻辑在跑）。现在 `EditorContext::Play()` 优先用 `platform::LaunchVisibleProcess` 启动同目录的 `GERuntime.exe --no-agent --project <当前工程> --scene <当前场景>`，在**独立 OS 窗口**里跑真正的游戏；`Stop()`（F6）终止子进程，`PollPlayState()` 每帧探测用户手动关窗并自动复位为 Stopped，`OnShutdown()` 兜底清理；子进程放在 `KILL_ON_JOB_CLOSE` Job Object 里随编辑器退出；找不到 `GERuntime.exe`、无头/自动化模式或 `GE_EMBED_PLAY=1` 时回退旧的编辑器内模拟（`EditorContext::gameWindowActive` 标志区分两种会话，游戏窗口运行时 Pause 不再误动编辑器模拟）；`platform/Process` 新增 `LaunchVisibleProcess/IsVisibleProcessRunning/TerminateVisibleProcess`（Win32 `CreateProcessW` 正常优先级可见窗口，POSIX 预留）；`GERuntime` 窗口标题改为读取 `project.geproj` 的 `name`（如「Dead Grid - GEngine v0.19.0」）；根目录新增 `PlayDeadGrid.cmd` 一键窗口启动 `templates/zombie_rogue`；新增单测 `editor.separate_game_window_play`（总计 134 个测试全绿）
- **2D 僵尸肉鸽模板 `templates/zombie_rogue`（Dead Grid）**：纯 Lua 玩法（`assets/scripts/zombie_rogue.gelua`）+ 程序生成贴图（`tools/gen_assets.py`），波次刷怪、四类僵尸（SHAMBLER / RUNNER / BRUTE / ABOMINATION Boss）、九张升级卡三选一、宝石掉落吸取、子弹、粒子与贴地血迹、HUD 与重开；`GE_ZOMBIE_COUNT=<n>` 直接拉起指定数量僵尸做压力测试，`GE_ZOMBIE_PROFILE=1` 输出 `[DEAD GRID PROFILE]` 子阶段耗时
- **帧级分阶段计时 `--profile <n>`**：`Application::StepFrame` 用 `steady_clock` 统计 update（模块逻辑）/ render（含 `OnRender`）/ present（`EndFrame` 含 `SwapBuffers`），每 n 帧输出 `[FRAME PROFILE] frames=.. avg_ms=.. update_ms=.. render_ms=.. present_ms=.. max_ms=.. fps=..`
- **Lua 批量精灵绘制 `ge.draw_sheet_batch(handle, cols, rows, packed)`**：`packed` 为小端 float32 记录串（每条 12 个：x, y, w, h, frame, rot, r, g, b, a, flipX, flipY，48 字节），一次跨语言调用提交整群精灵并返回入队数量；`WorldDrawList::DrawSheetBatch` 解析入队（同样受 32768 上限约束、frame 正模回绕、UV 与 `ge.draw_sheet` 一致），`SpriteBatchRenderer::DrawWorldSpriteUV` 新增轴对齐快路径（无三角函数/无 Mat4）与单条纹理缓存；非法 cols/rows、越界 handle、非 48 倍数缓冲均有 `Warn` 日志
- **`ge.clock_ms()`**：steady_clock 毫秒级单调时钟（number），供 Lua 侧剖析计时
- **测试与压测脚本**：`tests/unit/TestHordeBatch.cpp`（记录布局/UV 与 `DrawSheet` 一致/frame 回绕/跳过无效记录/尾部残包/非法参数/Lua 调用与 `clock_ms` 单调性）；`scripts/GeJobRunner.cs` 从 `run_tests_isolated.ps1` 抽出为共享 Job Object 执行助手；`scripts/zombie_stress.ps1`（隐藏窗口离屏 + 空闲优先级 + Job Object，多档僵尸数批量压测，`-Report` 生成 `docs/horde_stress_report.md`）
- 文档：`docs/horde_stress_report.md`（自动生成压测表）、`docs/performance_baseline.md` 增补 Dead Grid 压力基准章节、`README.md` 增补模板与 `--profile`/压测入口说明、`docs/lua_api_registry.json` / `docs/lua_api.md` 重新导出（含 `ge.draw_sheet_batch`、`ge.clock_ms`）

### Performance
- **离屏模式关闭 vsync**：`--offscreen` 隐藏窗口创建渲染器时 `vsync=false`（原先 present 被 vsync 节流到 7~10 ms，现已降到 <0.1 ms）
- **`ge_lua` Debug 构建强制 `-O2`**：`CMakeLists.txt` 对 `ge_lua` 在 Debug 配置追加 `-O2`（MSVC `/O2`），Lua 逻辑 10.8 → 3.3 ms（本轮最大单项收益）
- **Dead Grid 逻辑热路径**：`rebuildGrid` 去掉逐格存活判断（约定调用方先 `compactDead` 压实），`updateZombies` 邻居循环去掉 `zhp[j] > 0`、`hopsCap` 提出循环、局部化常量；`OnUpdate` 管线重排为「玩家 → 僵尸 → 子弹 → 宝石 → 粒子 → 刷怪 → 压实 → 仅在数量变化时重建网格」，每帧空间哈希重建由 2 次降为 0~1 次；`drawWorld` 僵尸循环改为填表 + `string.pack`（格式串按列数缓存）+ `ge.draw_sheet_batch` 一次提交
- **实测（GERuntime Debug、OpenGL、离屏 1280x720、600 帧）**：1500 僵尸 10.89 s → 2.28 s（55 → 439 fps）；3000 僵尸 13.31 s → 2.77 s（45 → 272 fps）；5000 僵尸 17.84 s → 4.05 s（34 → 173 fps）；8000 僵尸 9.20 ms/帧（109 fps）；10000 僵尸 11.56 ms/帧（86.5 fps）。5000 僵尸帧耗时构成：update ≈ 3.7 ms（updateZombies 3.3 ms、重建网格 0.4 ms）、render ≈ 2.0 ms、present < 0.1 ms
- 修正 `TestLuaEditor` 补全用例：`ge.l` 前缀候选现为 3 个（新增 `ge.load_sprite`），测试总计 133 个全绿

## [v0.19.0] - 2026-12-19

### Added
- **Vulkan 渲染后端（阶段 26，ADR-019）**：新增 `render/VulkanLoader`（经 `SDL_LoadObject` 动态加载 `vulkan-1.dll` / `libvulkan.so.1`，`VK_NO_PROTOTYPES` + 自建 PFN 表，无需导入库也无需 `windows.h`）与 `render/VulkanContext`（Instance/PhysicalDevice/Device/图形队列/表面与 Swapchain/RenderPass/深度缓冲/Framebuffer/帧栅栏与信号量；窗口尺寸或 VSync 变化时自动重建交换链；`BeginFrame/BeginMainPass/EndMainPass/EndFrame` 帧生命周期；纹理上传、离屏渲染与单次命令缓冲辅助；未找到 Vulkan 头文件时退化为空实现）
- **Vulkan 场景渲染**：`SceneRenderer` 新增 Vulkan 后端（`src/render/SceneRendererVulkan.cpp`，公有接口保持不变）：内嵌 8 个 GLSL 450 → SPIR-V 着色器（`src/render/vulkan/shaders/*`，`scripts/gen_vulkan_shaders.py` 调 glslang 生成 `src/render/vulkan/SpirvShaders.h`）；lit 网格（albedo 贴图 + 方向光 + 最多 4 点光源 + 半球环境光 + 高光/边缘/雾/自发光 + metallic/roughness）、方向光 1024² D32 阴影贴图（3×3 PCF）、线框网格、透明排序混合、视锥剔除、网格/贴图 GPU 缓存与热重载重传、push constants + 持久映射帧 UBO；`.gemat` 自定义着色器在 Vulkan 下回退内置 lit（仍读取 albedo 贴图与 tint 参数）
- **Vulkan 2D 渲染**：`SpriteBatchRenderer` 新增 Vulkan 后端（动态 viewport/scissor、alpha 混合、追加式 host-visible 顶点缓冲、每纹理一个描述符集、白色 1×1 回退贴图、同一 5×7 点阵字体图集），世界精灵与 HUD 矩形/文字行为与 OpenGL 版一致
- **ImGui Vulkan 后端**：`EditorShell` 按窗口渲染后端自动选择 `imgui_impl_vulkan`（`ImGui_ImplVulkan_LoadFunctions` + 后端自建可扩容描述符池）或 `imgui_impl_opengl3`；编辑器 3D 视口两后端共用 `RenderToTexture`（Vulkan 离屏渲染到 RGBA8 + D32 并提交等待，经 `VulkanContext::SetTextureHooks` → `ImGui_ImplVulkan_AddTexture` 注册为 ImGui 纹理；Vulkan 预览 UV 不翻转）
- **渲染后端选择**：`--renderer <auto|vulkan|opengl>`（别名 `vk`/`gl`，大小写不敏感）；`auto`（默认）优先 Vulkan，实例/设备/交换链任一失败则记录 WARN 并回退 OpenGL；`--renderer vulkan` 不可用时启动失败；`Window` 支持 SDL Vulkan 表面与 `HasVulkan()`；`SceneModule` 每帧按后端组织 阴影 → 主通道（3D / 2D 精灵 / HUD / ImGui）→ 提交呈现
- **CMake**：自动探测 Vulkan 头文件（`GE_HAVE_VULKAN=0/1`；无头文件时 Vulkan 相关代码退化为空实现，工程仍可编译并走 OpenGL）；Vulkan 可用时 `ge_imgui` 追加编译 `imgui_impl_vulkan.cpp`（`IMGUI_IMPL_VULKAN_NO_PROTOTYPES=1`）
- **测试与文档**：新增 `tests/unit/TestVulkan.cpp`（`--renderer` 解析、8 个 SPIR-V 模块魔数/生成器/字长校验、无上下文时 VulkanContext/VulkanRenderer/SceneRenderer/SpriteBatchRenderer 的惰性保护、版本号）；版本号升至 `0.19.0`；更新 `ARCHITECTURE.md`（ADR-019）、`ROADMAP.md`（阶段 26 完成）、`README.md` 与 `docs/shaders.md`

### Fixed
- **Vulkan 真实 GPU 黑屏（`SceneModule::OnRender`）**：`Application::StepFrame` 已调用 `VulkanRenderer::BeginFrame` 打开帧（`inFrame=true`），`SceneModule::OnRender` 又调用一次 `vk.BeginFrame` 因帧已打开而返回 false 并直接 return，整帧未录制任何命令，`EndFrame` 提交空命令缓冲后 present 成功 → 窗口全黑。现在 `SceneModule` 只检查 `vk.IsInFrame()`，不再重复开关帧；相机 `clearColor` 通过新增的 `VulkanContext::SetFrameClearColor` 生效
- **Vulkan 面绕序反转（`SceneRendererVulkan::CreatePipeline`）**：`ToVkClip` 已翻转 Y，管线 `frontFace` 仍用 `VK_FRONT_FACE_CLOCKWISE`，导致逆时针正面被当成背面剔除，单面地面与阴影大面积消失、画面整体偏暗。改为 `VK_FRONT_FACE_COUNTER_CLOCKWISE` 后 Vulkan 与 OpenGL 在同一场景的离屏捕获结果形状/颜色一致（`fps_target` 首帧 PNG 哈希相同）

### Fixed (第二轮运行时审计)
- **热重载在 GPU 缓存里失效（OpenGL + Vulkan 的 3D 网格/贴图、2D 精灵贴图）**：缓存只比较顶点数/字节数，而 `ResourceManager::PollHotReload` 是**原地** `CopyDataFrom` 覆盖同一个 `Resource` 对象——尺寸不变的热重载（改顶点位置、重导出同分辨率贴图）永远不会重传到 GPU。现在所有 GPU 缓存用 `Resource::LoadCount()` 作为重载版本号（`uploadedRevision`），每次重载都会重新上传
- **Vulkan 热重载贴图分辨率变化越界**：`SceneRendererVulkan::EnsureTexture` / SpriteBatchRendererVulkan 在贴图宽高变化时复用旧的 VkImage 调 `UploadTextureImage`（新图更大时 GPU 拷贝越界）。现在尺寸变化会释放旧 image/view/descriptor（Sprite 走退休列表，避免当前命令缓冲里已录制 draw 引用被释放）并重新创建
- **Vulkan SpriteBatch 顶点缓冲扩容即 UAF**：一帧内 HUD/精灵顶点超过 64 KB 时 `EnsureVbo` 直接 `DestroyBuffer` 旧 VBO，但本帧命令缓冲已录制的 draw 仍引用它（尚未提交，`DeviceWaitIdle` 无效）。旧 VBO 改为进入 `retiredBuffers` 直到 Shutdown 释放；超过初容量的场景（2600 矩形 + 文本交替刷新）实测 Vulkan/GL 均正常出图
- **Sprite 贴图缓存泄漏与描述符池耗尽**：`textures` 按 `TextureData*` 永不过期，切换场景后旧条目占着 VkImage + 描述符集（上限 256 用完后新贴图变白块）；现在 Vulkan 池提升到 512，`Begin()` 中驱逐 4 秒未使用的条目（OpenGL 同步驱逐 `glDeleteTextures`）；并用新增的 `Resource::InstanceId()` 区分"同地址复用的新 TextureData"
- **Physics2D 悬空 Collider2D\*（use-after-free）**：节点在接触状态下被销毁/组件被移除时，`listener.active` 与待派发事件队列仍持有已释放的 `Collider2D*`，下一帧 `Step` 会调用其回调。`DestroyBodyForNode` 现在销毁 Box2D body 期间抑制 EndContact 入队，并按该节点的碰撞体清理 active 与事件队列
- **Lua 回调中生成节点导致迭代器失效**：`LuaVM::TraverseActive/TraverseAll` 与 `Scene::EnsureStartedRecursive/FixedUpdateRecursive/RenderRecursive` 用 range-for 遍历子节点，脚本在子节点 OnUpdate 里 `ge.create_node(..., root)` / `node:add_child` 会 push 根节点 children 向量造成重分配 → 迭代器悬空。全部改为"快照子节点数量 + 下标访问"循环
- **窗口失焦后按键卡死**：切到别的窗口时 key-up 事件不会回到游戏，按住的方向键会一直 `down`。新增 `Input::ReleaseHeld()`，`Window::PollEvents` 收到 `SDL_WINDOWEVENT_FOCUS_LOST` 时调用
- 清理 `SceneRendererVulkan.cpp` 中关于 `frontFace` 的过期注释（与实际 `VK_FRONT_FACE_COUNTER_CLOCKWISE` 不符）

### Fixed (第三轮运行时审计)
- **JSON 字段类型写错直接崩进程（std::terminate）**：场景/预制体/组件/材质/着色器反序列化大量使用 `j.value("key", default)`，当字段存在但类型不对（`"name": 123`、`"visible": "yes"`、`"mesh": null` 等手改/AI 生成 JSON 常见情况）时 nlohmann 会抛 `type_error`，且全链路无 try/catch 也未做类型检查。现在 `SceneSerializer::LoadFromString`（含 `NodeFromJson` 抛错时返回 `SceneParseFailed` 且不动原场景）、`Prefab::LoadFromString/ApplyNodeJsonToExisting`、`ComponentRegistry::FromJson/ApplyJson`（坏组件跳过并记 WARN）、`Material::ParseFromString`、`ShaderDefinition::ParseFromString` 全部改为类型校验或捕获异常
- **待销毁节点悬空指针（use-after-free）**：`Scene::m_pendingDestroy` 原存原始 `Node*`，节点在 `ProcessPendingDestroy()` 之前被 `RemoveChild`、预制体同步清空子节点或重新加载场景删除时，队列里就成了野指针。改为保存 `Uid`，处理时用 `FindNodeByUid` 解析（找不到即跳过）；同一节点 `OnUpdate/OnFixedUpdate` 的组件循环也改为快照下标循环，防止回调中增删组件导致迭代器失效
- **切换工程/清空资源缓存后仍显示旧工程资源**：`OpenProject` 会 `ResourceManager::Clear()`，但 3D 渲染器的网格/贴图缓存按路径持有旧 `ResourceHandle`，新旧资源的 `LoadCount` 恰好相同且尺寸相同时缓存判定命中，导致继续画旧模型/旧贴图。GL 与 Vulkan 的 `GpuMesh/GpuTexture` 缓存现在同时比较 `Resource::InstanceId()`；首次上传失败的缓存项也会重试而不是永久失败
- **Vulkan 帧失败后信号量卡死**：`BeginFrame` 在 `AcquireNextImageKHR` 成功后若 `BeginCommandBuffer` 失败（或 `EndFrame` 的 `QueueSubmit` 失败），二值信号量 `imageAvailable` 处于已 signal 状态且已获取的 image 未被消费，下一帧 acquire 违反 VUID 并可能永久卡死。新增 `VulkanContext::RecoverFromFailedFrame()`：提交一个等待该信号量的空批次并 present 掉未用 image；`EndCommandBuffer` 失败也继续提交而不是提前返回放弃整帧
- **Vulkan 3D 缓存无限增长耗尽描述符池**：3D 贴图/网格缓存只增不减，切场景后旧条目永久占用 VkImage、描述符集（池上限 512）与网格 VBO/IBO。`CollectFrame` 每帧推进 `frameSerial`，记录各条目最近使用帧；超过 64 张贴图 / 128 个网格时驱逐 240 帧未使用的条目（释放 set/view/image/buffer 并同步等待 GPU 空闲）；热重载覆盖未变尺寸的 VkImage 前也会等待 GPU 空闲
- **符号键名缺失**：`Input::KeyFromName` 补全 `[ ] \ ; ' \``（`LeftBracket/RightBracket/Backslash/Semicolon/Apostrophe/Grave` 及符号别名），与蓝图/脚本里的键名解析一致
- 新增 3 个回归测试：`scene.malformed_field_types_do_not_throw`、`scene.pending_destroy_survives_removed_node`、`input.key_names_cover_punctuation`；公共接口保持不变，全部 131 个测试通过

### Added (v0.19.0 补充)
- **零窗口离屏渲染与帧捕获**：`--offscreen [WxH]`（`platform/Window` 新增 `hidden` 描述，`SDL_WINDOW_HIDDEN` + `SDL_HideWindow`，不抢焦点、不占任务栏）、`--capture-dir/--capture-every/--capture-start`；`platform/ImageWrite`（stb_image_write 静态实现）写 PNG；OpenGL 走 `glReadPixels`，Vulkan 走 `swapchain image (TRANSFER_SRC) → vkCmdCopyImageToBuffer → 映射回读 BGRA→RGBA`；`Application::StepFrame` 在离屏模式固定 `1/60` 确定性步进
- **新模板 `templates/neon_breaker`（Neon Breaker）**：3D 霓虹打砖块示例工程（36 块发光砖 / 球拖尾 / 碎片粒子 / 4 点光源 + 方向光阴影 / HUD 文字与矩形 / 连击倍数 / 关卡递增 / 1.4s 无输入自动演示 / 合成音效），素材与场景由 `tools/gen_assets.py`、`tools/gen_scene.py` 生成；根目录启动脚本 `PlayNeonBreaker.cmd`

### Changed (编辑器 UI 美化与顺手度优化)
- **主题观感（GodotTheme）**：分隔线改为可见的 `#2c3644`、输入框/日志底改为凹陷的 `#19202a`、悬浮行 `#303c4b`、滚动条加宽圆角；停靠分隔条 3px 更易拖拽、Dock 标签圆角 + 2.5px 强调色顶线、浮动窗圆角 10px、面板内边距 12 / 控件内边距 9x5。保留既有主色（Base `#1b2027` / Panel `#232a33` / Accent `#4e88c7`）不变
- **工具栏重构（EditorShell::DrawToolbar）**：左侧 Gizmo 四工具改为分段胶囊轨道；吸附复选框（圆角过大像单选框）改为自绘胶囊开关 `ui::ToggleSwitch` + 提示；中间 6 个工作区标签改为按剩余空间自动居中的胶囊轨道（不再用 `width*0.30` 固定坐标，窄窗口不再与左右控件重叠）；右侧运行/暂停/停止带快捷键提示（F5 / F7 / F6），暂停态高亮为「继续」；工具栏底部加分隔细线
- **状态栏重做**：彩色状态圆点（播放时呼吸动画）+ 分层配色的标签/数值 + 错误数红色胶囊 + 版本号右对齐 + 过长的选中节点名/状态消息自动省略
- **菜单与快捷键修顺手**：`文件 → 打开/切换工程…`（Ctrl+O）与新增 `文件 → 返回主界面` 不再只是写状态栏的占位项，真正回到欢迎/工程选择主界面（先停止正在运行的 Play 会话）；`编辑器 → 重置界面布局` 可一键恢复默认停靠；工具提示里宣传的 Q/W/E/R（选择/移动/旋转/缩放）与 Ctrl+O 此前没有绑定任何动作，现已在 `EditorShell` 注册；`viewport` / `scene_tree` 上下文快捷键在场景工作区（场景/2D/3D）内生效
- **布局持久化与更大工作区**：停靠布局改存 `<EngineRoot>/editor_layout.ini`（不再依赖进程工作目录）；启动时若已有有效布局则保留用户拖好的面板排布（此前每次启动都被默认布局覆盖），仅首次启动或「重置界面布局」才生成默认布局；默认比例调整为 左 21% / 右 25% / 底 24%（原 22/27/27，中央工作区明显更大），左侧上下 55/45
- **面板顺手度（Panels.cpp）**：场景树工具栏在窄栏（150% DPI 左列）自动折叠为图标按钮 + tooltip，解决三个文字按钮溢出裁切；检查器空态改为带图标的卡片提示；输出面板日志行拆分为弱化的 `[时间][级别][模块][代码]` 前缀 + 按级别着色的正文，右侧显示 `显示/总数` 计数，过滤框宽度随面板自适应；禁用按钮（BeginDisabled）现在正确变暗
- **脚本工作区（MultiTabCodeEditor）**：工具按钮换为主题化图标按钮（Ctrl+S / Ctrl+F 提示）；左侧脚本列表宽度随 `uiScale` 缩放（150% 下不再挤出文字）；未打开脚本的空态改为居中卡片
- **蓝图工作区翻译补齐**：新增 `bp.category.input/scene/audio/time/string`（此前一进蓝图工作区就在输出面板刷 5 条 `Missing translation key` 警告，节点库分类标题为空白）
- **欢迎/主界面（WelcomeScreen）**：新增「引擎特性」四宫格卡片填充高分辨率窗口下半部空白；最近工程为空时显示占位卡片；最近工程标题/路径按像素自动省略（不再换行溢出卡片）；警告提示改为带左侧强调条的圆角横幅；新建工程页支持 Esc 返回、在名称/目录输入框回车直接创建
- **隐藏窗口截图开关 `--offscreen-ui [WxH]`**：与 `--offscreen` 相同（隐藏窗口、零可见 UI），但保留编辑器 UI，可配合 `--capture-dir` 在完全不弹窗的前提下实机截取编辑器界面；另增调试环境变量 `GE_UI_SCALE`（0.75–3.0 覆盖 UI 缩放）与 `GE_EDITOR_WORKSPACE`（0–5 指定启动工作区）。本轮以 1440x960（100%）与 1920x1080 + `GE_UI_SCALE=1.5`（等效 1.5 DPI）验证欢迎页/新建页/六个工作区，并通过改写 ini 验证重启后自定义停靠布局被正确保留；最终效果图见 `docs/showcase/ui/`
- 全部 131 个测试通过（未改动既有断言）

### Added & Changed (编辑器增强：14 项一口气落地)
- **快捷键补全**：`Ctrl+D` 复制选中节点（场景/2D/3D，可撤销，自动 +0.5 偏移与唯一命名；蓝图内本地复制选中节点）与 `F2` 重命名节点（场景树内联输入）、`Ctrl+Shift+F` 全局搜索聚焦；撤销/重做对复制节点保持 UID 稳定（`AddJsonNodeCommand` + `StripUidsRecursive`）
- **真实搜索面板**：`DrawSearchPanel` 全量重写——索引场景节点、`.gelua`/`.gebp` 脚本/蓝图文本行、资源路径，带类型徽章（节点/脚本/蓝图/资源）、2.5s 结果缓存、上限 300 条，双击跳转（节点选中并切到场景工作区、脚本 `jumpToScriptLocation`、蓝图打开、资源选中）
- **脚本查找/跳转栏 DPI 修正**：`MultiTabCodeEditor` 的查找/替换/跳转行输入框宽度随 `uiScale` 缩放
- **2D/3D 视口 HUD 统一胶囊条**：2D 视口对象统计 + 操作提示、锁定徽标与 3D 视口的 DrawCall/三角面/剔除/光源统计 + 操作提示全部改为圆角胶囊，浅色主题自适应配色；2D 视口额外叠加碰撞体线框（绿色盒/圆，trigger 用琥珀色，带角标）与 TileMap 预览
- **欢迎页收尾**：高窗自适应（区块间距/卡片高度随窗口增高，特性四宫格自动锚定在页脚上方）；新建工程页步骤指示点与标题行/返回按钮对齐；最近工程每行新增「置顶/取消置顶」「移除」按钮（`pinned_projects` 持久化到 `user_settings.json`，置顶项排前，移除同时清理 recent/pinned）
- **输出面板与 AI 面板**：输出面板新增 全部/信息/警告/错误 级别筛选 chip 与「自动滚动」开关（`ToggleSwitch`）；AI 面板 连接/测试/设置/发送/停止 等主按钮统一为 `ui::IconTextButton` 主题化图标按钮
- **编辑器设置窗口（编辑器 → 编辑器设置）**：UI 缩放滑块（0.75–3.0，松开即热应用：重建字体纹理 + 主题 Apply）、浅色主题开关（实时切换并写入 `user_settings.json`）、快捷键表（名称/上下文/快捷键/动作，4 列；「改键」进入捕获模式按新键绑定、Esc 取消，保存到 `user_settings.json`；「恢复默认快捷键」清空覆盖）
- **拖放生成节点**：文件管理器中的 `.geprefab`/`.gescene` 行可拖拽（payload `GE_ASSET_PATH`），拖到场景树（按悬停节点作父级）、2D 视口（落在鼠标世界坐标）或 3D 视口（射线打到 y=0 地面）即实例化，可撤销
- **文件管理器预览**：选中图片显示 28×28 像素块缩略图（`ResourceManager` 解码 RGBA 采样）；选中音频显示「试听/停止试听」按钮（`AudioSystem::Play`，未初始化时静默初始化）
- **自动保存 + 崩溃恢复**：编辑中每 20s 写 `<ProjectRoot>/.autosave`（`manifest.json` 含 `cleanExit`、时间、场景来源与脚本），正常退出标记 `cleanExit=true`；下次启动检测到异常退出时弹出「崩溃恢复」对话框，可一键恢复场景与脚本（走 Undo 可撤销）或放弃
- **蓝图增强**：节点多选（Shift/Ctrl 点选、左键空画布拖拽框选、Ctrl 追加）、多选整体拖动（一次 Undo 提交）、`Ctrl+D` 复制、`Delete` 批量删除、右侧多选计数与提示；新增注释框（工具栏/右栏添加、画布内可拖动、右栏改文本、删除；会话内保存）+ 空画布平移改为中键/右键/Space或Alt+左键
- **脚本错误行内波浪线**：`ImGuiColorTextEdit::Render` 在错误行底部绘制红色波浪下划线（配合原有错误行底色与悬停提示）
- **TileMap 玩法工具**：新增 header-only `TileMapComponent`（`columns/rows/cellSize/color/visible/tiles`，`Resize` 保持重叠区，行 0 在上），`ComponentRegistry` 注册编辑字段，检查器提供 Columns/Rows/CellSize/Color/Visible/多行网格文本编辑；`SceneModule` 2D 渲染循环在精灵层前逐格 `DrawSprite`（纹理按路径缓存），2D 编辑器视口同步预览
- **Golden 截图冒烟测试**：`scripts/ui_smoke_test.ps1` 以隐藏窗口 `--offscreen-ui 1440x960` 抓取 6 个界面（欢迎页、主界面、2D、蓝图、设置、浅色主题），下采样 320×214 与 `tests/golden/ui/*.png` 对比（变化像素 ≤6% 且平均绝对差 ≤6 判定通过），`-UpdateBaseline` 更新基线；实测全部 PASS（差异 0.00%–0.04%）
- **调试环境变量**：`GE_SHOW_SETTINGS=1` 启动即打开编辑器设置窗口、`GE_SHOW_RECOVERY=1` 打开崩溃恢复弹窗、`GE_LIGHT_THEME=1` 强制浅色主题（供截图/冒烟测试）
- 新增 i18n key 56 个（zh-CN / en-US 数量一致 479）；全部 131 个单元测试通过；效果图见 `docs/showcase/ui/07_*.png` – `15_*.png`

### Notes
- 构建环境无 GPU / Vulkan 驱动，本轮完成的是编译、链接与无头测试；真实 GPU 上的交换链呈现、Vulkan ImGui、阴影与编辑器视口需在带 Vulkan 驱动的机器上实测（建议 `GEEditor.exe --renderer vulkan` 与 `--renderer auto` 各跑一遍）。
- 已在带 Vulkan 1.3 驱动的 AMD 集显机器上实测：`templates/fps_target` 与 `templates/neon_breaker` 在 `--renderer vulkan --offscreen` 下正常出图，与 OpenGL 后端结果一致；编辑器 GUI 与交互手感仍建议用户手动运行验证。
- 已知限制：Vulkan 下不编译 `.geshader` GLSL，`.gemat` 回退内置 lit；Vulkan 后端要求 Vulkan 1.0 核心 + `VK_KHR_surface`/`VK_KHR_win32_surface`/`VK_KHR_swapchain`。

## [v0.18.0] - 2026-12-19

### Fixed
- 崩溃处理测试 `crash_handler_minidump` 红测：MinGW 下 `SetUnhandledExceptionFilter` 不触发，改用 VEH（`AddVectoredExceptionHandler`）+ `InterlockedCompareExchange` 防止重入
- `ResourceManager`：`PumpAsync` 重复 key 导致 use-after-free、`PollHotReload` 回调时遍历监听器列表被拷贝、`Shutdown` 未清理 `m_done`
- `LuaVM`：`TraverseActive` 改走 `IsActiveInHierarchy`（非激活父节点下的子节点不再被 tick）；`UpdateScene` 清理已销毁节点的 `envByNode`/`startedNodes`；`open_libraries` 补 `coroutine`；沙盒移除 `os.getenv`；`StopScene`/`Shutdown` 清理定时器；Lua `Node:remove_child` 改为经 `scene->DestroyNode` 延迟销毁
- `Physics2D`：世界旋转改用 `atan2`；`Step` 回写刚体位置时用 `parent->WorldMatrix().Inverse().TransformPoint` 转到父节点局部坐标
- `Application::StepFrame`：固定步 `ProcessFixedSteps(dt)` 移到 `OnUpdate` 之前；`ge.version()` 改用单一来源 `kEngineVersion`；版本号升至 `0.18.0`
- README 基准报告路径修正为 `logs/benchmark_report.json`

### Added
- **3D 渲染升级**：`MaterialComponent.albedoTexture` 贴图（JSON `albedoTexture`），GPU 贴图缓存（按路径复用、热重载自动重传）；法线矩阵支持非均匀缩放；`metallic`/`roughness` 影响高光与边缘光；透明物体按深度排序后混合；方向光 1024 阴影贴图（深度 pass + 3×3 PCF）；`.gemat` 自定义着色器材质接入（失败回退内置 lit）；`SceneRenderer` 统一渲染流程
- **2D 运行时渲染 + HUD**：新增 `render/SpriteBatchRenderer`（OpenGL 3.3 Core 自建加载器、5×7 点阵字体图集、世界空间精灵批次、屏幕空间 HUD 矩形/文字）与 `render/HudDrawList`（上限 4096）；`SceneModule` 在 `GERuntime` 下按 3D → 2D 精灵 → HUD 顺序渲染，非 runtime 模式清空 HUD 队列
- **Lua API 扩展**：组件 usertype `SpriteComponent`/`RigidBody2D`/`Collider2D`/`SpriteAnimation`，`Node:get_sprite/get_rigidbody/get_collider/get_animation/world_position/set_world_position`；`ge.raycast`（`Physics2D::Raycast`）、`ge.mouse_delta/mouse_wheel/is_mouse_pressed/set_mouse_captured/mouse_captured/text_input`（`Input` 相对鼠标模式）、`ge.draw_text/draw_rect`、`ge.after/every/cancel_timer` 定时器、`ge.spawn_prefab`（`Prefab::Instantiate`）、`ge.load_scene`（`SceneModule` 场景切换 + generation 重置脚本状态）、`ge.pause_sound/resume_sound/is_sound_paused/set_master_volume/get_master_volume`；`Collider2D` 新增 `category`/`mask` 碰撞过滤（JSON 读写）
- **音频**：声部池上限 `kDefaultMaxVoices=32`（超限抢占最旧非循环声部）、`PlayShared` 共享 PCM 采样缓冲、`Pause`/`Resume`/`IsPaused`、`SetMaxVoices`/`MaxVoices`；Lua `ge.play_sound` 改走 `PlayShared`
- **AI 工具**：新增 `scene.delete_node`（HighRisk，拒绝删除根节点）与 `scene.remove_component` 写工具提案，`AiEditorFacade` 支持应用（经 `SceneEditor` 入 UndoStack），`ContextBuilder` 系统提示同步更新
- **打包**：`.gepak` 可选 zstd 压缩（`pathLen` 高位标记 + 未压缩尺寸字段，旧布局兼容，CMake 自动检测静态 `libzstd.a`）；运行时 `ExtractAllCached` 以 `.gepak_stamp` 复用已解压缓存；`BuildConfig.compress_pak`（默认 true）；导出产物更小、二次启动更快
- **蓝图节点**：新增 `math.sin/cos/sqrt/abs/mod/clamp`、`input.key_down/key_pressed/mouse_down`、`scene.get_position/set_position/set_active/is_active/instantiate`、`audio.play/stop`、`time.elapsed`；`Input::KeyFromName`/`MouseButtonFromName` 统一名字解析
- **精灵帧动画**：新增 `components/SpriteAnimationComponent`（`frames`/`fps`/`loop`/`playing`/`startFrame`、`Play/Stop/Pause/Resume/SetFrame/BuildFrameSequence`），驱动同节点 `SpriteComponent` 切换贴图；`ComponentRegistry`、检查器、Lua `Node:get_animation` 接入
- **编辑器 3D 视口**：新增 `Scene3DPicking`（屏幕点反投影射线、AABB slab、节点局部空间拾取），3D 视口左键点选/点空白取消选中、悬浮高亮、三轴平移 Gizmo 拖拽（Esc 恢复，松开后单条 `CommitTransforms` 入 UndoStack）
- **主界面美化**：欢迎页重做——多层渐变 + 蓝图网格背景 + 呼吸光晕、渐变 Logo 徽章 + 版本胶囊、带图标/悬停浮起/动画光晕的主次操作卡片、分组标题强调条、带徽标/高亮滑轨/箭头的最近工程与模板行、步骤指示点、统一圆角输入框与底部渐隐页脚
- **测试与文档**：新增 `tests/unit/TestUpgrade018.cpp`（10 个测试覆盖音频声部池/暂停、`.gepak` 压缩与缓存戳、`compress_pak` 配置、精灵动画、Lua 新 API 与定时器、AI 新工具、蓝图新节点、3D 拾取数学与场景拾取、2D 字体图集）；重新生成 `docs/lua_api.md` / `docs/blueprint_nodes.md`；全量 123 个测试通过

## [v0.17.0] - 2026-12-18

### Added
- 阶段22 蓝图视角导航修复：画布输入判定由 `IsItemHovered()` 改为 `IsItemHovered() || IsItemActive()`（修复拖拽时因鼠标按下/移出导致无法平移）；平移支持 **左键拖空白、右键拖拽、中键拖拽、Space/Alt + 左键拖拽**；滚轮缩放保留围绕光标，新增 `+`/`-` 围绕画布中心缩放与方向键平移；`Home` 复位；画布左下角显示操作提示（`bp.hint_nav` 中英 i18n）
- 阶段23 真 3D 渲染与性能优化：新增 `render/SceneRenderer`（OpenGL 3.3 Core，`GLEW` 风格动态加载扩展 + 无上下文不进 GL）：内置 3D 光照着色器（半球环境光 + 主方向光 + 最多 4 个点光源衰减 + 高光/边缘光/雾效 + `emissive` 自发光）、线框网格着色器与地面网格；`MeshComponent` 的 OBJ 网格 GPU 缓冲缓存（VAO/VBO/EBO 按路径复用，热重载尺寸变化自动重传）；`Frustum`（Gribb-Hartmann 六平面）与世界空间 AABB 视锥剔除；离屏 FBO 预览纹理（尺寸不变复用，上限 1920×1080）；`RenderStats`（draw calls/三角面/剔除数/光源数）
- 3D 场景数据与编辑器：新增 `LightComponent`（Directional/Point、颜色/强度/半径，注册表 JSON 与检查器可编辑），`MaterialComponent.emissive`（JSON + 检查器）；内置模型 `assets/models/cube.obj|plane.obj|sphere.obj` 与生成脚本 `scripts/gen_models.py`；新增 3D 视口 `Scene3DViewport`（右键/Alt+左键旋转、中键/Shift+右键平移、滚轮缩放、Home 复位、F 聚焦选中、FBO 画面显示、统计/光源 HUD、坐标轴指示器、选中节点屏幕标记、空场景提示），「场景」工作区在检测到网格/光源/透视相机时自动切到 3D，「2D」固定 2D，「3D」固定 3D；**Play 模式下 3D 视口自动切换为场景主相机（第一人称视角）并隐藏网格**，可在编辑器内直接游玩
- 运行时 3D 渲染：`SceneModule` 在 `GERuntime` / `GEEditor --runtime` 下创建 `SceneRenderer` 并每帧用场景主相机渲染到窗口；`main_runtime` 标记 `noEditor`；`GERuntime` 独立导出的游戏现在真正渲染 3D 画面（不再只有逻辑）
- 阶段24 引擎内 3D 游戏「Neon Range」（`templates/fps_target`）：3D 靶场场景（地面/后墙/柱子/霓虹灯柱/方向光 + 2 点光源/5 个旋转发光靶球/第一人称相机），Lua 控制器重写（WASD 相对视角移动并限制场地边界、方向键偏航/俯仰、空格或左键边沿触发射击并做视角锥命中判定、靶子旋转动画、全部击倒 2 秒自动重生、R 重置、命中/重置日志计分）；靶子预制体加入 `MeshComponent`/`MaterialComponent`；新增 `PlayNeonRange.cmd` 一键启动独立运行时游玩（`GERuntime --no-agent --project templates/fps_target`）
- Vulkan 说明（ADR-017）：本轮 3D 渲染落在 OpenGL 3.3 Core 并由 `SceneRenderer` 收口为可替换后端；当前离线工具链没有 Vulkan-Headers/Vulkan 导入库与 SPIR-V 编译器（glslangValidator/glslc），且自动化流程不能启动 GUI 验收，强行整体切换 Vulkan + ImGui Vulkan 后端有黑屏/崩溃风险，因此 Vulkan 后端列为下一阶段迁移项（见 ROADMAP 阶段25）
- 测试：113 个全绿（新增 `render3d.frustum_culling_and_camera_math`、`render3d.light_and_material_components_json`、`render3d.builtin_obj_models_load`、`templates.fps_3d_range_move_and_shoot`；原模板/蓝图/AI/打包/i18n 测试全部通过）

## [v0.16.0] - 2026-12-18

### Added
- 阶段20 UI 现代化 2.0 与底部文件管理器：新增 `editor/ui/Widgets`（无字体/SVG 依赖的 ImDrawList 矢量图标库：文件夹/文件/脚本/场景/蓝图/着色器/材质/图片/音频/工具/控制/导航设置等 30+ 图标，支持 DPI 缩放的自绘圆角图标按钮 `IconTextButton`/`IconOnlyButton`）；`GodotTheme` 精修（更大圆角/内边距/间距、Tab 选中上边线强调、Docking 分隔条、Table/弹出边框色、`FrameBorderSize=1`，保持旧调色板常量与测试兼容）；主工具栏全面重做（矢量图标化 Gizmo Q/W/E/R + 中文提示、带图标的胶囊工作区标签、图标化运行/暂停/停止主按钮）；场景树面板（图标按钮新增/删除/预制体菜单 + 搜索过滤）、左侧文件系统面板（带类型图标/选中高亮/右键打开脚本或蓝图/复制路径的自绘行）、检查器/输出面板小节标题与清空按钮美化
- **底部「文件管理器」 Dock 面板**（`panel.file_manager`，`FileManagerPanel.cpp`，默认停靠底部）：后退/上级/根目录/刷新图标按钮、可点击路径面包屑、目录过滤框；四列列表（名称/类型/大小/修改时间）带扩展名图标与颜色、选中高亮、双击文件夹进入、双击 `.gelua` 打开脚本编辑器、双击 `.gebp` 打开蓝图编辑器、右键菜单（打开脚本/蓝图、在资源管理器中显示、复制相对路径）；右侧详情卡（大图标/类型/路径/大小/时间 + 蓝色主按钮打开脚本/蓝图、定位资源管理器、复制路径）；底部项数与操作提示；仅扫描当前目录并 0.5 秒刷新，自动隐藏隐藏目录与根级 build/toolchain/logs
- 阶段21 蓝图编辑器重做与修复（`BlueprintEditorDraw.cpp` / `BlueprintEditor.cpp` / `EditorContext::openBlueprintFile`）：修复节点边框误把圆角/线宽参数写反导致 6px 粗黑边的视觉问题；修复节点命中矩形未包含引脚行导致点节点下半部分无法选中/拖动；修复高 DPI 下未按 `uiScale`/字体缩放导致的文字溢出与引脚标签重叠（统一世界单位 × `uiScale` × `zoom`）；修复输出引脚标签宽度按未缩放字体计算导致右对齐错位；修复连线必须“点输出→松开→再点输入”的怪异操作，改为标准“从输出引脚拖到输入引脚松开即连接”（拖动时高亮兼容输入引脚，Esc 取消），保留点击-点击连接；节点选中/拖动逻辑改为真实命中节点并支持 Space+左键/中键平移、滚轮围绕光标缩放、Home 键复位视图、工具栏「适应视图」自动框选全部节点；画布网格重绘（次/主网格与抗负偏移）；节点视觉升级（阴影/圆角/分类色头部/选中双层高亮/引脚描边/自动截断标签）；工具栏/节点库/属性/变量面板全中文化（新增 `bp.*` i18n）并图标化：节点库搜索过滤/分类彩色标题/卡片 hover、空画布提示与「创建示例流程」一键生成 flow.start → debug.print 并预览、节点属性按引脚类型编辑（Bool/Int/Float/String）、变量删除图标按钮、预览输出展示；打开 `.gebp` 自动重置视图/预览日志并可从文件系统面板与文件管理器双击/右键打开
- 测试：109 个全绿（新增 UI/文件管理器/蓝图重做保持无头可编译；现有主题色/样式、i18n key 一致性、蓝图数据层/序列化测试全部通过）

## [v0.15.0] - 2026-12-18

### Added
- 阶段18 AI 助手新手连接体验：`AiProviderPreset` 内置 8 个一键预设（DeepSeek / 通义千问 / 智谱 GLM / Kimi / 硅基流动 / OpenAI / 本地 Ollama / 自定义 OpenAI 兼容），含默认 Base URL、模型、获取 Key 网址与是否需要 Key；`MakeProviderFromPreset` / `UpsertProvider` / `AiConfig::IsUsingMockProvider`；`AiRuntime` 新增工作线程异步连接测试（`StartConnectionTest` / `ConnectionTestState` / `ConnectionTestMessage` / `ResetConnectionTest`，不阻塞 UI）；AI 面板改版：离线 Mock 模式顶部横幅 +「连接真实 AI 模型」入口、已连接状态条 + 测试连接、空会话引导与 3 个快捷提问；新增浮动「AI 连接向导」窗口（`EditorContext::showAiConnect`）：服务商卡片网格、Base URL/模型/API Key 表单（显示/隐藏 Key）、获取 Key 页面打开/复制、环境变量高级项、异步测试状态、保存并启用、离线 Mock 切回；高级设置收纳权限档位/上下文 chips/Token 预算与外部 IDE Bridge（Endpoint/Token/连接信息复制 + 使用说明）；i18n 中英文案（含 9 个预设与向导全部文案）
- 阶段19 导出游戏向导 2.0：`DrawExportDialog` 全新界面（平台卡片：Windows x64 可用，Web/Android 灰显预留；工程名/起始场景下拉/可执行名带自动清洗与产物预览/输出目录 + 浏览；校验与保存配置选项；成功结果卡片展示打包文件数、资源包大小、运行验证状态、可执行文件与日志路径，提供打开输出文件夹/复制路径/定位构建日志；失败卡片提供重试与定位日志）；`BuildPipeline::ListProjectScenes`（扫描 `assets/**/*.gescene`）与 `DefaultConfigForProject` 缺省起始场景回退到工程首个场景（修复无 `project.geproj` 时导出默认场景不存在）；成功后可选保存 `project.gebuild` 记忆导出设置；重新打开对话框自动读取已保存配置
- 阶段19 桌面平台集成 `platform/Desktop.h` + `DesktopWin.cpp` / `DesktopPosix.cpp`（仅 platform 层调用 Win32）：`PickFolder`（IFileOpenDialog 原生文件夹选择）、`RevealInFileManager`（explorer `/select` 定位文件/目录）、`OpenExternalUrl`（用户点击时打开 Key 获取页面）；接入导出向导输出目录、欢迎页「从文件夹打开」与新建工程目标目录、编辑器新建工程向导；CMake `ge_core` 增加 `shell32 ole32 uuid`
- 测试：109 个全绿（新增 `ai.presets_and_async_connection_test` 预设/工厂/合并/异步连接测试、`packaging.list_project_scenes_for_export_wizard` 场景扫描与默认导出配置回退；i18n 中英 key 一致性继续覆盖新增文案）

## [v0.14.0] - 2026-12-18

### Added
- 阶段16 打包导出 `ge_build`：`BuildConfig`（`.gebuild` JSON `format_version=1`：`name`/`start_scene`/`output_dir`/`executable_name`/`verify_run`，清洗可执行名、字段校验、`BuildConfigInvalid=8001`）；`PakArchive`（`.gepak` 归档 magic `GEPAK1\r\n` + 版本 + 排序索引 + 数据区；条目路径安全校验拒绝绝对路径/`..`/重复；损坏/截断/错误 magic 返回 `BuildPackageFailed=8003`；`Write/ReadIndex/ReadFile/ExtractAll`）
- `BuildPipeline` 一键导出：校验起始场景在工程内且存在 → 定位 `GERuntime` → 收集 `project.geproj`（缺失时合成）与 `assets/**` 全文件 → 复制运行时可执行文件并随包复制 MinGW 运行时 DLL（`libstdc++-6.dll`/`libgcc_s_seh-1.dll`/`libwinpthread-1.dll`）→ 写 `.gepak` → 可选 `platform::RunProcessHidden` 隐藏 smoke 校验（退出码 0 + 日志包含 `SMOKE PASS`/`Loaded scene`）→ 始终写构建日志 `logs/build_<name>.log`；`BuildResult::ToJson`
- 独立运行时目标 `GERuntime`（`src/runtime/main_runtime.cpp`）：不链接 `ge_editor`/`ge_imgui`/`ge_ai`；启动自动发现同目录 `.gepak`（或 `--pak`）并解压到 `<exeDir>/.gepak_cache/<stem>/`（只读时回退临时目录），将解压目录设为 `ProjectRoot` 完成**路径重映射**（场景/脚本/资源相对路径一致），也支持同目录松散工程；新增 `--pak <file>` 命令行参数
- CLI：`GEEditor --headless --export <name|file.gebuild> [--project dir]` 无头导出并输出 JSON 摘要（退出码 0/1）；编辑器菜单「项目 → 导出游戏…」导出对话框（各字段 + 校验开关 + 结果/日志路径）；`CMake` 中 `GEEditor` 依赖 `GERuntime` 同步构建；版本号更新为 `0.14.0`；`docs/packaging.md`
- 16.1 编辑器工具：`AssetImport` 资源导入分级校验（贴图 stb_image / OBJ tinyobjloader / 音频 miniaudio；Error/Warn/Tip 规则；`SaveSettings` 生成 `<asset>.geimport`；`LoadSettings`）；菜单「文件 → 导入资源…」资源导入向导窗口；`UpdateChecker` 只读更新检查（语义化版本比较、`update_url` 保存在 `user_settings.json` 且合并保留其他键、本地/远程失败仅静默 Warn 不弹窗不安装）；菜单「帮助 → 检查更新」；`Onboarding` 首次启动 5 步新手引导（状态存 `user_settings.json` 的 `onboarding` 键，支持跳过/完成/从帮助菜单重看，首次启动自动弹出）；语言切换菜单（编辑器→语言，`I18n::SetLanguage` 并持久化 `language`）
- 16.1 平台抽象预留：新增 `platform/Process.h` + `ProcessWin.cpp`（当前进程 id、psapi 峰值内存、隐藏子进程 `RunProcessHidden`：CREATE_NO_WINDOW + IDLE_PRIORITY_CLASS + Job Object 1GB/120s CPU/KILL_ON_JOB_CLOSE + 超时终止）/ `ProcessPosix.cpp`（预留 stub）与 `platform/GLHeaders.h`；移除 `core/Application.cpp`/`CommandLine.cpp`/`benchmark/Benchmark.cpp`/`render/GLRenderer.cpp` 对 `windows.h` 的直接包含（CommandLine/Benchmark 改走 platform 抽象，GL 走 `platform/GLHeaders.h`）；CMake 增加 `[ge_platform]` 分支提示与 `GE_PLATFORM_LINUX=1` 预留（POSIX 源文件已接入）；测试扫描 `src/`（排除 `platform/`）确认无 Windows API 泄漏；`docs/editor_tools.md`
- 测试：106 个全绿（新增 8 个 `packaging.*` 测试：`.gebuild` 配置校验、`.gepak` 往返/解压/路径安全/损坏拒绝、资源导入分级与 `.geimport`、真实模板一键导出独立 exe+pak+smoke 日志校验+DLL 随包+失败分支、CLI `--export` 隐藏进程、本地版本服务器只读更新检查与静默失败、新手引导状态合并持久化、i18n key 一致/语言切换/平台隔离扫描/CMake 分支）

## [v0.13.0] - 2026-12-18

### Added
- 阶段15 AI Agent 核心 `ge_ai`（不依赖 editor/ImGui）：`AIProvider` 抽象 + `OpenAICompatProvider`（`POST <base_url>/chat/completions`，支持 SSE 流式 `data:` 增量 content/tool_calls/usage 与普通 JSON，兼容 DeepSeek/OpenRouter/Ollama）+ `MockProvider`（可脚本化队列，测试/离线/降级）；网经历 `platform/HttpClient`（Windows WinHTTP：连接 10s/总超时/可取消，Linux 预留 stub）
- `ToolRegistry`：读工具 `scene.get_tree/get_node/get_selected`、`script.read`、`blueprint.read`、`logs.recent_errors`、`docs.lua_api.search`、`docs.blueprint_nodes.search`、`assets.list`、`project.info`；写工具仅返回 `AiProposal`（unified diff + payload）：`script.write`（覆盖现有文件 high_risk）、`scene.create_node`、`scene.set_property`、`scene.add_component`；执行类 `editor.play/stop`、`tests.run_headless`；OpenAI function schema 与 MCP tools 导出；全参数校验
- `AgentCore` 工具循环（最多 5 轮、历史裁剪 60）：预算检查、提案收集、权限档位（只读/每次确认/自动批准低风险，高危永远确认）、同步 `RunTurn` 与异步 `StartTurn`/`PollTurn`（仅 Provider 网络 IO 在工作线程，工具与 UndoStack 在主线程，可取消）；`ContextBuilder`（系统提示 + 裁剪场景树/选中/活动脚本/最近错误/Lua API 摘要，chips 开关与 `maxChars` 限制）；`AiConfig`（`ai_config.local.json` 读写、env 优先 Key、`MaskSecret`）
- `AgentBridgeServer`（vendored cpp-httplib v0.18.3）：仅 `127.0.0.1` 随机端口、随机 Bearer token（`logs/agent_bridge_token`）、`GET /mcp/tools`、`POST /mcp` JSON-RPC（initialize/tools/list/tools/call）、`POST /mcp/tools/call`；写工具只返回提案；请求日志 `logs/ai_bridge.log`；默认关闭
- 编辑器集成：`AiRuntime`、`EditorFacade` 抽象与 `AiEditorFacade`（选中描述/活动脚本/应用提案：`script.write` 写盘 + 文件写 `ICommand` 入共享 UndoStack 并刷新代码编辑器与 Lua 热重载；场景提案调用 SceneEditor 命令）；AI 面板 Dock `panel.ai` 与 `Workspace::AI`（Provider/模型/权限下拉、设置弹窗 Key 密码掩码、上下文 chips、Token 状态与降级提示、对话记录、提案 Diff 预览与 应用/放弃、发送/停止、Bridge 开关与 Token 复制）；输出面板右键「把这条错误发给 AI」；菜单 AI 与 i18n 中英文文案
- 15.1 安全与成本：`TokenBudget`（单次/每日可配置，超限拦截并审计 `blocked`）、敏感文件/越界路径拦截（`.git/`、`ai_config.local.json`、`*.key`、`*.pem`、`*.dmp`、`logs/`、`agent_bridge_token`）、`AuditLog`（`logs/ai_audit.log` JSON 行：chat/tool_call/proposal/apply/apply_failed/reject/blocked/fallback 等）、Provider 失败自动降级本地 Mock（`degraded` 标记 + 审计 `fallback`）、Key 不入日志/审计；`docs/ai_agent.md`
- 测试：98 个全绿（新增 11 个 `ai.*` 测试：配置与敏感路径、工具与提案、Mock 对话→提案→应用→Ctrl+Z 撤销、权限档位、预算拦截与审计、失败降级与异步取消、本地 mock OpenAI 服务 SSE/JSON 往返、Bridge 鉴权与提案、ContextBuilder 裁剪与隐私、AiRuntime 端到端、EditorFacade 场景提案应用撤销）

## [v0.12.0] - 2026-12-18

### Added
- 阶段14 着色器与材质 `ge_resource/render`：`ShaderDefinition`（`.geshader` JSON：`format_version`/`name`/`vertex`/`fragment`/类型化 `params`；`ShaderParamType` Float/Vec2/Vec3/Vec4/Int/Bool 与值校验/强制转换；`Validate` 无 GL 上下文结构校验：`#version`、`void main()`、括号平衡、uniform 声明匹配、默认值类型）；`GLShaderProgram` 通过 `SDL_GL_GetProcAddress` 动态加载 GL 函数（有上下文编译链接 VS+FS 输出错误日志；无上下文仅结构校验返回成功且 `Handle()==0`、`CompiledOnGpu()==false`）
- `Material`（`.gemat` JSON：`shader` 路径 + `params` 值对象；`ResolveUniforms` 材质值优先并强制转换、缺失用 shader 默认、未知参数 Warn 忽略、类型非法 Warn 回退默认）；`MaterialLibrary` 单例共享缓存（同路径返回同一 `shared_ptr`，`Reload`/`Clear` 热重载计数）；`MaterialComponent` 新增 `materialPath`（组件 JSON `"material"` 向后兼容 + 检查器 Material 输入框）
- 示例资源 `assets/shaders/sprite_tint.geshader`（`u_tint` vec4、`u_intensity` float）与 `assets/materials/gold_tint.gemat`；新增错误码 `ShaderParseFailed=2010`、`MaterialParseFailed=2011`、`ShaderCompileFailed=2012`；文档 `docs/shaders.md`
- 14.1 版本兼容：`ShaderDefinition`/`Material`/`Prefab` 补齐 `format_version` 迁移链（`RegisterMigration(fromVersion, fn)`/`ClearMigrations`，低版本逐级迁移、缺失或失败返回对应错误码、高版本拒绝不静默丢数据）；`TestVersionCompat` 验证 Prefab v0→v1、Shader v0→v1、Material v0→v1、蓝图 v0→v1 迁移与 Lua/蓝图注册表 `api_version`/`deprecated` 元数据
- 测试：87 个全绿（新增 4 个：`shader.parse_validate_and_compile`、`material.params_binding_library_reuse_and_migration`、`versioning.prefab_migration_chain`、`versioning.blueprint_migration_and_api_versions`）

## [v0.11.0] - 2026-12-18

### Added
- 阶段13 预制体系统 `scene/Prefab`：`.geprefab`（`format_version=1`）模板存读与校验（新增错误码 `PrefabParseFailed=3008`、`PrefabFormatVersionUnsupported=3009`）；`Instantiate` 实例化子树并生成全新 UID、根节点记录 `prefab` 路径与 `prefab_base` 基线快照；`SyncInstance` 以基线对比识别用户覆盖（transform/active/name/script/components），模板更新（含新增子节点）生效且覆盖保留（实例根指针与 UID 不变）；`DisconnectInstance` 断开预制体链接；`SceneSerializer` 序列化 `prefab`/`prefab_base`，场景存读保留实例关系；`Node` 新增 `PrefabPath`/`PrefabBaseJson`
- 场景编辑器预制体入口：`SceneEditor::InstantiatePrefab`/`SyncPrefabInstance`/`DisconnectPrefabInstance`（命令式撤销：实例化重建保留根 UID、同步前后 JSON 快照、断开路径恢复）；场景树顶部预制体菜单与右键「实例化预制体」子菜单、实例节点右键/检查器「同步预制体」「断开预制体」按钮；i18n 新增预制体文案
- 13.1 项目模板与向导：`templates/2d_platformer`（玩家 Lua 移动/跳跃/金币收集、地面/平台/金币碰撞体数据、`coin.geprefab`）与 `templates/fps_target`（第一人称占位视角脚本+透视相机、`target.geprefab`、`on_target_hit.gebp` 计分蓝图事件）；`ProjectTemplate`（`ListTemplates`/`CreateProject`/`SanitizeProjectDirName`）复制模板、重写 `project.geproj` 工程名、重新生成 `.gescene`/`.geprefab` 全部 UID；`SceneModule` 优先读取 `project.geproj` 的 `start_scene`（支持 `--smoke --project <dir>` 无头运行新工程）；`DrawProjectWizard` 新建工程向导窗口（File→新建 / Ctrl+N）；`FileSystem::ListDirectories` 平台层辅助
- 测试：83 个全绿（新增 4 个预制体测试 + 3 个模板测试：预制体存读与错误、实例化全新 UID/场景存读、覆盖保留同步与断开、编辑器预制体命令撤销链；模板列表/创建/名称与 UID 替换、模板无头运行 Lua/蓝图/预制体夹具、Application `--smoke` 加载新工程起始场景）

## [v0.10.0] - 2026-12-18

### Added
- 阶段12 场景编辑器 `editor/scene_editor`：`SceneEditor` 数据层（选择以 Uid 存储，撤销/重做重载场景不产生悬空指针）与全部命令式操作：`AddNode`/`RemoveNode`（子树保留 Uid 可撤销恢复）/`RenameNode`/`ReparentNode`（防循环校验+恢复原序）/`SetNodeActive`/`SetNodeScriptPath`/`SetNodeTransform`/`CommitTransforms`（拖动实时提交单命令）/`AddComponent`/`RemoveComponent`/`ApplyComponentJson`（组件 JSON 快照撤销，`ApplyJson` 原地应用）；`ComponentRegistry::Names/ApplyJson`
- 2D 视口 `SceneEditorDraw`：自适应网格与坐标轴、Sprite/BoxCollider/CircleCollider/节点标识绘制（含未激活淡化）、悬停/选中描边与名称、Gizmo 工具指示（Q 框选/W 移动/E 旋转/R 缩放）、框选多选（Ctrl 加选）、节点拖拽移动/旋转/缩放（网格吸附）、中键或 Space+左键平移、滚轮围绕光标缩放、F 聚焦选中/Home 全览、Escape 取消拖拽；Play 模式锁定编辑并提示
- 面板升级（`Panels.cpp`）：场景树（新建/删除按钮、双击或右键重命名弹窗、右键添加子节点、拖拽改父、非激活标记）；检查器（名称/激活/变换 DragFloat3/脚本路径/组件添加菜单/逐组件编辑：Sprite/Mesh/Material/Camera/RigidBody2D/BoxCollider2D/CircleCollider2D/AudioSource，实时编辑并在交互结束时生成单条 `ApplyComponentJson` 命令）；Play 模式展示只读属性
- `EditorContext` 新增 `sceneEditor` 与 `onSceneReset` 钩子（Play/Stop 重载场景时清理选择与拖拽），`EditorModules` 接入 Scene/2D 工作区与 Delete 快捷键；`SceneEditor::DrawViewport` 在 headless/无 ImGui 上下文下不调用
- 12.1 性能基准：`src/benchmark/Benchmark`（1000 节点帧耗时、100 精灵帧耗时、200 刚体 Box2D 步耗时、2MB BMP 贴图加载与解码、峰值工作集内存、冷启动），`--benchmark` 输出 `logs/benchmark_report.json` 与 stdout JSON，阈值检查仅 Warn 并记录 `violations`；`docs/performance_baseline.md`（阈值表、场景定义、本机样本）
- 测试：76 个全绿（新增 5 个：基准报告 schema/阈值违例、场景编辑增删改父删除撤销链、组件属性 JSON 撤销重做与移除恢复、选择/Play 锁定/视口坐标与命中/框选）

## [v0.9.0] - 2026-12-18

### Added
- 阶段11 互通模块 `blueprint/BlueprintLuaInterop`：`PushBlueprintValue` / `ReadLuaValue` 实现 `BlueprintValue` ↔ Lua 值双向转换（Bool/Int/Float/String 精确映射，Lua 5.4 整数子类型保留；Vec2/Vec3 ↔ `{x,y,z}` 表并兼容数组表；按引脚类型强制转换）
- 蓝图→Lua：`lua.call` 节点（category `script`：script/function/arg1..4 输入，then/ok/result/result2/error 输出）；`BlueprintLuaRuntime::CallLuaFunction` 在注册表缓存隔离脚本环境（每脚本 `__index=_G`，跨调用保持状态，可清缓存重载），保护调用捕获错误不崩溃，错误写入 `error` 引脚并继续流程
- Lua→蓝图：`ge.run_blueprint(path, variables?)`（元数据进入 `LuaApiRegistry` → 补全/文档/AI）；`BlueprintLuaRuntime::RunBlueprint` 加载 `.gebp`、按蓝图变量类型强制覆盖变量（`BlueprintVM::StartWithVariables`）并启动流程；延迟流由 `Tick(dt)` 推进（`BlueprintModule` 每帧驱动），支持 `ActiveRunCount` 与打印日志捕获
- `BlueprintModule`（`RegisterBlueprintModule`，main_editor 在 ScriptModule 之后注册）：向 LuaVM 注册蓝图互通绑定、绑定 `lua.call` 活动 VM、每帧推进延迟蓝图流，反序 Shutdown 安全释放；`LuaVM::LuaState()` 暴露 raw lua_State 供互操作层使用
- 文档：重新生成 `docs/lua_api.md`（36 API）与 `docs/blueprint_nodes.md`（25 节点含 `lua.call`）
- 测试：71 个全绿（新增 3 个互通测试：全类型转换往返/强制转换/表映射、蓝图 `lua.call` 调 Lua 含环境缓存/错误隔离/Vec 转换/无 VM 降级、Lua 调用 `ge.run_blueprint` 含变量覆盖分支/延迟流 Tick/错误路径）

## [v0.8.0] - 2026-12-18

### Added
- 阶段10 内置 Lua 脚本编辑器 `ge_editor/code_editor`（ImGuiColorTextEdit 经典 std::regex 分支，内置 Lua 语言定义）：`CodeEditor`（主题配色 palette、行号/当前行/括号匹配/Tab 4 空格、`WidgetText` 规范化同步、查找替换、Ctrl+/ 注释切换、补全弹窗、错误行标记）
- `CodeEditorBuffer` + `ScriptEditCommand` + `MultiTabCodeEditor`：多标签 `.gelua`、左侧脚本文件列表、未保存 `*` 标记、新建/关闭标签、按保存点合并的 `ScriptEditCommand` 进入全局 `UndoStack`（撤销/重做前自动冲刷待提交编辑，关闭标签清理其历史命令）、`UndoStack::RemoveIf`
- API 自动补全：`LuaCompletion` 基于 `LuaApiRegistry` 单一数据源（`ge.` 命名空间补全、`node:` 成员补全、关键字与短名补全、Ctrl+Space 显式触发、输入 `.`/`:` 自动弹出、Tab/Enter 应用、Esc 关闭）
- 错误定位与热重载：`LuaVM::CheckSyntax` 仅编译不执行；保存时语法错误在编辑器 gutter 标红、状态栏显示并在日志输出 `<文件>:<行> <消息>`；`ParseScriptErrorLocation` 解析日志定位，输出面板错误行双击经 `EditorContext` 钩子跳转错误行；保存成功后回调 `LuaVM::ReloadScript` 热重载（Play 模式提示重载并重跑状态）
- `EditorContext` 新增 `undoHandler` / `openScriptFile` / `jumpToScriptLocation` 钩子；文件系统面板双击 `.gelua` 打开脚本；脚本工作区快捷键 Ctrl+F/Ctrl+G/Ctrl+//Ctrl+Space 接入 `ShortcutManager` 焦点上下文；i18n 新增脚本编辑器文案；`GE_BUILD_CODE_EDITOR` 选项与 `GE_TEXT_EDITOR_DIR` 依赖缓存（缺失时 FetchContent 固定上游）
- 测试：68 个全绿（新增 4 个 Lua 编辑器测试：Registry 补全计算/替换、语法检查与保存标红/热重载回调、保存点合并撤销与关闭标签清理历史、注释/查找替换/错误日志解析与跳转）

## [v0.7.0] - 2026-12-18

### Added
- 阶段9 蓝图编辑器 `BlueprintEditor`：`BlueprintEditor`（通过 `UndoStack` 的命令式操作：`AddNodeCommand`/`RemoveNodeCommand`（保留被删连线）/`AddLinkCommand`/`RemoveLinkCommand`/`SetPinValueCommand`/`MoveNodeCommand`/`AddVariableCommand`/`RemoveVariableCommand`）、16px 网格吸附、复制/粘贴级联偏移、运行预览（确定性冲刷 delay）、`.gebp` 存读
- `BlueprintEditorDraw`：ImGui 画布（网格背景、平移/缩放、贝塞尔连线、节点/引脚命中、拖拽连线、框选多选、右键菜单、删除/复制/粘贴快捷键）、右侧属性面板（标题/引脚字面量编辑/变量增删）、节点库（按注册表分类搜索）、顶栏（运行/停止/保存/载入/新建与预览输出）、错误提示
- `EditorWorkspaceModule`（`RegisterEditorModules`）：将蓝图编辑器挂入 `Workspace::Blueprint` 并注册保存处理器；`EditorShell::AddSaveHandler`/`RequestSave(saveAs)` 支持多编辑器保存分派
- 测试：64 个全绿（新增 3 个蓝图编辑器测试：增删改移撤销重做链、复制粘贴与网格吸附、变量/预览/存读往返）

## [v0.6.0] - 2026-12-18

### Added
- 阶段8 Godot 风格编辑器外壳 `ge_editor`：ImGui docking（v1.91.9b-docking + SDL2/OpenGL3 后端）、`EditorShell`（菜单栏、工作区标签 场景/2D/3D/蓝图/脚本/AI、Gizmo 工具按钮、▶暂停■ 运行控件、状态栏、Dock 默认布局：左场景树/文件系统、右检查器、底部输出/调试/资源/搜索、中央工作区，布局保存 `imgui.ini`）、Play 编辑双模式（Play 锁定场景树，Stop 重置场景与脚本）
- `GodotTheme` 统一主题（#1b2027/#232a33/#4e88c7、8px 圆角/6px 窗口圆角、颜色全部集中管理，中文字体回退 Noto Sans SC/微软雅黑/黑体）
- 面板：场景树（选中/激活标记）、文件系统（资源过滤）、检查器（只读属性/组件）、输出（颜色分级+过滤+清空， Logger 新增进程内 sink）、调试器（Warn/Error）、资源统计、搜索；快捷键浮窗与关于窗
- 8.1 `ShortcutManager`：4.8 全部快捷键注册、上下文优先级、冲突检测标红、改键持久化 `user_settings.json`、`docs/shortcuts.md`
- `UndoStack`/`ICommand` 命令模式撤销（统一栈）；`I18n` 框架 + `assets/i18n/zh-CN.json` / `en-US.json` 与 `tr()`
- 测试：61 个全绿（新增 5 个编辑器测试：主题色/样式、Undo/Redo 栈、快捷键默认表/冲突/重绑/持久化、i18n 切换与回退、Play 状态机）

## [v0.5.0] - 2026-12-18

### Added
- 阶段7 蓝图底层 `ge_blueprint`：`PinType/BlueprintValue`（Exec/Bool/Int/Float/String/Vec2/Vec3/Any 与类型兼容/数值拓宽/强制转换）；`BlueprintGraph`（节点/引脚/连线/变量，deque 存储指针稳定，连线校验去重、级联删除、`Validate`）
- `BlueprintNodeRegistry` 单一数据源（API 版本/废弃标记/JSON 导出 → `docs/blueprint_nodes.md`）：flow.start/branch/delay、debug.print、废弃 debug.log、var.get/set、const.*、math.*、logic.*、string.concat 共 24 个节点
- `BlueprintVM` 解释执行：exec 流、纯数据节点惰性求值、变量存储、`ScheduleDelay` 确定性延迟续行（`Update(dt)` 驱动）、深度/步数防环、错误隔离不崩
- `BlueprintSerializer`：`.gebp` JSON（format_version + 迁移链、未知节点跳过并 Warn、非法连线丢弃、高版本拒绝）；新增错误码 5005/5006
- 测试：56 个全绿（新增 4 个蓝图测试：注册表与图校验、开始→分支→延迟全流程与重跑、变量/数学/逻辑/废弃节点、存读一致与错误/版本处理）

## [v0.4.0] - 2026-12-18

### Added
- 阶段6 Lua 绑定层 `ge_scripting`：`ge_lua`（Lua 5.4.7 源码直编）、sol2 3.3.0 头文件集成、`LuaVM`（保护调用、异常隔离不崩、编译/运行时错误带 chunk:line 日志、每个节点独立 `_ENV` 隔离脚本全局变量、脚本沙箱去除 os.exit/os.execute）
- `LuaApiRegistry` 单一数据源（35 个 API）：分类/搜索/JSON 导出（`docs/lua_api_registry.json` → `scripts/gen_lua_docs.py` → `docs/lua_api.md`）；废弃 API `ge.isKeyDown` 保留并 Warn
- `LuaBindings`：`ge.log/warn/error/version`、`ge.create_node/destroy_node/find_node/get_root/node_count`、`Node` 用户类型（name/uid/position/rotation/scale/active/find_child/add_child/remove_child 等）、`ge.is_key_down/pressed/released`、`ge.mouse_position/is_mouse_down`、`ge.play_sound/stop_sound/stop_all_sounds`、`ge.delta_time/elapsed_time`
- `ScriptModule`：随主循环驱动节点脚本 `OnAwake→OnStart→OnFixedUpdate→OnUpdate→OnRender→OnDestroy`，坏脚本不刷屏不拖垮 VM；`ReloadScript` 热重载支持
- 示例脚本 `assets/scripts/smoke_rotator.gelua` 已接入 smoke 场景（headless 验证脚本启动/每帧旋转/销毁）
- 测试：52 个全绿（新增 4 个 Lua 测试：错误隔离与注册表、节点创建与属性修改、输入/音频绑定与废弃 API 告警、节点脚本生命周期/错误韧性/重载）

## [v0.3.0] - 2026-12-18

### Added
- 阶段5 组件系统 `ge_scene`：`SpriteComponent`(纹理句柄/颜色/尺寸/翻转)、`MeshComponent`、`MaterialComponent`(着色器路径/染色/平铺/金属度粗糙度)、`CameraComponent`、`AudioSourceComponent`(playOnStart/Play/Stop)
- Box2D 2.4.1 物理 `ge_physics`→并入 `ge_scene`：`Physics2D` 世界封装（`RigidBody2DComponent` 静态/动态/运动学、`BoxCollider2D`/`CircleCollider2D`、触发器 sensor、碰撞/触发 enter-stay-exit 回调、步后写回节点变换）、`FixedTimestep` 固定步长累加器（防死亡螺旋）
- 音频 `ge_audio`：miniaudio `ma_engine`/`ma_audio_buffer` 播放；无设备或 headless 时自动降级静音逻辑播放（可测试、不碰音频设备）
- `ComponentRegistry`：组件工厂 + JSON 序列化单一来源；`SceneSerializer` 存读组件数组（未知类型跳过并 Warn）
- `SceneModule`：随 Application 模块生命周期驱动资源/物理/音频/场景（smoke 加载 `assets/scenes/smoke.gescene` 跑 60 帧）
- 测试：48 个全绿（新增 10 个组件/物理/音频测试：组件生命周期钩子、纹理加载与占位降级、组件存读往返、自由落体落地、冲量、碰撞 enter/stay/exit、触发区、运动学刚体、静音音频播放/循环/清理）

## [v0.2.0] - 2026-12-18

### Added
- 阶段3 资源系统 `ge_resource`：`ResourceManager` 缓存/命中统计、`ResourceHandle<T>` 侵入式引用计数（归零卸载）、缺失/损坏资源占位降级（pin 占位）、纹理(stb_image→RGBA8)/网格(tinyobjloader)/音频(miniaudio→f32) 解码器、异步加载工作线程 + `PumpAsync/WaitAllAsync`、编辑器热重载（`PollHotReload` + 监听器 + 原位数据替换保持句柄有效）
- 阶段4 节点场景核心 `ge_scene`：`Uid`(UUID v4 字符串)、`Transform`(欧拉角/四元数、T*R*S)、`Node` 树/脏标记世界矩阵/激活/Wait 生命周期钩子/组件容器、`Scene`（Awake→Start→FixedUpdate→Update→Render 顺序、延迟销毁、子树激活、后加节点补启动）、`SceneSerializer`（JSON + `format_version` + 迁移链 + 拒绝高版本/非法 JSON）
- 第三方单头 vendored：nlohmann/json 3.11.3、stb_image/stb_image_write、tinyobjloader 1.0.6、miniaudio 0.11.21
- 测试：38 个全绿（新增 12 个资源/场景测试，含异步竞态修复、热重载 mtime 纳秒精度、场景存读一致/迁移链）

## [v0.1.0] - 2026-12-18

### Added
- 阶段1 底层基座：SDL2 静态版本、Window/Input（按下/保持/抬起三态）/Time（固定步长 1/50 + time scale）/Random(PCG32)/Math(Vec2/3/4、Mat4、Quat)/EventBus/Logger（控制台+文件、10MB×5 滚动、200 行崩溃环形缓冲）
- 阶段1 集成：`Application` 主循环（`IModule` 生命周期、窗口 ESC 退出、`--fixed-dt` 无头确定性步进、NullRenderer/GLRenderer）
- 阶段2 无头模式与测试隔离：`--headless` `--agent` `--run-tests [filter]` `--smoke` `--frames` `--test-timeout` `--crash-test`；日志按进程隔离 `logs/agent_<pid>.log`；`scripts/run_tests_isolated.ps1`（Job Object 1GB/120s/KILL_ON_JOB_CLOSE + 隐藏窗口 + Idle 优先级 + 180s 超时）；`.qoder/rules.md` 隔离红线
- 2.1 错误码与崩溃转储：`ge::ErrorCode` 分段枚举 + `docs/error_codes.md`；Windows `SetUnhandledExceptionFilter` + `MiniDumpWriteDump` → `logs/crash_<时间>.dmp/.log`（含最后 200 条日志，退出码镜像异常码 0xC0000005）；headless/agent 不弹框
- 2.2 测试金字塔骨架：自研 `GE_TEST`（每用例超时看门狗 30s、`[PASS]/[FAIL]/[SUMMARY]`、失败非零退出码 124=超时）；26 个单元/集成测试全绿（含真实子进程崩溃转储验证）；`--smoke` 60 帧自检
- 便携工具链支持（`.toolchain/`，仅进程内 PATH）：CMake 3.31.6 + MinGW-w64 GCC 16.2 + Ninja；`GE_DEPS_CACHE_DIR` 本地依赖缓存（离线/慢网可用）
- 文档：`docs/toolchain.md`、`docs/coding_style.md`、`third_party/README.md`

## [Unreleased]

### Added
- 1.1 CMake 骨架与目录结构（`ge_core` / `GEEditor`）、`cmake/Dependencies.cmake`
- 1.9 Git 仓库初始化、`.gitignore`、`.qoder/rules.md`、提交与 tag 规范
- 文档骨架：README / ROADMAP / ARCHITECTURE / CHANGELOG / docs/error_codes.md
- 脚本：`scripts/run_tests_isolated.ps1`、`scripts/dev_build.ps1`、`scripts/gen_lua_docs.py`（占位）
- 便携工具链探测（`.toolchain/`，仅进程内 PATH，不改系统）
