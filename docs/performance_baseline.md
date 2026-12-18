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
