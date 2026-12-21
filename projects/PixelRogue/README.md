# 晶石地牢（PixelCrypt）

用 GEngine 2.8.0 + 本地 MCP 从零重做的完整 2D **像素风肉鸽**（Roguelite）。美术为 256×32 像素图集（纯 Node 脚本生成），音效为 8 个程序化 WAV；所有战斗均由玩家手动完成，**没有自动瞄准、自动开火或自动演示**。

## 运行

- 直接运行导出包：`dist/晶石地牢/PixelRogue.exe`
- 导出包默认使用 **OpenGL**（无显卡驱动也能玩；如需 Vulkan 可加 `--renderer vulkan`）。
- 编辑器打开工程：`GEEditor.exe --project projects/PixelRogue`
- 重新生成像素图集：`node projects/PixelRogue/tools/gen_pixel_assets.js`

## 操作

| 操作 | 按键 |
| --- | --- |
| 移动 | `W A S D` / 方向键 |
| 瞄准 | 鼠标位置 |
| 射击 | 按住鼠标左键 |
| 冲刺（短暂无敌，可升级带伤害） | `Space` / `Shift` |
| 互动（开宝箱 / 下楼梯 / 进传送门） | `E` |
| 暂停 / 继续 | `P` / `Esc` |
| 选职业 / 选升级卡 | `1` / `2` / `3` 或点击卡片 |
| 结算后快速重开 | `R` |

## 完整内容

- **主菜单**：标题与像素吉祥物、开始冒险、操作说明、普通/困难难度切换、音效开关、最佳战绩（最高分/最深层/职业）。
- **三职业**：
  - 铁甲骑士：HP 14、伤害 4、护盾 1、减伤 22%，正面硬刚。
  - 暗影游侠：HP 9、0.20s 极快射速、30% 暴击，灵活走位点射。
  - 星辉法师：HP 9、伤害 5、0.60s 间隔、范围爆炸、法球自带冰冻减速控场。
- **难度**：困难模式敌人生命 ×1.32、移速 ×1.10、伤害 +1、数量 +1、击杀得分 ×1.5。
- **五层程序地牢**：每层 6~9 个随机房间（起点/战斗/秘宝/出口），房间连通由门洞实际穿越判定；第五层最远房间为 BOSS 房。
- **敌人与 BOSS**：史莱姆、蝙蝠、骷髅、幽灵；深渊领主 BOSS 拥有冲撞、召唤小怪、环形弹幕三种招式与独立血条。
- **宝箱房**：按 `E` 开箱获得金币与一次额外强化（三选一）。
- **14 种可叠加升级**：连发、伤害、射速、暴击、生命、护盾、减伤、移速、冲刺伤害、穿透、多重射击、冰冻、吸血、拾取范围等，每次升级弹出三选一卡片。
- **HUD**：血条/护盾/经验/冲刺冷却、楼层与房间状态、小地图（当前/出口/宝箱）、击杀/金币/得分、已获强化图标、BOSS 血条、交互提示与准星。
- **暂停面板**：继续冒险 / 重新开始 / 返回主菜单。
- **失败与通关结算**：职业、层数、击杀、金币、得分、种子；再来一局 / 更换职业 / 返回主菜单。
- **8 个音效**：射击、命中、拾取、受伤、波次、死亡、胜利、点击。

## 本轮开发中发现并修复的引擎问题

1. **HUD 半透明矩形污染帧缓冲 alpha**：`SpriteBatchRenderer` 只用 `glBlendFunc`，半透明 `ge.draw_rect` 会把目标 alpha 降到 0.8 等，导致离屏截图 PNG 整片发灰发白。修复：GL2 结构动态加载 `glBlendFuncSeparate`（无扩展时回退 `glBlendFunc`），普通/加性混合的 RGB 与 A 通道分别设置；`EnsureBlend`、`Begin`、`BeginHud` 统一走 separate blend。已在主菜单/暂停/升级/结算截图中确认完全不透明。
2. **像素图被线性过滤糊掉**：`SpriteBatchRenderer::EnsureTexture` 固定 `GL_LINEAR`。修复：`TextureData` 新增 `nearestFilter`（`Resource.h`，`CopyDataFrom` 同步复制），`ResourceLoaders.cpp` 对路径含 `pixel_` 或 `.pixel.` 的贴图自动设为最近邻；OpenGL 新建与热重载两处按标记使用 `GL_NEAREST`。新增回归测试 `resource.pixel_art_nearest_filter`（全量 173/173 PASS）。

## 验证

- **离屏截图（OpenGL，1280×720）**：主菜单、操作说明、职业选择、战斗房、暂停、升级三选一、失败结算、胜利结算全部逐张核对，位于 `build_verify/<state>/frame_00030.png`。
- **MCP `run_smoke`**：`SMOKE PASS: 60 frames simulated`，输出 `ready (manual combat only, no auto-aim/auto-fire/demo)`。
- **MCP `lua_eval` 功能测试**：标题→职业→战斗；暂停/继续/重开/返回；穿越房门与敌人生成；开宝箱得金币并触发升级三选一；楼梯进入下一层；第五层 BOSS 击杀→传送门→胜利；无输入站桩不会被自动开火（240 帧 0 子弹、HP 正常被敌人消耗）；失败/胜利界面三个按钮全部正确。
- **三职业 + 困难全流程模拟**（模拟真实键鼠走位/瞄准/射击/拾取，不调用游戏内自动逻辑）：
  - 铁甲骑士·普通：通关，得分 5639、击杀 99、11 级、94s。
  - 暗影游侠·普通：通关，得分 5173、击杀 91、11 级、99s。
  - 星辉法师·普通：通关，得分 4238、击杀 73、10 级、88s。
  - 铁甲骑士·困难：通关，得分 7034、击杀 105、12 级、110s。
- **MCP `run_tests`**：全量 **173/173 PASS**（包含新增像素贴图最近邻回归测试）。
- **MCP `export_game` 导出包**：`projects/PixelRogue/dist/晶石地牢/PixelRogue.exe` + `PixelRogue.gepak`（12 文件、10 个压缩、141,053 字节，`runtime_verified=true`）；导出 exe 在**不传 `--renderer`** 的情况下默认 OpenGL 离屏运行 60 帧退出码 **0**，无 QA 环境变量的真实主菜单截图见 `build_verify/exported_title/frame_00030.png`（进入游戏后的战斗/入口营地截图见 `build_verify/exported/frame_00030.png`）。

> 开发用 QA 钩子（`PR_QA` / `PR_SHOT` 环境变量）仅用于自动化验证与离屏截图，正常启动不会触发；`PR_SHOT=combat` 的展示子弹只存在于该截图模式。