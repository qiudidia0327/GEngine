# 粒子系统

GEngine 内置固定容量 CPU 粒子池，适合子弹命中、死亡爆散、拾取闪光、枪口火光等 2D 特效。粒子在 C++ 中更新，通过现有 `WorldDrawList` 提交四边形，OpenGL/Vulkan 均支持普通 Alpha 混合和加性混合。

## 基本用法

每帧顺序为：

```lua
-- 1. 生成一次性爆发
ge.particle_burst(x, y, {
  count = 24,
  speed = 5.5,
  speed_jitter = 1.5,
  angle = 0,
  spread = math.pi * 2,
  life = 0.45,
  life_jitter = 0.08,
  size = 0.12,
  end_size = 0.02,
  r = 1.0, g = 0.72, b = 0.22, a = 1.0,
  end_r = 1.0, end_g = 0.35, end_b = 0.05, end_a = 0.0,
  gravity = 0.0,
  damping = 2.4,
  angular_velocity = 3.0,
  additive = true,
})

-- 2. 更新粒子（通常放在 OnUpdate）
ge.particle_update(dt)

-- 3. 提交绘制（通常放在世界绘制阶段）
ge.particle_draw(camera_offset_x, camera_offset_y)
```

使用显式速度时设置 `vx`、`vy`，此时忽略 `angle/speed/spread`。`end_size < 0` 表示保持初始尺寸；`end_a < 0` 表示 RGB 保持初始颜色，只把 Alpha 渐隐到 0。

## 连续发射器

```lua
emitter_id = ge.particle_add_emitter(x, y, {
  rate = 40,
  life = 0.55,
  size = 0.08,
  end_size = 0.01,
  shape = "ring",
  radius = 0.4,
  speed = 2.0,
  speed_jitter = 0.8,
  additive = true,
})

-- 停止发射器
ge.particle_remove_emitter(emitter_id)
```

支持的发射形状：

- `point`：从单点发射。
- `rect`：在 `width × height` 矩形内随机分布。
- `ring`：在 `radius` 圆环上随机分布。

`ge.particle_count()` 返回当前活跃粒子数，`ge.particle_clear()` 清空所有粒子和发射器。

## 容量与性能

默认最大粒子数为 `8192`，可在启动前覆盖：

```powershell
$env:GE_PARTICLES_MAX = "20000"
```

粒子池固定分配；容量已满时，新粒子会覆盖最早的活跃粒子，避免每帧 `new/delete` 或内存持续增长。单帧发射量有上限，大 `dt` 会被钳制，避免卡顿后一次性生成过量粒子；非有限值或非法 `dt` 会被忽略。

无头基准（`NullRenderer`、Lua `os.clock()`、20000 粒子、600 帧）：

| 阶段 | 耗时 |
|---|---:|
| 一次性生成 20000 个粒子 | 4.000 ms |
| 600 帧更新 | 748.000 ms（约 1.247 ms/帧） |
| 提交 20000 条绘制命令 | 2.000 ms |

该数据只包含 CPU 更新和命令提交，不代表真实 GPU 帧时间、draw call 数或显存占用。真实显卡上的表现应使用 `--profile` 或游戏内 FPS/帧耗时面板复测。

## 僵尸肉鸽模板

`GE_PARTICLES_ENGINE=1` 时，`templates/zombie_rogue` 会把子弹命中、死亡爆散、拾取、枪口火光等事件转发到 C++ 粒子系统；未开启时继续使用模板原有 Lua 粒子数组：

```powershell
$env:GE_PARTICLES_ENGINE = "1"
```

## 已知限制

- 当前粒子是无纹理白色四边形，使用顶点色和加性/普通混合；尚未支持粒子贴图、Sprite Sheet、按纹理分组和逐粒子 UV。
- 粒子池满时采用覆盖最旧粒子的策略，不保证所有 `Burst` 都被保留。
- 连续发射器和参数目前主要通过 Lua/代码使用，尚未提供编辑器内粒子系统检查器或可视化发射器编辑。
- Vulkan 加性混合管线已通过编译；首次在带 Vulkan 驱动的机器上运行时，建议同时验证 `--renderer vulkan` 与 `--renderer opengl` 的实际画面。
