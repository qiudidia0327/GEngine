# GEngine 4.1 宣传片 V3（V2 升级版）

剪纸漫画风宣传片，66 秒、1920×1080 @ 30fps、H.264 + AAC 立体声、120 BPM 原创合成配乐。
在 V2 的轻快节奏与纸片漫画视觉基础上，升级为 GEngine 4.1 内容：Fusion UI、ECS 驱动 GUI 框架 `ge.gui`、4.1 新工具箱、可选安装 GEngine-CLI。

## 章节

| 时间 | 内容 |
| --- | --- |
| 00:00 | 开场 · GEngine 4.1 |
| 00:02 | 一个念头 · 为什么做游戏 |
| 00:07 | 做游戏，怎么这么多坑？ |
| 00:11 | Logo 卡 · 今天你想创造什么？ |
| 00:15 | 蓝图 · 拖拽连线写出第一个逻辑 |
| 00:22 | 蓝图 × Lua 双向互通 |
| 00:29 | 全新 Fusion UI（场景 / 2D / 3D / 蓝图 / 脚本 / UI / AI） |
| 00:33 | `ge.gui` ECS 驱动 UI 框架（布局、事件、滚动列表、Lua API） |
| 00:37 | Dead Grid 2D 肉鸽波次生存 · BOOM |
| 00:42 | Neon Range 3D 霓虹靶场 |
| 00:45 | 4.1 新工具箱（动画 / 音效 / 瓦片 / 光照 / 3D 物理 / 导入 / CLI / Profiler） |
| 00:50 | 内置 MCP + 一键打包（安装器可选 GEngine-CLI） |
| 00:56 | 终章 · 游戏引擎，难点消失 |

## 文件

- `GEngine-4.1-Promo-V3.mp4` — 最终成片（66.0s，1980 帧）
- `core3.py` — 纸片漫画风绘图工具库（字体、贴纸、角色、分镜背景等）
- `scenes3_a.py` — 开场 / 灵感 / 痛点墙 / Logo / 蓝图 / 蓝图×Lua
- `scenes3_b.py` — 2D 肉鸽 / 3D 靶场 / MCP 与打包 / 终章
- `scenes3_c.py` — Fusion UI / GUI 框架 / 4.1 工具箱（新增）
- `make_v3.py` — 时间轴、转场、闪白/震动、预览与渲染 CLI
- `make_audio_v3.py` — 纯 NumPy 合成配乐与音效（含 UI 点击、工具箱弹卡音效）
- `render_parallel_v3.py` — 6 路 11 秒并行渲染、拼接、混音
- `audio_v3.wav` — 48kHz 立体声配乐

## 重新生成

```powershell
# 需要 Python + Pillow + NumPy + imageio-ffmpeg
python make_audio_v3.py
python make_v3.py --still 13.5 30.8 32.9 35.1 47.5 60.8
python render_parallel_v3.py
```

成片同时部署在官网：`website/assets/promo/GEngine-4.1-Promo-V3.mp4`。