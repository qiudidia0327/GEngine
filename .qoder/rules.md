# GEngine 项目规则（自动加载）

> 标语：**游戏引擎，难点消失**
> 本文件由《GEngine_Qoder_完美开发方案 v2.1》第 4.7 / 9 节整理，所有会话必须遵守。

## 一、总则

- 轻量开源节点式游戏引擎，C++17，Windows 优先；渲染 OpenGL 3.3；UI 参考 Godot 4（深色主题）。
- 技术栈：SDL2、Dear ImGui(docking)、ImGuiColorTextEdit、Lua 5.4 + sol2、Box2D 2.4.1、nlohmann/json、stb_image、tinyobjloader、miniaudio、cpp-httplib、WinHTTP、CMake。
- 脚本方案：蓝图可视化 + Lua 脚本，双向互通；内置 Lua 代码编辑器（高亮/补全/错误跳转/热重载）。
- 内置 AI Agent：Provider 可插拔（OpenAI 兼容 / Anthropic / 本机 CLI / 本地 MCP 风格 Bridge）；AI 的所有修改先提案、用户确认、经 UndoStack 执行。
- **一次只做一个阶段的一个子任务**；动手前用简短清单说明改哪些文件、依赖、验证方法；不要一次生成整个引擎。
- 开发顺序：1 底层基座 → 2 无头模式与测试隔离 → 3 资源系统 → 4 节点场景核心 → 5 组件系统 → 6 Lua 绑定层 → 7 蓝图底层 → 8 Godot 风格编辑器外壳 → 9 蓝图编辑器 → 10 内置 Lua 编辑器 → 11 蓝图↔Lua 互通 → 12 场景编辑器 → 13 预制体 → 14 着色器与材质 → 15 AI Agent → 16 打包导出。

## 二、全局强制规则

1. 高内聚低耦合，依赖单向，禁止循环依赖；蓝图/场景/脚本核心不得依赖 editor 或 ImGui。
2. 优先可编译运行，不过度抽象，不提前优化。
3. 错误必须有日志(Info/Warn/Error/Fatal)，禁止静默崩溃；文件/JSON/Lua/网络必须捕获异常。
4. 英文命名，注释适量，遵循编码规范（`docs/coding_style.md`）。
5. 禁止引入清单外重型库；新增依赖先说明用途、许可证、引入方式。
6. 生命周期顺序：Awake → Start → FixedUpdate → Update → Render。
7. UID 用字符串 UUID，全局唯一。
8. 编辑器所有修改（场景/蓝图/脚本）必须支持撤销重做（命令模式）。
9. 热重载仅编辑器模式；打包运行时关闭。
10. 物理固定步长独立于帧更新。
11. 编辑器模式/运行模式双模式；Play 模式锁定场景编辑。
12. 日志同时输出控制台与 logs/ 文件。
13. 输入统一封装，区分按下/保持/抬起。
14. 暴露给 Lua/蓝图/AI 的 API 必须参数校验，非法参数 Warn 并安全返回。
15. 预留粒子、动画、光照、网络联机接口，本阶段不实现。
16. 所有 ImGui 面板颜色/圆角/间距统一取自 GodotTheme，禁止散落硬编码。
17. AI 网络请求必须在工作线程，结果经线程安全队列回主线程；API Key 不进日志、不进 git。
18. AI 的任何写操作只产生提案，用户确认后才执行；外部 Bridge 只监听 127.0.0.1、默认关闭、带 token。
19. Git 纪律：每个子任务一个 commit（格式 `type(scope): 描述`），每完成一个阶段打 tag（v0.1.0 起语义化版本）；禁止 force push 到主分支；改坏时优先 `git reset --hard <tag>` 回滚。`.gitignore` 必须包含 build/、build_agent/、logs/、*.dmp、ai_config.local.json、imgui.ini。
20. 错误处理统一使用 `ge::ErrorCode` 分段码，日志带 `[code]`；Windows 崩溃必须生成 minidump 与崩溃日志，headless 不弹框；日志滚动保留 5 个文件。
21. 测试金字塔：纯逻辑写单元测试，启动流程写 `--headless --smoke`，跨模块写集成测试；所有测试经 `scripts/run_tests_isolated.ps1` 运行，失败返回非零退出码；禁止跳过测试提交。
22. 性能基线：基准场景（1000 节点/100 精灵/200 刚体）用 `--benchmark` 输出 JSON，超阈值在日志 Warn 并更新 `docs/performance_baseline.md`。
23. 兼容性：所有 `.ge*` 文件带 `format_version` 并提供逐级迁移函数；Lua/蓝图 API 带 `api_version`，废弃接口保留一个版本并 Warn，禁止直接删除。
24. 编辑器文案走 `tr("key")` 国际化（默认 zh-CN，预留 en-US）；快捷键集中注册并写入 `docs/shortcuts.md`；新增面板必须注册快捷键与帮助说明。
25. AI 安全与成本：单次/每日 Token 预算可配置，超限停止并提示；`.git/`、`ai_config.local.json`、`*.key`、`*.dmp` 等敏感文件禁止发送给模型；每次 AI 工具调用与提案/应用/拒绝写入 `logs/ai_audit.log`；Provider 失败自动降级到本地 mock 或只读模式。
26. 平台与扩展预留：Windows 专属 API（WinHTTP/Job Object/MiniDump）只允许出现在 `platform/` 与 build 脚本中；核心层通过抽象接口调用；预留 Linux 编译分支；更新检查只读、不自动安装；资源导入必须做 Error/Warn/Tip 分级校验；首次启动提供可跳过的新手引导。

## 三、测试隔离红线（绝对不能让 Qoder 影响用户正常使用电脑，违反即视为错误）

A. **构建只用 build_agent/**：`cmake -B build_agent -S . -DCMAKE_BUILD_TYPE=Debug -DGE_AGENT_MODE=ON`；`cmake --build build_agent --config Debug --parallel 2`。绝不使用、清理、占用用户的 `build/`。
B. **禁止运行图形界面**：不得启动无参数 `GEEditor.exe`、不得 `start` 任何 exe、浏览器、资源管理器。自动化验证只用 `GEEditor.exe --headless --smoke` 或 `scripts/run_tests_isolated.ps1`。
C. **禁止模拟真实键鼠**（SendInput/SendKeys/mouse_event），不截屏，不抢焦点，不全屏，不置顶。
D. 所有子进程**隐藏窗口 + 低优先级**（IDLE/BELOW_NORMAL），禁止弹控制台窗；用 **Job Object** 限额（内存 1GB、CPU 120s、KILL_ON_JOB_CLOSE），超时杀整个进程树。
E. **禁止任何系统级改动**：不装驱动/服务/字体，不写注册表，不改 PATH/环境变量（仅进程内），不请求管理员，不关机重启锁屏，不改代理/防火墙。
F. **网络只绑定 127.0.0.1 随机端口**，不占 80/443/3000/8080，测试不访问外网（AI 用本地 mock）。
G. **只读写仓库内文件**，临时文件 `build_agent/_tmp/` 且结束清理；不碰桌面/文档/下载/AppData。
H. **不杀无关进程**（禁止 `taskkill /IM`、`Stop-Process` 全量、结束 explorer）。
I. agent/headless 模式不弹 MessageBox，日志写 `logs/agent_<pid>.log`，不覆盖用户日志。
J. 每次验证优先 `--headless`；只有用户明确要求才可启动 GUI 给用户自己看。若某测试必须窗口，先停下说明理由并等用户确认，不得擅自运行。

## 四、阶段交付检查单

- [ ] 编译通过（`build_agent/`，无重大警告）
- [ ] 最小测试/演示（无头跑，`scripts/run_tests_isolated.ps1` 全绿）
- [ ] Git 提交（`type(scope): 描述`）
- [ ] 更新 ROADMAP.md / CHANGELOG.md / ARCHITECTURE.md（ADR）
- [ ] 打阶段 tag（`v0.1.0` 起语义化版本）
