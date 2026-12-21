# GEngine 架构说明（ADR 摘要）

## 分层单向依赖

```
math / log / platform / core
        ↓
resource / scene(+components) / physics / scripting / blueprint
        ↓
ai（依赖 scripting、scene、docs；不依赖 editor）
        ↓
editor（shell/theme/scene_editor/blueprint_editor/code_editor/ai_panel/undo/shortcuts）
        ↓
runtime / build（打包）
```

- 蓝图 / 场景 / 脚本**数据层不依赖编辑器**，也不 `#include` ImGui。
- AI 工具通过 `EditorFacade` 接口操作编辑器（撤销、打开文件），AI 核心不依赖 ImGui。
- `code_editor` 属于 editor 模块；Lua 高亮只依赖 Lua 词法。

## 运行数据流

主循环：`事件泵 → 输入 → 时间 → 固定物理步 → 场景更新 → Lua/蓝图 → 渲染 → 编辑器 UI（仅 Editor）`。

- 物理固定步长 1/50s，独立于帧更新（累加器）。
- AI 网络 IO 在独立工作线程，结果经线程安全队列回主线程；所有场景/文件修改必须在主线程经 `UndoStack` 执行。

## 关键预决策

| 决策 | 说明 |
|---|---|
| 节点 + 组件（非 ECS） | 简单直观，适合轻量引擎与蓝图模型 |
| Transform 脏标记 | 世界矩阵按需重算 |
| string UUID | 场景/节点/资源引用可读、易序列化 |
| ResourceHandle 引用计数 | 缓存共享、归零卸载、缺资源占位降级 |
| sol2 + protected_function | Lua 异常隔离，报错不崩 |
| 蓝图解释执行 | 无代码生成，改动即时生效，与编辑器共用数据 |
| 命令模式撤销 | `ICommand` + `UndoStack`，场景/蓝图/脚本统一 |
| 固定步长 1/50 | 物理与帧率解耦 |
| nlohmann JSON + `format_version` | `.ge*` 文件统一带格式版本与迁移链 |
| 双 target | `GEEditor`（含 editor/AI）与 `GERuntime`（不含 editor/AI，打包用） |
| 错误码分段 | `ge::ErrorCode` 1xxx 平台 … 9xxx 未知；日志带 `[code]` |
| 平台抽象 | Windows 专属 API（WinHTTP/Job/MiniDump）集中在 `platform/`，核心层不直接 include `Windows.h`（崩溃处理经 `CrashHandler` 抽象） |

## 目标库划分

| 目标 | 职责 | 依赖 |
|---|---|---|
| `ge_core` | 日志、错误码、崩溃处理、数学、时间、平台(文件/路径/HTTP 抽象)、事件总线、应用主循环 | SDL2（窗口/输入）, WinHTTP |
| `ge_resource` | ResourceManager、加载器、引用计数、异步队列、热重载；着色器/材质数据层（`render/Shader`、`render/Material`，无 GL 上下文可结构校验） | ge_core, stb_image, tinyobjloader, SDL2(GL proc 查找) |
| `ge_physics` | Box2D 封装、固定步长累加器、碰撞回调 | ge_core, Box2D |
| `ge_audio` | miniaudio 音频设备与播放 | ge_core, miniaudio |
| `ge_scene` | Node/Transform/Component/Scene/序列化/预制体 | ge_core, ge_resource, ge_physics, ge_audio |
| `ge_scripting` | LuaVM、sol2 绑定、LuaApiRegistry | ge_core, ge_scene, Lua, sol2 |
| `ge_blueprint` | 图结构、解释 VM、节点注册表、JSON | ge_core, ge_scripting |
| `ge_ai` | Provider/AgentCore/ToolRegistry/ContextBuilder/AgentBridgeServer/AiRuntime + 15.1 预算/敏感拦截/审计/降级 | ge_core, ge_scene, ge_scripting, ge_blueprint, cpp-httplib, ws2_32 |
| `ge_editor` | 外壳/主题/场景编辑器/蓝图编辑器/代码编辑器/AI 面板/撤销/快捷键 | 以上 + ImGui + OpenGL |
| `ge_build` | 打包导出：`BuildConfig`(.gebuild)、`PakArchive`(.gepak)、`BuildPipeline`；16.1 `AssetImport` 导入分级与 `.geimport`、`UpdateChecker` 只读更新检查 | ge_core, ge_resource |
| `GEEditor` | 编辑器可执行文件 | ge_editor 等 + ge_build（测试/导出） |
| `GERuntime` | 独立游戏运行时（不含 editor / ai / ImGui，含 `ge_build` 解包） | ge_core..ge_blueprint, ge_build |

## ADR 记录

- ADR-001（阶段1）：采用 `Application + IModule` 主循环抽象；所有子系统以模块形式注册，`--headless` 下不初始化窗口/GL/音频，渲染走 `NullRenderer`。
- ADR-002（阶段1）：Windows 崩溃转储封装在 `ge::CrashHandler`（实现位于 `platform/`），核心层无平台 API 泄漏。
- ADR-003（阶段1）：日志同时写控制台与文件；headless/agent 模式日志文件为 `logs/agent_<pid>.log`，不覆盖用户日志；内置 200 条环形缓冲供崩溃时落盘。
- ADR-004（阶段9）：蓝图编辑器所有数据修改均封装为 `ICommand` 进入 `UndoStack`；画布交互绘制拆分到 `BlueprintEditorDraw.cpp`，`BlueprintEditor` 本体不依赖 ImGui，可无头单测。
- ADR-005（阶段10）：Lua 代码编辑器以 `CodeEditor` 封装 ImGuiColorTextEdit（经典 `std::regex` 分支，内置 Lua 语言定义），`MultiTabCodeEditor` 负责多标签/保存/热重载/错误跳转；文本编辑以“保存点合并”的 `ScriptEditCommand` 进入全局 `UndoStack`（撤销/重做前先冲刷待提交编辑，关闭标签时清理该文档历史），补全数据仅来自 `LuaApiRegistry`；保存时用 `LuaVM::CheckSyntax` 仅编译不执行以标红错误行并记录 `path:line`，输出面板双击通过 `EditorContext::jumpToScriptLocation` 跳转。
- ADR-006（阶段11）：蓝图↔Lua 互通置于 `ge_blueprint`（依赖 `ge_scripting`，保持单向依赖）：`lua.call` 节点经 `BlueprintLuaRuntime` 调用缓存于 Lua registry 的隔离脚本环境（生命周期绑定 lua_State，关闭安全）；Lua 侧 `ge.run_blueprint` 由 `BlueprintModule` 在 `ScriptModule` 之后注册绑定，`StartWithVariables` 支持启动前变量覆盖与类型强制，延迟流由模块 `OnUpdate` 逐帧 `Tick`；类型转换在 `BlueprintLuaInterop` 中基于 raw Lua C API 实现，Vec2/Vec3 ↔ `{x,y,z}` 表。
- ADR-007（阶段12）：场景编辑器选择与命令均以 Uid/类名+序号解析节点与组件（而非保存裸指针），使 AddNode/RemoveNode/AddComponent 的 Undo/Redo 可安全重建对象；检查器字段实时修改并在交互结束时以 JSON 前后快照提交 `ApplyComponentJson` 单命令；视口为 ImGui DrawList 2D 视图（与渲染器解耦，可在壳内停靠）；12.1 基准作为 `ge_scene` 内的 `Benchmark` 模块经 `--benchmark` 无头执行，阈值只在日志 Warn 不失败。
- ADR-008（阶段13）：预制体实例根保存 `prefab` 路径与 `prefab_base` 基线快照（按子节点索引路径记录可比较节点 JSON）；同步时当前子树与基线对比得出用户覆盖，新模板与基线对比得出模板更新，从而两者互不干扰；同步保留实例根对象/UID 并重建子节点（新 UID）；编辑器以 JSON 快照命令封装同步/断开。模板项目由 `ProjectTemplate` 复制并重写 `project.geproj`、重生成 UID，起始场景由 `SceneModule` 从 `project.geproj` 解析。
- ADR-009（阶段14/14.1）：着色器/材质作为纯数据层放入 `ge_resource/render`（不依赖 ImGui/编辑器，可无头单测）。`.geshader`/`.gemat` 统一带 `format_version` 与迁移链，高版本拒绝、低版本逐级迁移。无 GL 上下文时 `ShaderDefinition::Validate` 做结构校验（`#version`/`void main()`/括号平衡/uniform 声明/参数默认值类型），`GLShaderProgram` 通过 `SDL_GL_GetProcAddress` 动态加载 GL 函数，无上下文只校验不调用 GL、`Handle()==0`。材质参数解析规则：材质值优先并强制转换、缺失用 shader 默认、未知参数忽略并 Warn、非法类型回退默认并 Warn；`MaterialLibrary` 以规范路径为键共享 `shared_ptr` 并支持按路径热重载。
- ADR-010（阶段15/15.1）：AI 核心置于 `ge_ai`，不依赖编辑器/ImGui；编辑器通过 `ai::EditorFacade` 抽象提供选中信息、应用提案（走共享 `UndoStack`）与动作执行，UI 在 `editor/ai_panel`。所有写工具只生成 `AiProposal`（diff + payload），绝不在工具调用中直接改场景/文件；`AgentCore` 同步 `RunTurn` 用于测试，编辑器走异步 `StartTurn`/`PollTurn`：仅 Provider `Chat` 网络 IO 在工作线程（结果经原子标志回主线程），工具执行/提案应用/撤销栈/审计/预算均在主线程，`Cancel()` 可中断。`platform/HttpClient` 将 WinHTTP 隔离在 platform 层（Linux 预留 stub）；`OpenAICompatProvider` 流式解析 SSE 增量并兼容普通 JSON。15.1：超预算拦截不调 Provider；敏感/越界路径在工具与 `ContextBuilder` 双重拦截；审计为 JSON Lines `logs/ai_audit.log`（不记录 Key）；Provider 失败自动降级本地 `MockProvider`；`AgentBridgeServer` 仅监听 `127.0.0.1` 随机端口、Bearer token、默认关闭、写工具仅返回提案。
- ADR-011（阶段16）：打包管线置于 `ge_build`（仅依赖 `ge_core`/`ge_resource`）；`GEEditor` 与 `GERuntime` 分离，`GERuntime` 只链接 core/resource/audio/scene/scripting/blueprint/build，不链接 `ge_editor`/`ge_imgui`/`ge_ai`。`.gepak` 为自描述未压缩归档，条目路径强制工程相对且禁止 `..`/绝对路径，防止解压越界。导出后的**路径重映射**通过运行时解压 pak 到 `<exeDir>/.gepak_cache/<stem>/` 并把该目录设为 `ProjectRoot` 实现，场景/脚本/资源解析代码无需知道 pak 存在；失败时回退临时目录。日志校验 = `BuildPipeline` 隐藏启动导出 exe `--headless --smoke`（platform::RunProcessHidden，CREATE_NO_WINDOW/IDLE/Job Object/超时）并检查退出码 0 与捕获日志中的 `SMOKE PASS`；构建日志 `logs/build_<name>.log` 无论成败均写入。MinGW 导出目录随包复制运行时 DLL 保证可独立运行。
- ADR-012（阶段16.1）：导入向导/更新检查逻辑也在 `ge_build`（可无头测试）；校验按 Error/Warn/Tip 分级，有 Error 时不允许写 `.geimport`；更新检查只读 GET、URL 存 `user_settings.json`、失败仅 Warn 不弹窗；引导状态 `Onboarding` 存 `user_settings.json`（保存时合并 JSON 保留 shortcuts/language/update_url）。平台抽象补充 `platform/Process*`（进程 id/峰值内存/隐藏子进程）与 `platform/GLHeaders.h`，核心/基准/渲染不再直接包含 `windows.h`；CMake 保留 `GE_PLATFORM_LINUX=1` 与 POSIX stub 源文件（Linux 未官方支持）。测试扫描 `src/`（除 `platform/`）拦截任何 Windows API 泄漏。
- ADR-013（阶段18）：AI 服务商预设放在 `ai/AiConfig`（数据驱动：`id/type/base_url/model/api_key_url/requires_key/name_key/desc_key`），`MakeProviderFromPreset` 负责生成配置、`UpsertProvider` 按 id 就地更新并保留 `mock`；连接测试由 `AiRuntime::StartConnectionTest` 在独立工作线程调用 `CreateProvider(...)->TestConnection`，主线程通过 `ConnectionTestState/Message` 轮询并用 `Update()` join 完成线程（析构/Shutdown 也必须 join），保持“网络 IO 不阻塞 UI”红线；AI 面板仅做展示与配置编辑，外部 IDE Bridge 引导收纳在「AI 连接向导」高级区，复制 Endpoint/Token/连接信息，不自动开启。新增桌面平台函数 `platform/Desktop`（`PickFolder`/`RevealInFileManager`/`OpenExternalUrl`）仍只允许在 `platform/` 调用 Win32（IFileOpenDialog/ShellExecuteW）。
- ADR-014（阶段19）：导出向导复用 `BuildPipeline`/`BuildConfig`（不新增打包逻辑分支），UI 只负责收集字段、`NormalizeAndValidate` 与展示 `BuildResult`；`BuildPipeline::ListProjectScenes` 仅扫描 `assets/**/*.gescene`，`DefaultConfigForProject` 在 `project.geproj` 缺省或起始场景不存在时回退到首个场景；成功后写入 `<project>/project.gebuild`（可选开关），下次打开导出窗口自动加载并回填字段；打开输出文件夹/定位日志/复制路径全部经 `platform/Desktop` 抽象且仅在用户点击时调用。
- ADR-015（阶段20）：编辑器图标统一由 `editor/ui/Widgets` 用 `ImDrawList` 矢量绘制（不引字体/SVG 依赖，随 DPI 与 ImGui 字号缩放），按钮样式集中封装为 `IconTextButton`/`IconOnlyButton`；`GodotTheme` 仍为颜色/圆角/间距单一来源且保留原有测试断言兼容；底部新增 `FileManagerPanel`（`panel.file_manager`）仅依赖 `platform/FileSystem`/`platform/Desktop`/`EditorContext` 钩子（`openScriptFile`/`openBlueprintFile`），不直接操作 `SceneModule` 或写工程数据；列表仅扫描当前目录并 0.5s 刷新。
- ADR-016（阶段21）：蓝图编辑器 UI 重写为单一世界坐标系（逻辑单位 × `uiScale` × `zoom`）并将节点尺寸/引脚行高/文字宽度统一由 `NodeMetrics`/`FitFontText` 计算，保证 DPI 与任意缩放下命中框与绘制一致；连线交互改为左键按下输出引脚→松开在输入引脚完成（`AddLink` 仍做类型/重入校验，失败写 `ctx.statusMessage`），节点拖动仅命中真实节点矩形，移动结束时才通过 `SetNodePosition` 入 `UndoStack`，Esc 恢复原位；`openBlueprintFile` 钩子由 `EditorWorkspaceModule` 提供，`BlueprintEditor::LoadFromFile` 重置视图/预览状态。
- ADR-017（阶段22-24）：3D 渲染封装在 `ge_scene` 的 `SceneRenderer`（`src/render/SceneRenderer.h`），以 `RenderScene(scene, view, proj, w, h, ...)` / `RenderToTexture(...)` / 静态 `ComputeSceneCamera` 为后端边界；当前实现为 OpenGL 3.3 Core（动态加载 GL 扩展、无 GL 上下文不调用 GL、可无头单测纯数据部分），光照模型为方向光 + 最多 4 点光源 + 半球环境光 + 高光/边缘/雾/自发光，性能依靠视锥 AABB 剔除、按路径 GPU 网格缓冲缓存、状态复用与 FBO 纹理复用；编辑器 3D 视口（离屏 FBO → ImGui 图像）与 `GERuntime`（默认帧缓冲）共用同一 `SceneRenderer`。Vulkan 迁移被拆为后续阶段：当前离线工具链无 Vulkan-Headers/导入库与 SPIR-V 编译器，且自动化代理不启动 GUI，无法可靠验收 swapchain/ImGui Vulkan 后端；迁移时应保持 `SceneRenderer` 公有接口不变，新增 Vulkan 实现与 SPIR-V 着色器，先 3D 场景再 ImGui 后端并保留 OpenGL 回退。
- ADR-018（阶段25，v0.18.0 质量升级）：`SceneRenderer` 仍为唯一 3D 后端边界，新增内容全部收口在 `ge_scene/render` 内：法线矩阵（`transpose(inverse(mat3(uModel)))`）、`MaterialComponent.albedoTexture` GPU 贴图缓存（按路径复用、热重载按 `pixels.size()` 检测）、PBR 风格 metallic/roughness 系数、透明物体排序后混合（`color.a < 0.999` 判透明）、1024 阴影贴图深度 pass（方向光正交投影 + 3×3 PCF）以及 `.gemat` 自定义材质程序缓存（失败记录 -1 回退内置 lit）。2D 运行时渲染独立为 `SpriteBatchRenderer`（OpenGL 3.3 Core 自建 GL 加载器、5×7 点阵字体图集、世界空间精灵批次 + 屏幕空间 HUD 矩形/文字），HUD 绘制指令先写入 `HudDrawList`（上限 4096，Lua `ge.draw_text/ge.draw_rect` 仅入队），`SceneModule` 渲染顺序固定为 3D → 2D sprites → HUD，非 runtime 模式清空队列。3D 视口拾取为纯数学 `editor/scene_editor/Scene3DPicking`（反投影射线 + slab AABB + 节点局部空间测试，可无头单测）；视口平移 Gizmo 拖拽在松开鼠标时一次性 `CommitTransforms` 入 UndoStack，Esc 恢复原位。`.gepak` 增加可选的 zstd 压缩扩展（pathLen 最高位标记，未压缩条目与旧布局逐字节兼容；仅当条目 ≥64B 且压缩到 <95% 才采用；无 zstd 的构建自动回退未压缩），运行时提取缓存以 `<outDir>/.gepak_stamp`（`<pakSize>:<mtimeMs>`）做命中跳过。音频声部池上限 `kDefaultMaxVoices=32`（超限抢占最旧非循环声部）、`PlayShared` 共享 PCM 缓冲、`Pause/Resume`；Lua 定时器（`ge.after/ge.every/ge.cancel_timer`）与场景切换同一帧内由 `LuaVM::UpdateScene`/`ResetSceneState` 管理，不新增线程。所有新增 C++ 能力都配无头测试（`tests/unit/TestUpgrade018.cpp`），版本号单一来源 `core/Version.h`。
- ADR-019（阶段26，v0.19.0 Vulkan 后端）：新增独立于 OpenGL 的 Vulkan 后端但保持上层边界不变——`IRenderer` 多一个 `VulkanRenderer`（`Application` 按 `--renderer auto|vulkan|opengl` 选择：auto 先建无 GL 上下文的 Vulkan 窗口并 `VulkanContext::Initialize`，失败则销毁窗口回退 GL 并 WARN；显式 `vulkan` 失败即退出）；`VulkanLoader` 通过 `SDL_LoadObject` 动态加载 `vulkan-1.dll`（无导入库、无 `windows.h`），`VulkanContext` 为进程级单例持有 Instance/Device/Swapchain/RenderPass/深度/Framebuffer/同步对象以及上传与离屏辅助，帧生命周期固定为 `BeginFrame`（等栅栏→acquire→开命令缓冲，尺寸/VSync 变化时重建交换链）→ `BeginMainPass`（主通道按 clear 色清屏；阴影 pass 必须在它之前录制）→ 各渲染器录制 → `EndMainPass` → `EndFrame`（submit+present）。坐标统一经列主序 `ToVkClip = S·M` 把 GL 裁剪空间变换到 Vulkan（y 取反、z 0.5z+0.5，`VK_FRONT_FACE_CLOCKWISE`），面剔除/透明/阴影语义与 GL 一致。`SceneRenderer`/`SpriteBatchRenderer` 保留 GL 实现，在 `VulkanContext::IsActive()` 时把调用分派到 `SceneRendererVulkan.cpp`/`SpriteBatchRendererVulkan.cpp`（着色器为 GLSL 450 经 glslang 编译并生成的 `SpirvShaders.h`；描述符 set0 = albedo 采样器 + 阴影采样器 + FrameUbo，push constants 传每物体参数；阴影为 D32 1024²，离屏预览同步渲染并经 `VulkanContext::SetTextureHooks` 注册为 ImGui 纹理，`ge_scene` 不依赖 ImGui）。`EditorShell` 在 Vulkan 窗口下走 `imgui_impl_vulkan`（`IMGUI_IMPL_VULKAN_NO_PROTOTYPES` + `ImGui_ImplVulkan_LoadFunctions(VulkanContext::ResolveFunctionThunk)`）。限制：Vulkan 下 `.geshader` 自定义 GLSL 不编译，`.gemat` 回退内置 lit 但保留 albedo 贴图/tint；`GE_HAVE_VULKAN=0` 时全部 Vulkan 代码编译为空实现。
