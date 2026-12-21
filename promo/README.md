# GEngine 4.0 官方宣传片

时长 03:00、1920×1080 @ 30 fps、H.264 + AAC 立体声。由 VeeStudio 使用 Python（Pillow + NumPy）逐帧程序化渲染，配乐与旁白为原创生成素材，画面素材来自 GEngine 示例工程与编辑器的实机截图。

## 文件说明

| 路径 | 说明 |
| --- | --- |
| `render_trailer.py` | 完整 180 秒分镜与逐帧渲染器，支持 `--preview t1,t2` 输出静帧、`--render --start S --end E --out FILE` 输出片段 |
| `render_parallel.py` | 把 180 秒切成 6 段并行渲染并无损拼接为 `GEngine-4.0-trailer-raw.mp4` |
| `mix_audio.py` | 配乐 + 旁白混音（旁白触发侧链压低配乐），并与原始视频合成为最终成片 |
| `audio/music.m4a` | 180 秒原创纯音乐 |
| `audio/v1.wav` … `v8.wav` | 8 段原创中文旁白 |

> 大型中间产物（`audio/`、`previews/`、`segments/`、`*.mp4`）未纳入 Git 仓库；官网在线版位于 `website/assets/promo/`，1080p 完整版随 GitHub Release 发布。

## 分镜时间轴

| 时间 | 章节 | 内容 |
| --- | --- | --- |
| 00:00 – 00:08 | 序幕 | 晶石在星海中苏醒 |
| 00:08 – 00:24 | Hero | GEngine 4.0 · 创作，自由发生 |
| 00:24 – 00:54.8 | Chapter 01 · 自由创作 | 工作室总览、一站式编辑器 |
| 00:54.8 – 01:01.2 | 创作工具 | 动画编辑器：关键帧、缓动曲线、实时预览 |
| 01:01.2 – 01:07 | 创作工具 | 音效创作编辑器：波形、ADSR、音序器、导出 WAV |
| 01:07 – 01:13 | 创作工具 | 瓦片地图创作器：笔刷、自动图块、多图层、碰撞、地图工程 |
| 01:13 – 01:19 | 创作工具 | 实时光照系统：多点光源、实时阴影、曝光、夜景预设 |
| 01:19 – 01:25.5 | 创作工具 | 3D 物理引擎与全能导入中心 |
| 01:25.5 – 01:28 | Recap | 六项全新创作力 |
| 01:28 – 01:31 | Chapter 03 · 从像素到 3D | 两款完整示例游戏 |
| 01:31 – 01:44.5 | 2D 实机 | 《晶石地牢》PixelRogue（像素肉鸽，全程手动操作） |
| 01:44.5 – 02:00.5 | 3D 实机 | 《晶核突围》AetherBreach（OpenGL 运行时） |
| 02:02 – 02:17 | Chapter 04 · AI 原生 | 行内代码助手 Ctrl+K、MCP 实时对话与状态、通用 STDIO / HTTP |
| 02:17 – 02:30 | 工程能力 | GEngine-CLI 与线程级性能追踪、源码行映射、Chrome Trace |
| 02:30 – 02:47 | Chapter 05 / 终章 | 一个引擎，两个世界 |
| 02:47 – 03:00 | 片尾 | GEngine 4.0 Logo 卡、VeeStudio、MIT Open Source |

## 旁白稿

1. `00:09.6` 每个世界，都始于一个念头。现在，把想象交给 GEngine 4.0。
2. `00:26.2` VeeStudio 出品。轻量、开源，2D 与 3D 一体化的游戏引擎。
3. `00:56.2` 动画编辑器、音效创作、瓦片地图、实时光照与 3D 物理，五项全新创作力，一次到位。
4. `01:39.6` 从《晶石地牢》的像素肉鸽，到《晶核突围》的 3D 射击，完整流程，全部由你亲手掌控。
5. `02:05.5` 把 AI 放到离代码最近的地方。Ctrl 加 K 行内改写，MCP 实时对话与状态，支持任意 STDIO 或 HTTP 客户端。
6. `02:18.8` GEngine CLI 与线程级追踪，把每一毫秒，都看得清清楚楚。
7. `02:34.0` 一个引擎，两个世界。从像素到三维，从第一行代码，到第一个世界。
8. `02:49.6` GEngine 4.0，创作，自由发生。现已开放下载。

## 重新渲染

```powershell
# 1) 预览关键帧（输出到 promo/previews/）
python promo/render_trailer.py --preview 12,60,87,114,134,158,172
# 2) 并行渲染 1080p 原始视频（约 3 分钟，12 核）
python promo/render_parallel.py
# 3) 混入配乐与旁白，输出最终成片
python promo/mix_audio.py promo/GEngine-4.0-Official-Trailer.mp4
```

依赖：Python 3.13、Pillow、NumPy、imageio-ffmpeg；字体使用 Windows 自带微软雅黑、Segoe UI 与 Consolas。