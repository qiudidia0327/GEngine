# 晶核突围（Aether Breach）

用 GEngine 2.8.0 + 本地 MCP 从零制作的完整 3D **第一人称竞技场生存射击**。纯 Lua 游戏逻辑 + `.gescene` 场景 + 8 个 `.geprefab` 预制体；所有瞄准、射击、走位、冲刺与卡片选择均由玩家手动操作，**没有自动瞄准、自动开火或自动演示**。默认使用 **OpenGL** 渲染（无独立显卡驱动也可运行）。

## 运行

- 直接运行导出包：`dist/晶核突围/AetherBreach.exe`（默认 OpenGL）
- 编辑器打开工程：`GEEditor.exe --project projects/AetherBreach`
- 重新生成场景与预制体：`node projects/AetherBreach/tools/gen_scene.js`
- 重新构建导出包：通过 MCP `export_game`（`name=晶核突围`、`executable_name=AetherBreach`、`output_dir=dist/晶核突围`、`compress_pak=true`、`verify_run=true`、`hide_console=true`）

## 操作

| 操作 | 按键 |
| --- | --- |
| 移动 | `W A S D` |
| 视角 | 移动鼠标（方向键微调） |
| 射击（按住连射） | 鼠标左键 |
| 冲刺（短暂无敌，带冷却） | `Space` |
| 暂停 / 继续（释放/捕获鼠标） | `P` / `Esc` |
| 选择补给卡 | `1` / `2` / `3` 或鼠标点击卡片 |
| 结算后快速重开 | `R` |
| 主菜单 | 鼠标点击 / `Enter` 开始 / `D` 难度 / `M` 音效 / `H` 帮助 |

## 完整内容

- **主菜单**：3D 霓虹竞技场实时背景、深色标题铭牌、开始作战 / 操作说明 / 难度（普通·困难）/ 音效开关、最佳战绩、底部键位提示。
- **操作说明页**：完整键位、胜负目标、补给卡、敌人与 BOSS 机制、拾取物说明。
- **第一人称竞技场**：30×30 霓虹蓝紫竞技场、平铺地面、四面外墙与霓虹灯带、4 根角柱、晶核祭坛、远景横梁；1 方向光 + 4 点光源 + 阴影；枪械挂点含枪体、枪管、发光导轨、洋红装饰与枪口闪光。
- **玩家**：HP 100、移动速度 6.0、基础伤害 26、射击间隔 0.16s、弹速 46；冲刺 0.18s / 20m/s / 冷却 1.5s，带短暂无敌帧。
- **敌人**（全部为真实场景预制体实体，带受击飘字、死亡特效与清理）：
  - 蜂群无人机：HP 44，高速贴近后自爆（12 伤害）。
  - 浮游炮台：HP 72，保持距离并发射追踪能量球（10 伤害）。
  - 重装守卫：HP 185，缓慢逼近，近战 20 伤害。
  - BOSS 棱镜巨像：HP 900，三阶段（67% / 34% 血量）；环形弹幕 12 / 16 / 20 发、3 发瞄准齐射、75% / 50% / 25% 血量召唤增援、接触伤害 26。
- **五波敌潮**：W1 5 无人机 → W2 6 无人机 + 2 炮台 → W3 7 + 3 → W4 4 无人机 + 3 炮台 + 2 重装 → W5 棱镜巨像。困难模式：敌人生命 ×1.3、移速 ×1.12、伤害 ×1.25、得分 ×1.5，并额外追加敌人。
- **波次补给三选一**（4 种随机抽 3）：高能弹头（伤害 ×1.25）、超频线圈（射击间隔 ×0.82，下限 0.055s）、复合装甲（生命上限 +25 并回复 30）、跃迁电容（冲刺冷却 ×0.75 并立即重置）。
- **掉落拾取**：击杀 20%（重装 55%）掉落绿色治疗球（+24 HP）或蓝色超能球（+120 分并重置冲刺），靠近自动拾取。
- **HUD**：生命条、冲刺冷却条、波次/难度/剩余敌人、得分/击杀/命中率、BOSS 血条与阶段标签、波次横幅、准星与命中反馈、伤害飘字、受击红边。
- **暂停面板**：继续作战 / 重新开始 / 返回主菜单。
- **失败与胜利结算**：难度、到达波次、击杀数、命中率、用时、最终得分；再来一局 / 返回主菜单。最佳战绩在本次会话内保留。
- **8 个 WAV 音效**：射击、命中、拾取、受伤、波次、死亡、胜利、点击；主菜单可开关。

## 开发中遇到的引擎/API 问题与处理

1. **Lua 5.4 没有 `math.atan2`**：脚本运行到敌人朝向/BOSS 弹幕计算时直接报 `attempt to call a nil value (field 'atan2')`。改为使用 `math.atan(y, x)` 等价调用（Lua 5.4 已移除 `atan2`）。
2. **Lua 局部函数前向引用**：`choose_upgrade` 中引用后文才声明的 `local function start_wave` 会被解析成 nil 全局；改为先 `local start_wave` 声明、后赋值，避免调用时报 `attempt to call a nil value`。
3. **MCP `lua_eval` 不加载场景**：独立无头 Lua 求值时 `ge.get_root()` / `ge.load_scene` 拿不到真实节点与预制体，无法驱动依赖场景的 3D 逻辑测试；改为使用真实场景的 headless 运行（`GEEditor.exe --project ... --headless --frames N`）+ 脚本内 QA 环境变量钩子完成自动化验证。
4. 2D《晶石地牢》阶段发现并修复的两项渲染引擎问题同样惠及本作：`SpriteBatchRenderer` HUD 混合污染 framebuffer alpha（改用 `glBlendFuncSeparate`）与像素贴图默认 `GL_LINEAR`（支持 `nearestFilter` 最近邻采样）。本作 HUD 半透明面板截图因此保持干净不灰白。

## 验证

- **OpenGL 离屏截图（1280×720）**：主菜单、操作说明、战斗、BOSS 战、波次补给三选一、暂停、失败结算、胜利结算全部逐张查看核对，位于 `build_verify/<state>/frame_00030.png`。
- **真实场景 headless 功能测试**（`AB_AUTOTEST=flow`，使用虚拟键鼠驱动真实 `OnUpdate`）：**74 PASS / 0 FAIL**，日志 `build_verify/autotest_flow.log`。覆盖：标题难度/音效/帮助/开始；WASD 移动、鼠标视角、冲刺无敌与冷却；手动按住左键发射与击杀、松开左键不自动开火、过期弹丸清理；拾取回血/加分/重置冲刺；敌弹伤害；四波清场进入升级并三选一（效果生效）；BOSS 生成/弹幕/两阶段召唤增援/击败进入胜利；胜利、暂停、失败各按钮与 `R` 重开；最佳战绩保留。
- **模拟玩家全流程通关**（`AB_AUTOTEST=bot` / `bot_hard`：真实键鼠输入——相对鼠标增量逐帧跟踪瞄准、按住左键、WASD 走位、冲刺躲弹、按卡片键选升级；游戏内无任何自动瞄准/自动开火）：
  - 普通难度：**PASS**，日志 `build_verify/autotest_bot_normal.log`；结算 `victory`、第 5 波、击杀 37、得分 9360、用时 22.1s、1328 帧、剩余 HP 125/125。
  - 困难难度：**PASS**，日志 `build_verify/autotest_bot_hard.log`；结算 `victory`、第 5 波、击杀 46、得分 14380、用时 29.9s、1797 帧、剩余 HP 100/100。
- **MCP `export_game` 导出包**：`projects/AetherBreach/dist/晶核突围/AetherBreach.exe`（约 95.2 MB，已隐藏控制台）+ `AetherBreach.gepak`（23 文件、22 压缩、170,824 字节），`runtime_verified=true`、`runtime_exit_code=0`。
- **导出包默认 OpenGL 启动验证**：不传 `--renderer` 离屏运行 60 帧，日志显示 `Graphics backend selected: OpenGL (requested=opengl)`、`OpenGL context created: 3.3.0 Core Profile`，退出码 **0**；无 QA 环境变量的真实主菜单截图 `build_verify/exported_title/frame_00030.png` 正常。
- 全量引擎单元测试保持 **173/173 PASS**（2D 阶段新增像素贴图最近邻测试后未再改动引擎源码）。

> 开发用 QA 钩子（`AB_SHOT` / `AB_AUTOTEST` 环境变量）仅用于自动化验证与离屏截图，正常启动不会触发；正常游玩时只有玩家输入能控制移动、视角、射击与选卡。