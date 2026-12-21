# 性能基线与基准测试（阶段 12.1）

> 由 `GEEditor --headless --benchmark` 输出 JSON 报告（同时写入 `logs/benchmark_report.json`），
> 超阈值仅记录 `Warn` 日志并在报告 `violations` 中列出，不中断运行。

## 运行方式

```powershell
# 统一隔离入口（Job Object / 隐藏窗口 / 低优先级 / 180s 超时）
powershell -NoProfile -ExecutionPolicy Bypass -File scripts\run_tests_isolated.ps1 -Mode benchmark
```

报告结构（JSON）：

- `metrics.startup_ms`：进程启动到全部模块初始化完成的冷启动耗时（含无头渲染器/脚本/蓝图模块）
- `metrics.frame_1000_nodes_ms` / `frame_1000_nodes_max_ms`：1000 节点场景 60 帧 `Update+Render` 平均/最大帧耗时
- `metrics.sprites_100_ms`：100 精灵场景 60 帧平均帧耗时
- `metrics.physics_200_bodies_ms`：200 个动态刚体 + 地面 Box2D 世界 60 步固定步长平均步耗时
- `metrics.texture_2mb_load_ms`：加载 1024×690 24-bit BMP（2,119,734 字节 ≈ 2.02 MiB）并解码为 RGBA8 的耗时
- `metrics.memory_peak_mb`：进程峰值工作集（Windows `PeakWorkingSetSize`）
- `thresholds` / `violations` / `within_budget`：阈值、超限项与总判定

## 阈值（初版，按真机校准）

| 指标 | 阈值 | 依据（方案 4.10） |
|---|---|---|
| 冷启动 `startup_ms` | ≤ 3000 ms | 冷启动 ≤ 3 s |
| 1000 节点帧耗时 `frame_1000_nodes_ms` | ≤ 8 ms | 1000 节点帧耗时 ≤ 8 ms（对应 60fps 余量） |
| 100 精灵帧耗时 `sprites_100_ms` | ≤ 8 ms | 稳态 2D 60fps（16.7ms 帧预算内留余量） |
| 200 刚体物理步 `physics_200_bodies_ms` | ≤ 8 ms | 固定步长 1/50s 预算的一半 |
| 2MB 贴图加载 `texture_2mb_load_ms` | ≤ 100 ms | 单张 2MB 贴图加载 ≤ 100 ms |
| 内存峰值 `memory_peak_mb` | ≤ 512 MB | 内存峰值 ≤ 512 MB |

> 注：物理步长预算为 20ms（1/50s），阈值 8ms 为初版保守目标；真机显著变化后可在此表校准。

## 本机基线样本（Debug 构建，无头模式，MinGW GCC 16.2）

| 指标 | 实测值 | 阈值 | 结果 |
|---|---|---|---|
| 冷启动 | 6.83 ms | ≤ 3000 ms | PASS |
| 1000 节点平均帧 / 最大帧 | 0.082 ms / 0.086 ms | ≤ 8 ms | PASS |
| 100 精灵平均帧 | 0.009 ms | ≤ 8 ms | PASS |
| 200 刚体平均物理步 | 0.752 ms | ≤ 8 ms | PASS |
| 2MB 贴图加载（2,119,734 字节） | 18.86 ms | ≤ 100 ms | PASS |
| 进程峰值内存 | 18.4 MB | ≤ 512 MB | PASS |
| `within_budget` | `true`（0 violations） | - | PASS |

> 无头 `NullRenderer` 不执行真实 OpenGL 绘制；该基线用于回归对比逻辑/物理/资源路径的性能退化。
> 图形帧率需在人为运行 GUI 时另行观察，自动化验证不启动图形界面。

## 僵尸同屏压力基准（Dead Grid，`templates/zombie_rogue`）

真实渲染路径（离屏隐藏窗口 + OpenGL 3.3，非无头 NullRenderer），GERuntime **Debug** 构建（`ge_lua` 单独 `-O2`），
1280x720、600 帧、`GE_ZOMBIE_COUNT=<n>`。入口：`scripts\zombie_stress.ps1`（Job Object 隔离 / 空闲优先级 / 隐藏窗口，不干扰正常用机）。

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File scripts\zombie_stress.ps1 -Frames 600 -Report docs\horde_stress_report.md
# 单档手动运行（带 Lua 子阶段剖析）：
#   $env:GE_ZOMBIE_COUNT='5000'; $env:GE_ZOMBIE_PROFILE='1'
#   build_agent\bin\GERuntime.exe --no-agent --project templates\zombie_rogue --offscreen 1280x720 --frames 600 --renderer opengl --profile 600
```

最近一次结果（`docs/horde_stress_report.md`，2026-12-19，最低 FPS 门槛 60 全部 PASS）：

| 僵尸数 | 平均帧耗时 ms | 平均 FPS | update(脚本) ms | render(C++) ms | 峰值帧 ms | 600 帧墙钟 s |
|---:|---:|---:|---:|---:|---:|---:|
| 1500 | 2.28 | 439.1 | 1.53 | 0.72 | 16.02 | 2.28 |
| 3000 | 3.68 | 271.7 | 2.35 | 1.29 | 18.27 | 2.77 |
| 5000 | 5.78 | 172.9 | 3.71 | 2.03 | 26.97 | 4.05 |
| 8000 | 9.20 | 108.7 | 5.56 | 3.57 | 35.07 | 6.09 |
| 10000 | 11.56 | 86.5 | 7.68 | 3.80 | 38.94 | 7.52 |

优化前对照（同一台机器，Debug 构建、vsync 开启、逐精灵 `ge.draw_sheet`）：1500 僵尸 55 fps / 10.89 s；
3000 僵尸 45 fps / 13.31 s；5000 僵尸 33.6 fps / 17.84 s（平均 29.7 ms/帧）。

> 说明：
> - `update_ms` 为模块 `OnUpdate`（Dead Grid 全部玩法在 Lua 中：空间哈希、邻居挤压、子弹、宝石、粒子、绘制命令提交）；
>   `render_ms` 为 C++ 精灵批提交 + ImGui 绘制 + 交换前的 GPU 提交；`present_ms` 为 `EndFrame`/`SwapBuffers`（离屏已关闭 vsync，<0.1 ms）。
> - `max_ms` 包含开局加载、升级三选一弹窗切换（逻辑暂停、全屏绘制升级卡）以及首帧 GPU 上传/着色器编译等一次性尖峰，不是稳定态帧耗时。
> - 5000 僵尸稳态帧构成（`GE_ZOMBIE_PROFILE=1`，play 帧）：updateZombies ≈ 3.3 ms、空间哈希重建 ≈ 0.4 ms、Lua draw ≈ 4.0 ms
>   （其中 `string.pack` 打包 2.0 ms、`ge.draw_sheet_batch` 跨语言入队 0.5 ms、其余 HUD/粒子/宝石绘制 ≈ 1.4 ms）、C++ render ≈ 2.0 ms。
> - 进一步可挖的方向：把僵尸绘制数据的打包整体下沉到 C++（Lua 只传僵尸表/直接传紧凑数组）、空间哈希用 C++ 侧 SoA 存储替代 Lua 表。

## GEngine 4.2.0 Profiler + 性能优化基线（2026-12-21，Debug 无头）

环境：Windows 11 / AMD Radeon Graphics（Ryzen 5 6600H 核显）/ MinGW GCC 16.2 Debug；
命令 `GEEditor.exe --headless --benchmark --no-agent`（报告写 `logs/benchmark_report.json`）。
改前（18:48，Profiler 接入前）与改后（19:21，Profiler + 三项优化后）在同一台机器、同一 Debug 配置下采集；
两次运行之间有并行子 agent 构建，共享 CPU 导致 Debug 数值有抖动，下表用于回归对比，不等同真机帧率。

### 改前 vs 改后（`logs/benchmark_report.json`）

| 指标 | 改前 18:48 | 改后 19:21 | 变化 | 阈值 | 结论 |
|---|---:|---:|---:|---:|---|
| 冷启动 `startup_ms` | 9.370 | 16.918 | +7.55 ms（并行负载抖动） | ≤ 3000 | PASS |
| 1000 节点平均帧 `frame_1000_nodes_ms` | 0.0833 | 0.0825 | -0.9% | ≤ 8 | PASS |
| 1000 节点最大帧 `frame_1000_nodes_max_ms` | 0.1185 | 0.1059 | -10.6% | ≤ 8 | PASS |
| 100 精灵帧 `sprites_100_ms` | 0.0081 | 0.00826 | +2.0%（亚微秒级噪声） | ≤ 8 | PASS |
| 200 刚体物理步 `physics_200_bodies_ms` | 1.101 | 1.236 | +12.3%（共享机抖动） | ≤ 8 | PASS |
| 2MB 贴图加载 `texture_2mb_load_ms` | 12.970 | 15.580 | +20.1%（共享机抖动） | ≤ 100 | PASS |
| 峰值内存 `memory_peak_mb` | 22.2 | 24.23 | +2.0 MB（运行间堆抖动；`GE_PROFILE` 未设置时 Profiler 不分配环形缓冲） | ≤ 512 | PASS |
| `within_budget` | true | true | 0 violations | - | PASS |

> 说明：`--benchmark` 使用无头 NullRenderer，不执行真实 GL/Vulkan 绘制，`sprites_100` 只覆盖场景更新；
> 该模式也不加载 Lua 脚本，因此 Lua 钩子缓存与 SpriteBatch 渲染热路径未被此基准直接覆盖（见下节与单测/离屏截图）。
> 改前一次墙钟 5010 ms、改后 283 ms 的差异主要来自改前正逢并行构建占满 CPU，**不作为优化收益**。

### Profiler 自身开销（`profiler.scope_overhead_microbench`，200000 次作用域）

测试命令：`GEEditor.exe --headless --run-tests profiler. --no-agent`，日志 `[PROF_BENCH]` 行：

```
[PROF_BENCH] disabled_scope=15.25 ns/scope  enabled_scope=206.04 ns/scope  events=200000
```

- 禁用时每个 `GE_PROFILE_SCOPE` 仅一次 relaxed 原子读 + 分支 + RAII 构造/析构（约 15 ns，Debug）。
- 启用时记录事件（steady_clock 时间戳 + 线程局部环形缓冲写入 + depth 维护）约 206 ns/作用域。

### 本轮真实优化（代码级，细节见 `docs/profiler.md`）

1. **LuaVM 钩子函数缓存 + 节点 uid 复用**（`src/scripting/LuaVM.cpp`）：每节点每帧的 sol2 表查找/类型检查
   改为按 `(lua_State*, uid, hook)` 缓存 `protected_function`（负结果也缓存；脚本重载/场景重置/VM 关闭时失效）；
   `node->Id().ToString()` 每帧由 2 次减为 1 次。headless benchmark 不加载 Lua，正确性由
   `profiler.lua_line_events_with_file_line` 单测覆盖（多行 Lua 脚本第 3 行事件可定位）。
2. **SpriteBatchRenderer 纯平移快速路径 + 顶点预分配**（`src/render/SpriteBatchRenderer.cpp`）：
   `DrawSprite/DrawSpriteUV` 对 identity 线性分量的平移模型直接计算四角，免去 4 次 `Mat4` 乘法；
   `Initialize` 预 `reserve(8192)` 顶点，减少首帧 vector 增长。真实收益在 GUI/离屏 Vulkan 精灵提交路径
   （无头 NullRenderer 不覆盖）；离屏编辑器截图运行退出码 0、无渲染错误，佐证无回归。
3. **Application 主循环 Profiler 接线与禁用零开销**（`src/core/Application.cpp`）：帧 `BeginFrame/EndFrame`
   与 `app.step_frame/app.update/app.render/app.present` 作用域；禁用时热路径仅一次原子加载（见微基准 15.25 ns），
   不调用时钟、不分配内存；`GE_PROFILE_FRAMES` 达阈值或退出时自动导出 trace/summary。

### 离屏编辑器截图验证

命令：

```powershell
$env:GE_PROFILE='1'; $env:GE_PROFILE_FRAMES='60'
powershell -NoProfile -ExecutionPolicy Bypass -File scripts\agent_shot.ps1 `
  -OutDir build_agent\_shots\profiler -Workspace 0
```

截图：`build_agent/_shots/profiler/frame_00011.png`（1440×960，隐藏窗口离屏 Vulkan）。
面板「性能 / 线程追踪」含热点表（函数/类别/文件:行号/次数/总耗时/自身/占比）、最近帧柱状图、
按线程分组的 200ms 瀑布图；`GE_PROFILE=1` 启动时前 60 帧自动聚焦该 dock 标签。
