# CHANGELOG

本项目遵循语义化版本（`v0.1.0` 起），提交遵循 Conventional Commits（`type(scope): 描述`）。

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
