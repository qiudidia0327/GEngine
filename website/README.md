# VeeStudio 官网 · GEngine 4.0

GEngine 4.0.0 的官方门户，单文件 + 本地静态资源，通过 **GitHub Pages** 发布在 `https://qiudidia0327.github.io/GEngine/`（`gh-pages` 分支托管，纯静态无构建依赖）。

## 页面

| 页面 | 说明 | 入口文件 |
| --- | --- | --- |
| 官网首页 | 品牌 Hero、六项新能力、创作工具互动标签、官方宣传片、两款实机游戏画廊、开发者注册、反馈中心、MIT 开源下载 | `index.html` |
| 官方文档中心 | 由 `build_docs.py` 从 `README.md` 与 `docs/*.md` 自动生成，16+ 篇文档，带全文搜索、分组侧栏、锚点目录与主题切换 | `docs.html` |

设计参考 [Gandi 3.0 — 创作，自由发生。](https://gandi.kuke.ink/) 的深色星海、渐变标题、Bento 卡片与克制的动效节奏，主色为青绿 `#5eead4`、紫罗兰 `#8b8cf8` 与琥珀 `#f5c76a`。

## 目录

```
website/
├─ index.html            官网单页（内联 CSS / JS，无构建步骤）
├─ build_docs.py         Markdown → 独立 docs.html 生成器
├─ docs.html             生成产物
└─ assets/
   ├─ img/               主视觉（hero-core / two-worlds / studio-desk）
   ├─ shots/             示例工程与编辑器实机截图
   └─ promo/             720p 在线宣传片（1080p 完整版见 GitHub Release）
```

## 构建与本地预览

```powershell
# 重新生成文档中心（读取仓库根目录 README.md 与 docs/*.md）
python website/build_docs.py
# 本地预览（任选其一）
python -m http.server 8080 --directory website
```

## 发布

官网与文档中心整体托管在 GitHub Pages：

- 线上地址：`https://qiudidia0327.github.io/GEngine/`
- 文档中心：`https://qiudidia0327.github.io/GEngine/docs.html`
- 发布分支：`gh-pages`（内容为 `website/` 目录，含 `.nojekyll`）

更新站点时，在 `main` 分支修改 `website/` 并提交，然后用 `git subtree split --prefix=website -b gh-pages` 重建发布分支并推送：

```powershell
cd D:\engine-poject
git -c http.sslVerify=false push origin main
git subtree split --prefix=website -b gh-pages
git -c http.sslVerify=false push origin gh-pages --force
```

> GitHub Pages 单文件限制 100 MB、仓库建议 < 1 GB；官网静态资源约 15 MB（含 11 MB 720p 在线宣传片），无需构建步骤。

## 免费、无服务器的注册与反馈

| 能力 | 实现 | 成本 |
| --- | --- | --- |
| 开发者注册 | 表单校验 → 生成 `VEE-GE4-000N` 通行证 → 本机 `localStorage` 保存 | 免费 |
| 官网实时人数 | [Abacus](https://abacus.jasoncameron.dev) 公共计数器 `veestudio/gengine4_users`，`GET /hit` 注册 +1，`GET /get` 每 20 秒刷新 | 免费、无需账号与服务器 |
| 反馈中心 | 本机反馈记录 + 计数器 `veestudio/gengine4_feedback` + GitHub Issues 公开列表（GitHub API 只读） | 免费 |
| 社区跟进 | 预填 GitHub Issue 标题/正文，或生成 `mailto:qiudidia@qq.com` 草稿 | 免费 |

同一设备重复提交不会重复计数。若日后需要保存完整注册表单/反馈内容到服务端，只需给页面注入 `window.GE_API_BASE`（例如自建 Cloudflare Worker）并在 `/api/register`、`/api/feedback` 返回 `{count}` 即可，前端会自动切换到服务端模式。

- 联系邮箱：qiudidia@qq.com
- 工作室：VeeStudio · 浙江湖州
- 开源协议：MIT License