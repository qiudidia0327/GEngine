# CHANGELOG

本项目遵循语义化版本（`v0.1.0` 起），提交遵循 Conventional Commits（`type(scope): 描述`）。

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
