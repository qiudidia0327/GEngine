#!/usr/bin/env python3
"""Build the self-contained VeeStudio/GEngine official docs page from docs/*.md.

Run:  python website/build_docs.py
Outputs website/docs.html. Re-run after documentation updates (e.g. 4.0 features).
"""
from __future__ import annotations
import html
import os
import re
import json

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
DOCS = os.path.join(ROOT, "docs")
OUT = os.path.join(ROOT, "website", "docs.html")

# (file, slug, title, category, description)
GROUPS = [
    ("入门", [
        ("README.md", "quickstart", "快速开始", "下载安装、创建第一个工程、认识编辑器与运行游戏。"),
        ("toolchain.md", "toolchain", "工具链与构建", "常规 CMake 构建与无 VS2022 的便携工具链方案。"),
    ]),
    ("创作与编辑器", [
        ("editor_tools.md", "editor_tools", "编辑器工具", "场景、2D/3D 视口、资源导入、更新与平台集成。"),
        ("shortcuts.md", "shortcuts", "快捷键", "对标 Godot 的编辑器快捷键速查。"),
        ("shaders.md", "shaders", "着色器与材质", "自定义 .geshader 与 .gemat 材质系统。"),
        ("particles.md", "particles", "粒子系统", "粒子发射器、生命周期与脚本接口。"),
    ]),
    ("脚本与逻辑", [
        ("lua_api.md", "lua_api", "Lua API 参考", "GEngine Lua 5.4 全部 API、绘制与组件绑定。"),
        ("blueprint_nodes.md", "blueprint_nodes", "蓝图节点参考", "可视化蓝图节点与事件/动作说明。"),
        ("ai_agent.md", "ai_agent", "AI Agent 系统", "AI 助手、工具调用、提案确认与安全设置。"),
    ]),
    ("AI 与自动化", [
        ("MCP使用手册.md", "mcp", "MCP 使用手册", "STDIO / HTTP 两种模式、全部工具与客户端接入。"),
    ]),
    ("性能与架构", [
        ("performance_baseline.md", "performance", "性能基线与基准", "基准场景、阈值与结果解读。"),
        ("horde_stress_report.md", "horde_stress", "万人同屏压力报告", "Dead Grid 同屏僵尸压力测试结果。"),
        ("error_codes.md", "error_codes", "错误码表", "统一错误码与排查入口。"),
        ("coding_style.md", "coding_style", "编码规范", "仓库代码风格与提交约定。"),
    ]),
    ("发布与部署", [
        ("packaging.md", "packaging", "打包与独立运行时", ".gepak、导出配置、独立 GERuntime 与验证。"),
        ("installer.md", "installer", "Windows 安装包", "Setup 向导、组件、MCP 配置与静默安装卸载。"),
    ]),
]

# 4.0 modules: auto-pick known docs if present.
EXTRA_40 = [
    ("animation.md", "animation", "动画编辑器", "时间轴、关键帧、缓动、精灵帧动画与运行时组件。"),
    ("anim_editor.md", "animation", "动画编辑器", "时间轴、关键帧、缓动、精灵帧动画与运行时组件。"),
    ("audio_editor.md", "audio_editor", "音效创作编辑器", "波形合成、包络、音序器、试听与 WAV 导出。"),
    ("sfx.md", "audio_editor", "音效创作编辑器", "波形合成、包络、音序器、试听与 WAV 导出。"),
    ("tilemap.md", "tilemap", "瓦片地图创作器", "图集切片、笔刷、图层、碰撞标记与地图工程文件。"),
    ("tilemap_editor.md", "tilemap", "瓦片地图创作器", "图集切片、笔刷、图层、碰撞标记与地图工程文件。"),
    ("physics3d.md", "physics3d", "3D 物理引擎", "3D 刚体、碰撞体、重力、冲量、射线与 Lua API。"),
    ("physics.md", "physics3d", "3D 物理引擎", "3D 刚体、碰撞体、重力、冲量、射线与 Lua API。"),
    ("lighting.md", "lighting", "实时光照系统", "方向光、点光源、阴影、环境光、曝光与灯光预设。"),
    ("import.md", "import", "资源导入增强", "图片、音频、模型与 Tiled 地图的导入与转码。"),
    ("asset_import.md", "import", "资源导入增强", "图片、音频、模型与 Tiled 地图的导入与转码。"),
    ("cli.md", "cli", "GEngine-CLI", "命令行子命令参考与自动化脚本示例。"),
    ("gui.md", "gui", "GUI 框架", "自研 ECS 驱动 retained-mode UI 框架：布局、控件、HUD 桥接与 Lua ge.gui.* API。"),
    ("profiler.md", "profiler", "线程追踪 Profiler", "帧/线程时间线、逐行归因、热点调用栈与 Chrome Trace 导出。"),
    ("trace.md", "profiler", "线程追踪 Profiler", "帧/线程时间线、逐行归因、热点调用栈与 Chrome Trace 导出。"),
    ("GEngine-CLI.md", "cli", "GEngine-CLI", "命令行子命令参考与自动化脚本示例。"),
]

def read_text(path: str) -> str:
    with open(path, "r", encoding="utf-8-sig", errors="replace") as f:
        return f.read().replace("\r\n", "\n")

def inline_md(text: str) -> str:
    # protect code spans
    codes: list[str] = []
    def keep_code(m):
        codes.append(m.group(1))
        return f"\x00CODE{len(codes)-1}\x00"
    text = re.sub(r"`([^`]+)`", keep_code, text)
    text = html.escape(text)
    # links [text](url) (urls don't contain spaces usually)
    def link(m):
        label, url = m.group(1), m.group(2)
        if url.endswith(".md") and not url.startswith("http") and "/" not in url:
            url = "#" + re.sub(r"[^a-zA-Z0-9_\-]", "_", os.path.splitext(url)[0])
        elif url.endswith(".md") and url.startswith("./"):
            url = "#" + re.sub(r"[^a-zA-Z0-9_\-]", "_", os.path.splitext(url[2:])[0])
        if url.startswith("http://") or url.startswith("https://"):
            return f'<a href="{url}" target="_blank" rel="noopener">{label}</a>'
        return f'<a href="{url}">{label}</a>'
    text = re.sub(r"\[([^\]]+)\]\(([^)\s]+)\)", link, text)
    text = re.sub(r"\*\*([^*]+)\*\*", r"<strong>\1</strong>", text)
    text = re.sub(r"(?<!\*)\*([^*\n]+)\*(?!\*)", r"<em>\1</em>", text)
    for i, c in enumerate(codes):
        text = text.replace(f"\x00CODE{i}\x00", f"<code>{html.escape(c)}</code>")
    return text

def convert_markdown(md: str) -> str:
    lines = md.split("\n")
    out: list[str] = []
    i = 0
    in_code = False
    code_lang = ""
    code_buf: list[str] = []
    para: list[str] = []
    list_stack: list[str] = []
    table_buf: list[str] = []

    def flush_para():
        nonlocal para
        if para:
            out.append("<p>" + inline_md(" ".join(x.strip() for x in para)) + "</p>")
            para = []

    def close_lists():
        while list_stack:
            out.append("</" + list_stack.pop() + ">")

    def flush_table():
        nonlocal table_buf
        if len(table_buf) >= 2:
            rows = [r.strip().strip("|").split("|") for r in table_buf]
            rows = [[c.strip() for c in r] for r in rows]
            sep_idx = None
            for idx, r in enumerate(rows):
                if all(re.match(r"^:?-{2,}:?$", c or "") for c in r):
                    sep_idx = idx
                    break
            html_t = ['<div class="table-wrap"><table>']
            for idx, r in enumerate(rows):
                if sep_idx is not None and idx == sep_idx:
                    continue
                tag = "th" if (sep_idx is not None and idx < sep_idx) else "td"
                html_t.append("<tr>" + "".join(f"<{tag}>{inline_md(c)}</{tag}>" for c in r) + "</tr>")
            html_t.append("</table></div>")
            out.append("".join(html_t))
        elif table_buf:
            out.append("<p>" + inline_md(" ".join(table_buf)) + "</p>")
        table_buf = []

    while i < len(lines):
        line = lines[i]
        # fenced code
        m = re.match(r"^```(\w*)\s*$", line)
        if m:
            if not in_code:
                flush_para(); flush_table(); close_lists()
                in_code = True; code_lang = m.group(1) or ""; code_buf = []
            else:
                in_code = False
                code_html = html.escape("\n".join(code_buf))
                out.append(f'<div class="code-block"><div class="code-head"><span>{html.escape(code_lang or "text")}</span><button class="copy-btn" type="button">复制</button></div><pre><code>{code_html}</code></pre></div>')
            i += 1
            continue
        if in_code:
            code_buf.append(line); i += 1; continue
        if not line.strip():
            flush_para(); flush_table(); close_lists(); i += 1; continue
        # table detection: next line has separator row
        if line.strip().startswith("|") and i + 1 < len(lines) and re.match(r"^\s*\|?\s*:?-{2,}", lines[i+1]):
            flush_para(); close_lists(); table_buf = []
            while i < len(lines) and lines[i].strip().startswith("|"):
                table_buf.append(lines[i]); i += 1
            flush_table(); continue
        # headings
        m = re.match(r"^(#{1,6})\s+(.*)$", line)
        if m:
            flush_para(); flush_table(); close_lists()
            lvl = len(m.group(1)); txt = m.group(2).strip()
            slug = "h-" + re.sub(r"[^a-zA-Z0-9\u4e00-\u9fff]+", "-", txt).strip("-")[:48]
            out.append(f'<h{lvl} id="{slug}">{inline_md(txt)}</h{lvl}>')
            i += 1; continue
        # horizontal rule
        if re.match(r"^\s*([-*_])\s*\1\s*\1[\s\1]*$", line):
            flush_para(); flush_table(); close_lists(); out.append("<hr>"); i += 1; continue
        # blockquote
        if line.startswith(">"):
            flush_para(); flush_table(); close_lists()
            buf = []
            while i < len(lines) and lines[i].startswith(">"):
                buf.append(lines[i].lstrip(">").strip()); i += 1
            out.append("<blockquote>" + inline_md(" ".join(buf)) + "</blockquote>")
            continue
        # list items (allow 2-space indent)
        m = re.match(r"^(\s*)([-*+]|\d+\.)\s+(.*)$", line)
        if m:
            flush_para(); flush_table()
            indent = len(m.group(1)); ordered = m.group(2)[0].isdigit()
            tag = "ol" if ordered else "ul"
            # simple list nesting: close until depth fits
            if not list_stack:
                list_stack.append(tag); out.append(f"<{tag}>")
            elif len(list_stack) == 1 and indent >= 2:
                list_stack.append(tag); out.append(f"<{tag}>")
            elif len(list_stack) > 1 and indent < 2:
                out.append(f"</{list_stack.pop()}>")
            out.append("<li>" + inline_md(m.group(3)) + "</li>")
            i += 1; continue
        # plain text
        if list_stack and not line.startswith(" "):
            close_lists()
        para.append(line); i += 1
    flush_para(); flush_table(); close_lists()
    if in_code:
        out.append("<pre><code>" + html.escape("\n".join(code_buf)) + "</code></pre>")
    return "\n".join(out)

def main():
    docs_data = []
    seen_slugs = set()
    auto_names = {f for _, items in GROUPS for f, *_ in items}
    # discover 4.0 docs
    extra_items = []
    for f, slug, title, desc in EXTRA_40:
        if f in auto_names or slug in seen_slugs:
            continue
        if os.path.exists(os.path.join(DOCS, f)):
            extra_items.append((f, slug, title, desc))
            seen_slugs.add(slug)
    groups = [list(g) for g in GROUPS]
    if extra_items:
        groups.insert(2, ("GEngine 4.1 新功能", extra_items))
    # discover any remaining docs not listed
    listed = {f for _, items in groups for f, *_ in items}
    remaining = []
    for fn in sorted(os.listdir(DOCS)):
        if fn.endswith(".md") and fn not in listed:
            slug = re.sub(r"[^a-zA-Z0-9_\-]", "_", os.path.splitext(fn)[0])
            if slug in seen_slugs: continue
            remaining.append((fn, slug, os.path.splitext(fn)[0], "补充文档"))
            seen_slugs.add(slug)
    if remaining:
        groups.append(("更多文档", remaining))

    for group_title, items in groups:
        for fn, slug, title, desc in items:
            path = os.path.join(ROOT, fn) if fn == "README.md" else os.path.join(DOCS, fn)
            if not os.path.exists(path):
                continue
            md = read_text(path)
            # drop first H1 from body (we render title in header)
            body_html = convert_markdown(md)
            word_count = len(re.sub(r"\s+", "", md))
            docs_data.append({"slug": slug, "file": fn, "title": title, "desc": desc, "group": group_title, "html": body_html, "chars": word_count})

    payload = json.dumps(docs_data, ensure_ascii=False).replace("</", "<\\/")
    sidebar = []
    last_group = None
    for d in docs_data:
        if d["group"] != last_group:
            sidebar.append(f'<div class="nav-group">{html.escape(d["group"])}</div>')
            last_group = d["group"]
        sidebar.append(f'<a class="nav-doc" href="#{d["slug"]}" data-slug="{d["slug"]}"><span>{html.escape(d["title"])}</span><small>{html.escape(d["desc"])}</small></a>')
    sidebar_html = "\n".join(sidebar)

    page = f"""<!DOCTYPE html>
<html lang="zh-CN">
<head>
<meta charset="UTF-8">
<meta name="viewport" content="width=device-width, initial-scale=1.0">
<title>官方文档 · VeeStudio GEngine 4.1</title>
<meta name="description" content="VeeStudio GEngine 官方文档：快速开始、动画/音效/瓦片地图/物理/光照、Lua API、蓝图、AI、MCP、CLI、性能与打包发布。">
<link rel="icon" href="data:image/svg+xml,%3Csvg xmlns='http://www.w3.org/2000/svg' viewBox='0 0 64 64'%3E%3Cdefs%3E%3ClinearGradient id='g' x1='0' y1='0' x2='1' y2='1'%3E%3Cstop offset='0' stop-color='%235eead4'/%3E%3Cstop offset='.5' stop-color='%2360a5fa'/%3E%3Cstop offset='1' stop-color='%23f472b6'/%3E%3C/linearGradient%3E%3C/defs%3E%3Crect width='64' height='64' rx='16' fill='%230b0e1a'/%3E%3Cpath d='M14 18l14 30 8-16 8 16 6-30' fill='none' stroke='url(%23g)' stroke-width='6' stroke-linecap='round' stroke-linejoin='round'/%3E%3C/svg%3E">
<link rel="stylesheet" href="https://miaoda.feishu.cn/fonts/css2?family=Sora:wght@400;600;700;800&family=Noto+Sans+SC:wght@400;500;700;900&family=JetBrains+Mono:wght@400;600&display=swap">
<style>
:root{{--bg:#070912;--bg2:#0b0e1c;--panel:rgba(17,22,42,.78);--line:rgba(255,255,255,.09);--line2:rgba(255,255,255,.17);--text:#f3f5ff;--muted:#9aa4c0;--dim:#6e7896;--cyan:#5eead4;--blue:#60a5fa;--violet:#a78bfa;--pink:#f472b6;--grad:linear-gradient(120deg,#5eead4,#60a5fa 40%,#a78bfa 72%,#f472b6);--font:'Sora','Noto Sans SC',system-ui,'Segoe UI','Microsoft YaHei',sans-serif;--mono:'JetBrains Mono',ui-monospace,Consolas,monospace}}
*{{box-sizing:border-box}} html{{scroll-behavior:smooth}}
body{{margin:0;background:radial-gradient(900px 600px at 85% -5%,rgba(96,165,250,.2),transparent 60%),radial-gradient(700px 500px at 0 30%,rgba(167,139,250,.14),transparent 60%),var(--bg);color:var(--text);font-family:var(--font);line-height:1.7;-webkit-font-smoothing:antialiased}}
a{{color:#8fd8ff;text-decoration:none}} a:hover{{text-decoration:underline}}
.top{{position:sticky;top:0;z-index:30;background:rgba(7,10,20,.82);backdrop-filter:blur(18px);border-bottom:1px solid var(--line)}}
.top-in{{max-width:1380px;margin:0 auto;display:flex;align-items:center;gap:18px;padding:12px 24px}}
.brand{{display:flex;align-items:center;gap:10px;font-weight:800;font-size:17px;color:#fff;text-decoration:none!important}}
.brand svg{{width:32px;height:32px}} .brand small{{font-weight:600;font-size:11px;color:var(--muted);border:1px solid var(--line2);border-radius:99px;padding:2px 8px}}
.search{{margin-left:auto;position:relative;width:min(360px,42vw)}}
.search input{{width:100%;background:rgba(255,255,255,.05);border:1px solid var(--line2);border-radius:11px;color:#fff;padding:9px 13px 9px 36px;font-size:13px;outline:none;font-family:var(--font)}}
.search input:focus{{border-color:rgba(125,211,252,.6);box-shadow:0 0 0 3px rgba(96,165,250,.14)}}
.search svg{{position:absolute;left:11px;top:50%;transform:translateY(-50%);width:15px;height:15px;color:var(--dim)}}
.back{{font-size:13px;color:#cfd7ee;white-space:nowrap;text-decoration:none!important;padding:7px 11px;border:1px solid var(--line);border-radius:9px}}
.layout{{max-width:1380px;margin:0 auto;display:grid;grid-template-columns:290px minmax(0,1fr);gap:0;min-height:calc(100vh - 58px)}}
.sidebar{{border-right:1px solid var(--line);padding:22px 16px 60px;position:sticky;top:58px;height:calc(100vh - 58px);overflow:auto}}
.nav-group{{font-size:11px;letter-spacing:.12em;text-transform:uppercase;color:var(--dim);font-weight:700;margin:20px 10px 8px}}
.nav-group:first-child{{margin-top:0}}
.nav-doc{{display:block;padding:9px 11px;border-radius:10px;border:1px solid transparent;color:#cbd4ee;text-decoration:none!important;margin-bottom:3px;transition:.15s}}
.nav-doc:hover{{background:rgba(255,255,255,.05);border-color:var(--line)}}
.nav-doc.active{{background:linear-gradient(120deg,rgba(94,234,212,.12),rgba(96,165,250,.12),rgba(167,139,250,.12));border-color:rgba(120,170,255,.38);color:#fff}}
.nav-doc span{{display:block;font-size:13.5px;font-weight:600}} .nav-doc small{{display:block;font-size:11px;color:var(--dim);margin-top:2px;line-height:1.45}}
.main{{padding:38px 48px 90px;min-width:0}}
.doc-head{{padding-bottom:22px;border-bottom:1px solid var(--line);margin-bottom:26px}}
.crumb{{font-size:12px;color:var(--cyan);letter-spacing:.08em;margin-bottom:8px;font-weight:600}}
.doc-head h1{{margin:0 0 8px;font-size:clamp(28px,4vw,44px);letter-spacing:-.03em;line-height:1.15}}
.doc-head p{{margin:0;color:var(--muted);font-size:15px}}
.doc-meta{{margin-top:14px;font-size:11.5px;color:var(--dim);font-family:var(--mono)}}
.article{{max-width:860px;font-size:15px;color:#d2d9ef}}
.article h1{{font-size:31px;letter-spacing:-.02em;margin:34px 0 14px}}
.article h2{{font-size:25px;letter-spacing:-.02em;margin:38px 0 14px;padding-top:10px;border-top:1px solid var(--line)}}
.article h3{{font-size:19px;margin:28px 0 10px;color:#f4f6ff}}
.article h4{{font-size:16px;margin:22px 0 8px;color:#e6ebff}}
.article p{{margin:0 0 14px}} .article strong{{color:#fff}}
.article ul,.article ol{{margin:0 0 16px;padding-left:24px}} .article li{{margin:5px 0}}
.article blockquote{{margin:16px 0;padding:12px 16px;border-left:3px solid var(--blue);background:rgba(96,165,250,.08);border-radius:0 10px 10px 0;color:#c8d4f2}}
.article hr{{border:none;border-top:1px solid var(--line);margin:30px 0}}
.article code{{font-family:var(--mono);font-size:.88em;background:rgba(255,255,255,.08);border:1px solid var(--line);border-radius:6px;padding:1px 6px;color:#9fe8ff}}
.code-block{{margin:16px 0 20px;border:1px solid var(--line2);border-radius:14px;overflow:hidden;background:#060912}}
.code-head{{display:flex;align-items:center;justify-content:space-between;padding:8px 13px;background:#0c1121;border-bottom:1px solid var(--line);font-family:var(--mono);font-size:11px;color:var(--dim)}}
.copy-btn{{background:rgba(255,255,255,.07);border:1px solid var(--line2);color:#cfd7ee;border-radius:7px;font-size:11px;padding:3px 9px;cursor:pointer;font-family:var(--font)}}
.copy-btn:hover{{background:rgba(255,255,255,.13)}}
.code-block pre{{margin:0;padding:16px 18px;overflow:auto;font-family:var(--mono);font-size:12.8px;line-height:1.72;color:#cfe0ff}}
.code-block pre code{{background:none;border:none;padding:0;color:inherit;font-size:inherit}}
.table-wrap{{overflow:auto;margin:16px 0 22px;border:1px solid var(--line);border-radius:12px}}
.article table{{border-collapse:collapse;width:100%;font-size:13px;min-width:520px}}
.article th{{text-align:left;padding:10px 13px;background:rgba(255,255,255,.05);color:#fff;font-weight:600;border-bottom:1px solid var(--line)}}
.article td{{padding:9px 13px;border-bottom:1px solid var(--line);vertical-align:top;color:#c6d0ea}}
.article tr:last-child td{{border-bottom:none}}
.empty{{padding:60px 20px;text-align:center;color:var(--dim)}}
.footer-note{{margin-top:50px;padding-top:18px;border-top:1px solid var(--line);font-size:12px;color:var(--dim);max-width:860px}}
.search-results{{position:absolute;top:46px;left:0;right:0;background:#0c1122;border:1px solid var(--line2);border-radius:12px;box-shadow:0 20px 60px rgba(0,0,0,.6);padding:8px;display:none;z-index:40;max-height:360px;overflow:auto}}
.search-results.show{{display:block}}
.sr-item{{display:block;padding:8px 10px;border-radius:8px;color:#d7dff5;font-size:12.5px;cursor:pointer;text-decoration:none!important}}
.sr-item:hover{{background:rgba(255,255,255,.07)}} .sr-item small{{display:block;color:var(--dim);font-size:11px}}
.menu-btn{{display:none;background:rgba(255,255,255,.06);border:1px solid var(--line2);color:#fff;border-radius:9px;padding:7px 10px;cursor:pointer}}
@media(max-width:960px){{.layout{{grid-template-columns:1fr}}.sidebar{{position:fixed;left:0;top:58px;bottom:0;width:290px;background:#080b16;z-index:25;transform:translateX(-100%);transition:.25s;height:auto}}.sidebar.open{{transform:none}}.main{{padding:26px 20px 70px}}.menu-btn{{display:block}}.search{{width:auto;flex:1}}.back{{display:none}}}}
</style>
</head>
<body>
<header class="top"><div class="top-in">
  <button class="menu-btn" id="menuBtn">☰</button>
  <a class="brand" href="index.html"><svg viewBox="0 0 64 64" fill="none"><defs><linearGradient id="lg" x1="0" y1="0" x2="1" y2="1"><stop offset="0" stop-color="#5eead4"/><stop offset=".5" stop-color="#60a5fa"/><stop offset="1" stop-color="#f472b6"/></linearGradient></defs><rect width="64" height="64" rx="17" fill="#0d1226" stroke="rgba(255,255,255,.14)"/><path d="M13 17l14 31 9-18 8 18 7-31" stroke="url(#lg)" stroke-width="5.5" stroke-linecap="round" stroke-linejoin="round"/><circle cx="49" cy="15" r="3" fill="#5eead4"/></svg>VeeStudio <small>GEngine 4.1 文档</small></a>
  <div class="search"><svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2"><circle cx="11" cy="11" r="7"/><path d="M20 20l-4-4"/></svg><input id="searchInput" type="search" placeholder="搜索文档，例如：动画 / MCP / Lua / 导出…" autocomplete="off"><div class="search-results" id="searchResults"></div></div>
  <a class="back" href="index.html">← 返回官网</a>
</div></header>
<div class="layout">
  <aside class="sidebar" id="sidebar">
    {sidebar_html}
  </aside>
  <main class="main">
    <div class="doc-head"><div class="crumb" id="crumb">GEngine 4.1 · 官方文档</div><h1 id="docTitle">快速开始</h1><p id="docDesc"></p><div class="doc-meta" id="docMeta"></div></div>
    <article class="article" id="article"></article>
    <div class="footer-note">VeeStudio · GEngine 4.1.0 官方文档 · 文档内容来自仓库 <code>docs/</code>，随版本持续更新。遇到问题请前往 <a href="index.html#feedback">反馈中心</a> 或 GitHub Issues。</div>
  </main>
</div>
<script>
const DOCS = {payload};
const bySlug = {{}}; DOCS.forEach(d => bySlug[d.slug] = d);
const article = document.getElementById('article'), docTitle = document.getElementById('docTitle'), docDesc = document.getElementById('docDesc'), docMeta = document.getElementById('docMeta'), crumb = document.getElementById('crumb');
function openDoc(slug, push) {{
  let d = bySlug[slug];
  if (!d) {{ const decoded = decodeURIComponent(slug||''); d = bySlug[decoded]; slug = decoded; }}
  if (!d) d = DOCS[0];
  if (!d) {{ article.innerHTML = '<div class="empty">暂无文档</div>'; return; }}
  docTitle.textContent = d.title; docDesc.textContent = d.desc;
  crumb.textContent = d.group + ' / ' + d.file;
  docMeta.textContent = d.chars.toLocaleString('zh-CN') + ' 字 · 来源 docs/' + d.file;
  article.innerHTML = d.html;
  document.querySelectorAll('.nav-doc').forEach(a => a.classList.toggle('active', a.dataset.slug === d.slug));
  document.getElementById('sidebar').classList.remove('open');
  document.title = d.title + ' · VeeStudio GEngine 4.1 文档';
  if (push !== false && location.hash !== '#' + d.slug) history.replaceState(null, '', '#' + d.slug);
  window.scrollTo({{top:0, behavior:'instant'}});
  bindCopyButtons();
}}
function bindCopyButtons() {{
  article.querySelectorAll('.copy-btn').forEach(btn => {{
    btn.onclick = () => {{
      const pre = btn.closest('.code-block').querySelector('pre');
      const text = pre ? pre.innerText : '';
      const done = () => {{ btn.textContent = '已复制 ✓'; setTimeout(() => btn.textContent = '复制', 1400); }};
      if (navigator.clipboard && navigator.clipboard.writeText) navigator.clipboard.writeText(text).then(done).catch(() => fallbackCopy(text, done));
      else fallbackCopy(text, done);
    }};
  }});
}}
function fallbackCopy(text, done) {{
  const ta = document.createElement('textarea'); ta.value = text; ta.style.position='fixed'; ta.style.opacity='0'; document.body.appendChild(ta); ta.select();
  try {{ document.execCommand('copy'); done(); }} catch(e) {{}}
  document.body.removeChild(ta);
}}
document.querySelectorAll('.nav-doc').forEach(a => a.addEventListener('click', e => {{ e.preventDefault(); openDoc(a.dataset.slug); }}));
window.addEventListener('hashchange', () => openDoc(location.hash.slice(1), false));
document.getElementById('menuBtn').addEventListener('click', () => document.getElementById('sidebar').classList.toggle('open'));
// search across docs (title, desc, plain text)
const plain = DOCS.map(d => ({{...d, text: d.html.replace(/<[^>]+>/g, ' ').replace(/\\s+/g, ' ')}}));
const input = document.getElementById('searchInput'), results = document.getElementById('searchResults');
input.addEventListener('input', () => {{
  const q = input.value.trim().toLowerCase();
  if (!q) {{ results.classList.remove('show'); results.innerHTML = ''; return; }}
  const hits = [];
  for (const d of plain) {{
    const inTitle = d.title.toLowerCase().includes(q), inDesc = d.desc.toLowerCase().includes(q);
    const idx = d.text.toLowerCase().indexOf(q);
    if (inTitle || inDesc || idx >= 0) {{
      const snippet = idx >= 0 ? d.text.slice(Math.max(0, idx - 24), idx + 64) : d.desc;
      hits.push({{slug:d.slug, title:d.title, group:d.group, snippet}});
      if (hits.length >= 12) break;
    }}
  }}
  results.innerHTML = hits.length ? hits.map(h => '<a class="sr-item" href="#' + h.slug + '"><b>' + h.title + '</b> <small>' + h.group + ' · ' + h.snippet.replace(/</g,'&lt;') + '…</small></a>').join('') : '<div class="sr-item" style="color:var(--dim)">没有找到相关文档</div>';
  results.classList.add('show');
  results.querySelectorAll('a').forEach(a => a.addEventListener('click', e => {{ e.preventDefault(); openDoc(a.getAttribute('href').slice(1)); results.classList.remove('show'); input.value=''; }}));
}});
document.addEventListener('click', e => {{ if (!e.target.closest('.search')) results.classList.remove('show'); }});
openDoc((location.hash || '#quickstart').slice(1), false);
</script>
</body>
</html>
"""
    with open(OUT, "w", encoding="utf-8", newline="\n") as f:
        f.write(page)
    print(f"docs.html: {len(docs_data)} docs, {len(page)//1024} KB")
    for d in docs_data:
        print("  -", d["slug"], d["file"], d["chars"])

if __name__ == "__main__":
    main()