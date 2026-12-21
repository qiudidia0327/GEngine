# ROADMAP

> 每阶段：编译通过（`build_agent/`）→ 最小测试（无头跑绿）→ Git 提交 → 更新本文件/CHANGELOG → 才进入下一阶段。

## 主阶段

- [x] 1 底层基座：SDL 窗口/主循环/输入/日志/时间/数学/随机
- [x] 2 无头模式与测试隔离：`--headless` `--run-tests` `--smoke`、NullRenderer、`run_tests_isolated.ps1`、`.qoder/rules.md`
- [x] 3 资源系统：缓存/引用计数/图片/OBJ/OGG/热重载/异步/降级
- [x] 4 节点场景核心：Node 树/Transform/生命周期/UID/JSON
- [x] 5 组件系统：Component/Sprite/Mesh/Material/Box2D/Audio
- [x] 6 Lua 绑定层：LuaVM、sol2、LuaApiRegistry、异常隔离、示例 `.gelua`
- [x] 7 蓝图底层：图结构/解释 VM/节点注册表/JSON/变量
- [x] 8 Godot 风格编辑器外壳：菜单栏、Dock 布局、工作区切换、Play 控件、GodotTheme、输出面板
- [x] 9 蓝图编辑器：画布/节点库/连线/框选多选/复制粘贴/右键菜单/属性面板/运行预览/撤销重做/`.gebp` 存读
- [x] 10 内置 Lua 脚本编辑器：ImGuiColorTextEdit 封装 CodeEditor、多标签/文件列表、Lua 高亮、行号/当前行/括号匹配/Tab 4 空格、查找替换、Ctrl+Z/Y、LuaApiRegistry 补全弹窗、保存时语法检查标红错误行、输出面板双击跳转、保存后热重载
- [x] 11 互通模块：`lua.call` 节点（蓝图→Lua，环境缓存/多返回值/错误隔离）、`ge.run_blueprint`（Lua→蓝图，变量覆盖/延迟流 Tick）、`BlueprintValue` ↔ Lua 值/表双向类型转换
- [x] 12 场景编辑器：`SceneEditor`（命令式撤销：增删/重命名/拖拽改父/变换/激活/组件增删与 JSON 属性）、层级树（右键菜单/双击重命名/拖拽改父/新建删除）、检查器（名称/变换/脚本路径/组件字段实时编辑+撤销）、2D 视口（网格/坐标轴/节点图形/选中/悬停/框选/Gizmo 移动旋转缩放/网格吸附/中键平移/滚轮缩放/F 聚焦/Home 全览/Delete）、Play 模式锁定编辑
- [x] 13 预制体系统：`.geprefab` 模板存读、实例化（全新 UID/根节点携带 prefab 链接）、基线快照差异识别覆盖、同步（模板变更生效+实例覆盖保留+新子节点重建）、断开连接、场景 JSON 保留 prefab 链接；场景编辑器命令化实例化/同步/断开（可撤销）与层级/检查器入口
- [x] 14 着色器与材质：`.geshader`（`format_version`/`vertex`/`fragment`/类型化 `params`）结构校验与解析、`GLShaderProgram`（`SDL_GL_GetProcAddress` 动态加载 GL，无上下文仅结构校验降级）、`.gemat` 参数绑定（缺失用默认/未知 Warn 忽略/类型强制转换与回退）、`MaterialLibrary` 共享缓存与热重载、`MaterialComponent.materialPath` 与检查器、示例资源与 `docs/shaders.md`
- [x] 15 AI Agent 系统：`ge_ai` 不依赖编辑器（Provider 抽象 + OpenAI 兼容 SSE/WinHTTP + 本地 Mock 可脚本化）、`ToolRegistry` 读工具与提案型写工具（`script.write` diff、`scene.create_node/set_property/add_component`）、`AgentCore` 工具循环（最多5轮，同步/异步工作线程+主线程应用）、`ContextBuilder` 裁剪上下文、`AgentBridgeServer`（cpp-httplib，仅 127.0.0.1 随机端口、Bearer token、/mcp JSON-RPC 与 /mcp/tools）、`AiRuntime` + `EditorFacade`/`AiEditorFacade`（提案经 SceneEditor 命令/文件写命令入 UndoStack）、AI 面板 Dock/工作区（Provider/模型/权限档位/上下文 chips/Diff 预览应用放弃/设置弹窗 Key 掩码/Bridge 开关/停止）、输出面板右键发错给 AI、`ai_config.local.json` 不入库
- [x] 16 打包导出：`.gebuild` 导出配置（`BuildConfig` 校验/存读）、`.gepak` 资源归档（`PakArchive` 路径安全/防穿越/损坏拒绝）、`BuildPipeline` 一键导出（校验起始场景→收集 `project.geproj`+`assets/**`→写 pak→复制 `GERuntime`→MinGW 运行时 DLL 随包→隐藏 `--headless --smoke` 运行与日志校验→`logs/build_<name>.log`）、独立 `GERuntime` 目标（仅 core/resource/audio/scene/scripting/blueprint/build，无 editor/ImGui/AI）、`.gepak` 自动发现/解压与 `ProjectRoot` 路径重映射、CLI `--headless --export <name|file.gebuild>` JSON 摘要、编辑器「项目→导出游戏」对话框、`docs/packaging.md`

## v2.1 增补阶段（穿插进行）

- [x] 1.9 Git 仓库初始化、`.gitignore`、commit/tag 规范
- [x] 2.1 错误码枚举、崩溃 minidump、日志滚动、`docs/error_codes.md`
- [x] 2.2 测试金字塔骨架：`GE_TEST`、smoke、集成测试目录、统一隔离入口
- [x] 8.1 快捷键管理器与 `docs/shortcuts.md`、帮助面板
- [x] 12.1 性能基准场景（1000 节点/100 精灵/200 刚体/2MB 贴图/峰值内存/冷启动）与 `--benchmark` JSON 输出、超阈值 Warn、`docs/performance_baseline.md` 基线文档
- [x] 13.1 两个项目模板 `templates/2d_platformer`（玩家移动/跳跃/金币/示例 Lua/金币预制体）与 `templates/fps_target`（第一人称占位/靶子预制体/计分蓝图事件）、`ProjectTemplate` 复制模板并替换工程名与重新生成 UID、`project.geproj` 起始场景支持、新建工程向导 UI、无头模板夹具测试
- [x] 14.1 `format_version` 迁移链（Prefab/Shader/Material 补齐 `RegisterMigration/ClearMigrations`，与 Scene/Blueprint 一致）、Lua/蓝图 `api_version` 与废弃 Warn（`LuaApiRegistry`/`BlueprintNodeRegistry` 元数据、运行时废弃警告、`TestVersionCompat` 验证）
- [x] 15.1 AI Token 预算（单次/每日、超限拦截提示）、敏感文件禁发（.git/、ai_config.local.json、*.key、*.pem、*.dmp、logs/、agent_bridge_token 与越界路径）、`logs/ai_audit.log` 完整审计（chat/tool_call/proposal/apply/reject/blocked/fallback 等）、Provider 失败自动降级本地 Mock、只读档位兜底、Key 环境变量/本地文件与界面掩码；`docs/ai_agent.md` 与 11 个无头测试
- [x] 16.1 i18n 框架（zh-CN/en-US key 一致性校验、菜单切换语言并持久化）、资源导入向导（`AssetImport` 贴图/OBJ/音频分级 Error/Warn/Tip + `.geimport` 生成、菜单文件→导入资源窗口）、更新检查（`UpdateChecker` 只读 GET、`update_url` 存 `user_settings.json`、失败静默 Warn、不自动安装）、首次启动 5 步新手引导（`Onboarding` 状态存 `user_settings.json`、可跳过/完成/重播）、Linux 平台抽象预留（`platform/Process*`、`HttpClientPosix`、`GLHeaders.h`、核心层无 `windows.h` 泄漏扫描测试、CMake `GE_PLATFORM_LINUX` 预留分支与 POSIX 源文件）；`docs/editor_tools.md`

## 体验增强阶段（v2.2，接续 16 阶段）

- [x] 17 UI 现代化与启动主界面：Windows per-monitor-v2 高 DPI 感知、按物理像素创建窗口与渲染、按 DPI 烘焙字体（常用简体 + zh-CN 文案全字符覆盖，不再出现 `?`，PixelSnapH 清晰渲染）；启动主界面（工程管理器/欢迎页：新建工程模板卡片、打开示例工程、从文件夹打开、最近工程持久化 `user_settings.json`、`--project/--scene` 跳过、`StartEditor.cmd` 双击启动器）；圆角渐变主界面、Logo/标题字体、胶囊式工作区标签、中文运行/暂停/停止按钮、默认停靠布局比例修正；工程切换 `SceneModule::OpenProject` 原地重载场景/资源；文件系统/脚本列表仅扫描 `assets/` 并 1 秒缓存；`scripts/run_editor.ps1`
- [x] 18 AI 助手新手连接向导：`AiProviderPreset` 8 个服务商预设（DeepSeek/通义千问/智谱/Kimi/硅基流动/OpenAI/本地 Ollama/自定义 OpenAI 兼容，含 Key 获取网址/是否需 Key）、`MakeProviderFromPreset`/`UpsertProvider`/`IsUsingMockProvider`；`AiRuntime` 异步连接测试工作线程（不阻塞 UI）；AI 面板离线 Mock 横幅 + 已连接状态条 + 空会话引导 + 3 个快捷提问；浮动「AI 连接向导」窗口（服务商卡片、表单显示/隐藏 Key、获取 Key 页面打开/复制、环境变量高级项、测试连接、保存并启用、Mock 切回）；高级设置收纳权限/上下文/预算/外部 IDE Bridge（Endpoint/Token/连接信息复制与说明）
- [x] 19 导出游戏向导 2.0 + 桌面平台集成：全新导出窗口（平台卡片 Windows x64 可用、Web/Android 灰显预留；起始场景下拉 `BuildPipeline::ListProjectScenes`；可执行名自动清洗与产物预览；输出目录浏览；校验/保存配置；成功结果卡片含文件数/包大小/运行验证/路径与打开输出文件夹/复制路径/定位日志按钮；失败重试）；`DefaultConfigForProject` 场景回退修复；成功后保存 `project.gebuild` 并在下次打开自动读取；`platform/Desktop`（`PickFolder` / `RevealInFileManager` / `OpenExternalUrl`，Win32 实现 + POSIX stub），接入导出向导、欢迎页与新建工程向导
- [x] 20 UI 现代化 2.0 + 底部文件管理器：`editor/ui/Widgets` 矢量图标库（30+ 自绘图标 + DPI 缩放圆角图标按钮）；`GodotTheme` 精修（Tab 选中上边线/Docking 分隔条/Table 配色/圆角间距）；工具栏图标化 Gizmo/胶囊工作区标签/图标化运行控制；场景树图标按钮 + 搜索、文件系统图标行 + 右键操作、检查器/输出美化；底部新 Dock「文件管理器」（路径面包屑/后退/上级/根目录/刷新/过滤；四列列表带图标/大小/时间；双击进入文件夹或打开 `.gelua`/`.gebp`；右键菜单；右侧详情卡与打开脚本/蓝图/定位/复制按钮）
- [x] 21 蓝图编辑器重做与修复：修正节点边框 AddRect 参数顺序、节点命中矩形含引脚行、DPI/字体/缩放统一（消除文字溢出与引脚重叠）、输出标签宽度错位；标准拖拽连线（输出→输入松开即连，兼容高亮/Esc 取消）与点击连线；Space+左键/中键平移、滚轮绕光标缩放、Home/适应视图；阴影/圆角/分类色头部/选中双层高亮/标签截断；全中文界面（节点库搜索/属性按类型编辑/变量管理/预览输出）；空画布提示与一键示例流程；文件系统与文件管理器支持双击/右键打开 `.gebp`
- [x] 22 蓝图视角导航修复：画布输入改为 hovered||active（修复拖拽中丢失输入）；左键拖空白/右键/中键/Space 或 Alt+左键拖拽平移、方向键平移、滚轮与 +/- 缩放、Home 复位，画布底部操作提示（`bp.hint_nav`）
- [x] 23 真 3D 渲染与性能优化：`SceneRenderer`（OpenGL 3.3 Core：方向光 + 4 点光源 + 半球环境光 + 高光/边缘光/雾/自发光、线框网格着色器、网格 GPU 缓冲缓存、视锥 AABB 剔除、FBO 预览复用、渲染统计）；`LightComponent` + `MaterialComponent.emissive`；内置 `cube/plane/sphere.obj` 与生成脚本；`Scene3DViewport`（轨道相机/统计 HUD/坐标轴/选中标记/空场景提示，Scene 工作区自动识别 3D，Play 自动用游戏主相机）；`GERuntime`/`--runtime` 直接 3D 渲染到窗口
- [x] 24 引擎内 3D 游戏「Neon Range」：升级 `templates/fps_target` 为可玩的 3D FPS 打靶场（3D 场景/光源/旋转靶球/预制体，Lua 控制器 WASD+方向键+射击命中+重生+计分日志）；`PlayNeonRange.cmd` 一键启动独立运行时；新增 4 个无头测试（总计 113）

- [x] 25 质量升级与 3D 能力补齐（v0.18.0）：修复确定性 Bug（崩溃处理 VEH、ResourceManager UAF、Lua 生命周期、Physics2D 世界旋转/回写、固定步顺序、版本号统一 0.18.0）；3D 渲染贴图材质（`albedoTexture`）/法线矩阵/metallic-roughness/透明排序/1024 阴影贴图/`.gemat` 自定义材质；2D 运行时 `SpriteBatchRenderer` + HUD（`HudDrawList`、点阵字体、Lua `ge.draw_text/draw_rect`）；Lua API 扩展（组件 usertype、`ge.raycast`、定时器 `after/every/cancel_timer`、`spawn_prefab`、`load_scene`、鼠标捕获/文本输入、音频暂停/主音量）；音频声部池/`PlayShared`/Pause-Resume；AI 写工具 `scene.delete_node`/`scene.remove_component`；`.gepak` zstd 压缩与 `.gepak_stamp` 提取缓存；蓝图玩法节点（数学/输入/场景/音频/时间）；`SpriteAnimationComponent` 帧动画；3D 视口拾取与平移 Gizmo；欢迎页视觉重做；新增 10 个无头测试（总计 123）
- [x] 26 Vulkan 渲染后端迁移（ADR-019，v0.19.0）：`VulkanLoader` 动态加载（SDL_LoadObject，无导入库/无 `windows.h`）+ `VulkanContext`（Instance/Device/Swapchain/RenderPass/深度/Framebuffer/帧同步/交换链重建）+ 8 个 GLSL 450 SPIR-V 着色器内嵌；`SceneRenderer`（lit 贴图光照/阴影/网格/透明）、`SpriteBatchRenderer`（精灵 + HUD 点阵文字）Vulkan 实现与 `VulkanRenderer`；`EditorShell` 接入 `imgui_impl_vulkan` + 3D 视口离屏纹理钩子；`--renderer auto|vulkan|opengl`（默认 auto 优先 Vulkan，失败回退 OpenGL）；CMake 自动探测 `GE_HAVE_VULKAN`；新增 `tests/unit/TestVulkan.cpp`（总计 126）；真实 GPU 呈现需在带 Vulkan 驱动的机器上实测

- [x] 27 2D 僵尸肉鸽模板 `templates/zombie_rogue`（Dead Grid）与万人同屏性能优化：波次刷怪 / 四类僵尸（含 Boss）/ 九张升级卡三选一 / 宝石掉落 / 子弹与粒子 / 贴地血迹；Lua 侧单次空间哈希重建 + `updateZombies` 微优化 + 压实后重建不变量；运行时 `--profile <n>` 分阶段计时；Lua `ge.draw_sheet_batch` 批量精灵绘制（48 字节小端记录，跨语言一次调用）+ `WorldDrawList::DrawSheetBatch` + `SpriteBatchRenderer::DrawWorldSpriteUV` 轴对齐快路径 + 精灵贴图缓存；`ge.clock_ms()`；离屏模式关闭 vsync；`ge_lua` Debug 构建强制 `-O2`；新增 `tests/unit/TestHordeBatch.cpp`（总计 133）；`scripts/zombie_stress.ps1` + `docs/horde_stress_report.md`（1500~10000 僵尸 600 帧实测：10000 僵尸平均 11.56 ms / 86.5 fps，5000 僵尸 5.78 ms / 172.9 fps，Debug 构建）

## 后续候选（未开始）

- [ ] 28 更多 3D 能力：天空盒、阴影级联/软阴影、骨骼动画、3D 物理碰撞（Bullet/Jolt）、3D 视口框选；（已完成：3D 场景射线 ge.raycast3d、3D 视口旋转/缩放 Gizmo、HUD 线段/网格颜色/自发光脚本接口）
