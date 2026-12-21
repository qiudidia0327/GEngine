# -*- coding: utf-8 -*-
"""promo v3 scenes B: legacy editor (unused) / zombie / fps / features / finale"""
import math
import random
from PIL import Image, ImageDraw, ImageFont
from core3 import *
from scenes3_a import cursor_arrow


# =====================================================================
# 7 - EDITOR  (30.8 - 38.2)
# =====================================================================
class EditorScene(SceneBase):
    def __init__(self):
        super().__init__(7.4, seed=7)
        self.tabs = ['场景', '2D', '3D', '蓝图', '脚本', 'AI']
        self.tab_cx = [470 + i * 86 for i in range(6)]
        self.clicks = [(1.85, '蓝图'), (3.55, '脚本'), (5.25, '3D')]
        self.logs = [
            ('[editor]', 'EditorShell initialized  ·  workspace ready', INK2, 0.35),
            ('[core]', 'GEngine v0.20  ·  workspace loaded', INK2, 0.72),
            ('[render]', 'SceneRenderer ready  ·  OpenGL 3.3 / Vulkan', INK2, 1.08),
            ('[ai]', 'MCP bridge ready  ·  tools=12  ·  waiting', PURPLE, 1.46),
            ('[script]', 'Lua hot reload: player.gelua compiled (0.8 ms)', GREEN, 2.2),
            ('[build]', 'export cfg: hide_console=true  compress_pak=true', INK2, 2.9),
            ('[run]', 'GE.Runtime.exe --project  (isolated window)', BLUE, 3.9),
            ('[core]', 'frame 1.2 ms · draw calls 38 · entities 5,000', RED, 4.9),
        ]
        self.code = [
            [('-- player.gelua', GREY)],
            [('function ', PURPLE), ('jump_logic', RED), ('()', INK)],
            [('  self:jump', INK), ('(12)', TEAL)],
            [('  ge.', INK), ('play_sfx', RED), ('(', INK), ('"jump"', ORANGE), (')', INK)],
            [('  ge.', INK), ('spawn', RED), ('(', INK), ('"JumpFX"', ORANGE), (')', INK)],
            [('end', PURPLE)],
        ]

    def active_tab(self, tl):
        cur = '2D'
        since = 0.0
        for (ts, name) in self.clicks:
            if tl >= ts:
                cur = name
                since = ts
        return cur, since

    def _vp_2d(self, pd, vx, vy, vw, vh, tl):
        pd.rectangle([vx, vy, vx + vw, vy + vh], fill=(24, 40, 36))
        for gx in range(0, vw, 46):
            pd.line([(vx + gx, vy), (vx + gx, vy + vh)], fill=(46, 78, 66), width=2)
        for gy in range(0, vh, 46):
            pd.line([(vx, vy + gy), (vx + vw, vy + gy)], fill=(46, 78, 66), width=2)
        cxx, cyy = vx + vw / 2, vy + vh / 2
        pd.ellipse([cxx - 168, cyy - 168, cxx + 168, cyy + 168], outline=(120, 190, 110), width=5)
        # zombies ring
        cols = [(170, 230, 90), (110, 210, 90), (240, 150, 70)]
        for i in range(170):
            rnd = random.Random(i * 13 + 5)
            a = rnd.uniform(0, math.tau)
            base_r = 70 + (i % 9) * 17 + math.sin(tl * 2.0 + i) * 12
            rad = min(base_r, 200)
            x = cxx + math.cos(a) * rad * 1.25
            y = cyy + math.sin(a) * rad * 0.62
            rr = 4 + (i % 3) * 1.6
            pd.ellipse([x - rr, y - rr, x + rr, y + rr], fill=cols[i % 3], outline=(16, 30, 24))
        # bullets
        for k in range(4):
            a = tl * 4.2 + k * math.pi / 2
            pd.line([(cxx + math.cos(a) * 26, cyy + math.sin(a) * 26), (cxx + math.cos(a) * 150, cyy + math.sin(a) * 150)], fill=(255, 240, 180), width=5)
        # hero
        pd.ellipse([cxx - 30, cyy - 30, cxx + 30, cyy + 30], fill=SKY, outline=INK, width=4)
        pd.ellipse([cxx - 12, cyy - 12, cxx + 12, cyy + 12], fill=WHITE, outline=INK, width=3)

    def _vp_bp(self, pd, vx, vy, vw, vh, tl):
        pd.rectangle([vx, vy, vx + vw, vy + vh], fill=(252, 248, 238))
        for gx in range(0, vw, 38):
            pd.line([(vx + gx, vy), (vx + gx, vy + vh)], fill=(200, 210, 235), width=1)
        for gy in range(0, vh, 38):
            pd.line([(vx, vy + gy), (vx + vw, vy + gy)], fill=(200, 210, 235), width=1)
        nodes = [(vx + 70, vy + 70, 160, 64, TEAL, 'On Update'), (vx + 370, vy + 170, 170, 64, YEL, 'Branch'),
                 (vx + 670, vy + 80, 170, 64, PINK, 'Emit FX')]
        wires = [(0, 1), (1, 2)]
        for (a, b) in wires:
            x0, y0, w0, h0 = nodes[a][:4]
            x1, y1, w1, h1 = nodes[b][:4]
            p0 = (x0 + w0, y0 + h0 / 2)
            p1 = (x1, y1 + h1 / 2)
            pd.line([p0, ((p0[0] + p1[0]) / 2, p0[1]), ((p0[0] + p1[0]) / 2, p1[1]), p1], fill=INK, width=7, joint='curve')
            f = (tl * 0.8) % 1.0
            qx = lerp(p0[0], p1[0], f)
            qy = lerp(p0[1], p1[1], f) if abs(f - 0.5) > 0.2 else (p0[1] if f < 0.5 else p1[1])
        for (x, y, w, h, col, t) in nodes:
            pd.rounded_rectangle([x + 6, y + 7, x + w + 6, y + h + 7], radius=10, fill=INK)
            pd.rounded_rectangle([x, y, x + w, y + h], radius=10, fill=WHITE, outline=INK, width=4)
            pd.rounded_rectangle([x, y, x + w, y + 26], radius=10, fill=col, outline=INK, width=3)
            pd.rectangle([x, y + 16, x + w, y + 26], fill=col)
            pd.line([(x, y + 26), (x + w, y + 26)], fill=INK, width=3)
            pd.text((x + 14, y + 45), t, font=F('zh_b', 21), fill=INK, anchor='lm')
            pd.ellipse([x - 9, y + h / 2 - 9, x + 9, y + h / 2 + 9], fill=WHITE, outline=INK, width=3)
            pd.ellipse([x + w - 9, y + h / 2 - 9, x + w + 9, y + h / 2 + 9], fill=YEL, outline=INK, width=3)

    def _vp_script(self, pd, vx, vy, vw, vh, tl):
        pd.rectangle([vx, vy, vx + vw, vy + vh], fill=(32, 30, 40))
        fc = F('mono_b', 23)
        cw = fc.getlength('M')
        total = sum(sum(len(t) for t, _ in toks) for toks in self.code)
        n = int(clamp((tl - 0.2) * 46, 0, total))
        y = vy + 86
        left = n
        for li, toks in enumerate(self.code):
            L = sum(len(t) for t, _ in toks)
            if left <= 0:
                break
            pd.text((vx + 22, y), str(li + 1), font=F('mono', 18), fill=(120, 114, 132), anchor='rm')
            if left >= L:
                pd.rectangle([vx + 36, y - 19, vx + 36 + cw * (L + 2), y + 19], fill=(255, 198, 54, 46))
            x = vx + 44
            for tk, col in toks:
                if left <= 0:
                    break
                s = tk[:left]
                left -= len(tk)
                if s:
                    pd.text((x, y), s, font=fc, fill=col, anchor='lm')
                    x += cw * len(s)
            y += 42

    def _vp_3d(self, pd, vx, vy, vw, vh, tl):
        # render into clipped patch, then paste so wireframe never escapes the viewport
        ovx, ovy = vx, vy
        outer = pd
        im = Image.new('RGB', (int(vw), int(vh)), (252, 214, 230))
        pd = ImageDraw.Draw(im, 'RGBA')
        vx, vy = 0, 0
        hy = vy + int(vh * 0.56)
        pd.rectangle([vx, vy, vx + vw, hy], fill=(252, 214, 230))
        # sun
        sx, sr = vx + vw / 2, 150
        pd.chord([sx - sr, hy - sr * 2, sx + sr, hy], 180, 360, fill=YEL, outline=INK, width=5)
        for k in range(1, 6):
            yy = hy - k * 26
            half = math.sqrt(max(0.0, sr * sr - (k * 26) ** 2))
            pd.rectangle([sx - half, yy - 3, sx + half, yy + 3], fill=PINK)
        # floor
        pd.rectangle([vx, hy, vx + vw, vy + vh], fill=(64, 40, 120))
        pd.line([(vx, hy), (vx + vw, hy)], fill=INK, width=6)
        for k in range(-14, 15):
            pd.line([(sx, hy), (sx + k * 130, vy + vh)], fill=(190, 150, 255), width=2)
        for k in range(1, 9):
            yy = hy + (k ** 1.7) * 7
            if yy < vy + vh:
                pd.line([(vx, yy), (vx + vw, yy)], fill=(190, 150, 255), width=2)
        # wireframe cubes
        cubes = [(-0.9, 0.55, SKY), (0.75, 0.5, YEL), (0.05, 1.25, PINK)]
        edges = [(0, 1), (1, 2), (2, 3), (3, 0), (4, 5), (5, 6), (6, 7), (7, 4), (0, 4), (1, 5), (2, 6), (3, 7)]
        for ci, (ox_, oz, col) in enumerate(cubes):
            ca, sa = math.cos(tl * 1.2 + ci), math.sin(tl * 1.2 + ci)
            cb, sb = math.cos(0.5 + ci * 0.2), math.sin(0.5 + ci * 0.2)
            pts = []
            for (dx, dy, dz) in [(-1, -1, -1), (1, -1, -1), (1, 1, -1), (-1, 1, -1), (-1, -1, 1), (1, -1, 1), (1, 1, 1), (-1, 1, 1)]:
                x1 = dx * ca - dz * sa
                z1 = dx * sa + dz * ca
                y2 = dy * cb - z1 * sb
                z2 = dy * sb + z1 * cb
                X = x1 * 0.36 + ox_
                Y = y2 * 0.36 + 0.1 + math.sin(tl * 2.4 + ci) * 0.07
                Z = z2 * 0.36 + oz + 1.6
                f = 480
                px_ = sx + X * f / Z
                py_ = hy + 14 + Y * f / Z
                pts.append((px_, py_))
            for (a, b) in edges:
                pd.line([pts[a], pts[b]], fill=INK, width=7)
                pd.line([pts[a], pts[b]], fill=col, width=3)
        pd.rectangle([0, 0, vw - 1, vh - 1], outline=INK, width=5)
        outer._image.paste(im, (int(ovx), int(ovy)))

    def draw(self, fr, tl):
        fr.img.paste(paper_bg())
        halftone(fr, (0, 0, 340, 280), BLUE, 15, 6, 'radial-in', 140)
        halftone(fr, (1600, 800, 1920, 1080), YEL, 15, 6, 'radial-in', 170)
        act, since = self.active_tab(tl)
        sw = 0.004 * math.sin(tl * 2.4)
        zp = phase(tl, 0.0, 0.45)
        ze = ease_out_quint(zp)
        sc = 1.09 - 0.09 * ze
        ang = 0.028 * (1 - ze) + sw
        tw = 0.0
        for (ts, _n) in self.clicks:
            tw = max(tw, bell(tl, ts, 0.16))

        def T_(pd, x, y, s, f, col, anchor='lm'):
            pd.text((x, y), s, font=f, fill=col, anchor=anchor)

        def cont(pd, ox, oy, ww, hh):
            # window is 1680 x 840 ; local coords = screen - (120, 40)
            # menu bar
            pd.rectangle([ox, oy, ox + ww, oy + 44], fill=(250, 244, 230))
            pd.line([(ox, oy + 44), (ox + ww, oy + 44)], fill=INK, width=4)
            mx = ox + 22
            for m in ['文件', '编辑', '场景', '项目', '调试', '编辑器', 'AI', '帮助']:
                T_(pd, mx, oy + 22, m, F('zh_b', 21), INK, 'lm')
                mx += F('zh_b', 21).getlength(m) + 22
            # toolbar
            pd.rectangle([ox, oy + 44, ox + ww, oy + 104], fill=(240, 232, 214))
            pd.line([(ox, oy + 104), (ox + ww, oy + 104)], fill=INK, width=4)
            for i in range(4):
                bx = ox + 16 + i * 44
                pd.rounded_rectangle([bx, oy + 57, bx + 36, oy + 91], radius=8, fill=WHITE, outline=INK, width=3)
            pd.text((ox + 203, oy + 74), '吸附', font=F('zh', 20), fill=INK2, anchor='mm')
            # tabs
            for i, name in enumerate(self.tabs):
                cx_ = ox + self.tab_cx[i]
                cy_ = oy + 74
                active = (name == act)
                bump = 1.0 + (0.14 * tw if active else 0.0)
                w2, h2 = 76 * bump, 40 * bump
                pd.rounded_rectangle([cx_ - w2 / 2 + 4, cy_ - h2 / 2 + 4, cx_ + w2 / 2 + 4, cy_ + h2 / 2 + 4], radius=10, fill=INK)
                pd.rounded_rectangle([cx_ - w2 / 2, cy_ - h2 / 2, cx_ + w2 / 2, cy_ + h2 / 2], radius=10,
                                     fill=YEL if active else WHITE, outline=INK, width=4)
                pd.text((cx_, cy_ - 1), name, font=F('zh_b', 22), fill=INK, anchor='mm')
            # run buttons
            rx = ox + 1120
            for (bw, col, lab, ic) in ((112, GREEN, '运行', 'play'), (92, WHITE, '暂停', 'pause'), (100, RED, '停止', 'stop')):
                pd.rounded_rectangle([rx + 5, oy + 59, rx + bw + 5, oy + 101], radius=10, fill=INK)
                pd.rounded_rectangle([rx, oy + 54, rx + bw, oy + 96], radius=10, fill=col, outline=INK, width=4)
                icx = rx + 26
                if ic == 'play':
                    pd.polygon([(icx - 8, oy + 63), (icx - 8, oy + 87), (icx + 10, oy + 75)], fill=INK)
                elif ic == 'pause':
                    pd.rectangle([icx - 9, oy + 65, icx - 3, oy + 85], fill=INK)
                    pd.rectangle([icx + 2, oy + 65, icx + 8, oy + 85], fill=INK)
                else:
                    pd.rectangle([icx - 8, oy + 67, icx + 8, oy + 83], fill=WHITE)
                pd.text((rx + bw / 2 + 14, oy + 74), lab, font=F('zh_b', 21), fill=INK, anchor='mm')
                rx += bw + 14
            # left panel
            pd.rectangle([ox, oy + 104, ox + 256, oy + 798], fill=(250, 243, 228))
            pd.line([(ox + 256, oy + 104), (ox + 256, oy + 798)], fill=INK, width=4)
            pd.line([(ox, oy + 148), (ox + 256, oy + 148)], fill=INK, width=3)
            pd.rounded_rectangle([ox + 12, oy + 116, ox + 16, oy + 140], radius=2, fill=RED)
            T_(pd, ox + 26, oy + 128, '场景树', F('zh_b', 22), INK)
            for (bx, s) in ((14, '＋ 新建节点'), (104, '预置体')):
                pd.rounded_rectangle([ox + bx, oy + 158, ox + bx + 92, oy + 190], radius=8, fill=WHITE, outline=INK, width=3)
                pd.text((ox + bx + 46, oy + 174), s, font=F('zh', 17), fill=INK, anchor='mm')
            pd.rounded_rectangle([ox + 12, oy + 200, ox + 244, oy + 232], radius=8, fill=WHITE, outline=INK, width=3)
            T_(pd, ox + 24, oy + 216, '搜索节点…', F('zh', 17), GREY)
            tree = ['Main', 'Player', 'Camera2D', 'Arena', 'ZombieSpawner', 'HUD', 'BurstFX']
            for i, s in enumerate(tree):
                y = oy + 258 + i * 36
                if s == 'Player':
                    pd.rounded_rectangle([ox + 8, y - 15, ox + 246, y + 15], radius=8, fill=with_a(YEL, 0.75), outline=INK, width=3)
                if i == 0:
                    pd.polygon([(ox + 16, y - 6), (ox + 16, y + 6), (ox + 27, y)], fill=INK)
                T_(pd, ox + (40 if i == 0 else 30 + (i > 0) * 14), y, s, F('zh_b' if i == 0 or s == 'Player' else 'zh', 21), INK)
            pd.line([(ox, oy + 516), (ox + 256, oy + 516)], fill=INK, width=3)
            pd.rounded_rectangle([ox + 12, oy + 528, ox + 16, oy + 552], radius=2, fill=BLUE)
            T_(pd, ox + 26, oy + 540, '文件系统', F('zh_b', 22), INK)
            files = [('main.gescene', BLUE), ('player.gelua', PURPLE), ('zombie.gelua', PURPLE), ('hud.gelua', PURPLE), ('burst.geparticle', PINK), ('arena_tile.png', TEAL)]
            for i, (s, col) in enumerate(files):
                y = oy + 576 + i * 36
                pd.rounded_rectangle([ox + 20, y - 10, ox + 38, y + 10], radius=4, fill=col, outline=INK, width=3)
                T_(pd, ox + 50, y, s, F('mono_b', 19), INK)
            # ---- viewport
            vx, vy, vw, vh = ox + 282, oy + 122, 928, 428
            va = smooth(phase(tl, since, 0.22)) if since > 0 else 1.0
            if act == '2D':
                self._vp_2d(pd, vx, vy, vw, vh, tl)
            elif act == '3D':
                self._vp_3d(pd, vx, vy, vw, vh, tl)
            elif act == '蓝图':
                self._vp_bp(pd, vx, vy, vw, vh, tl)
            elif act == '脚本':
                self._vp_script(pd, vx, vy, vw, vh, tl)
            else:
                pd.rectangle([vx, vy, vx + vw, vy + vh], fill=(250, 244, 230))
                T_(pd, vx + vw / 2, vy + vh / 2, 'AI 助手 · 输入你的想法…', F('zh_b', 30), INK2, 'mm')
            pd.rectangle([vx, vy, vx + vw, vy + vh], outline=INK, width=5)
            # tab name chip in viewport
            pd.rounded_rectangle([vx + 14, vy + 14, vx + 14 + 30 + F('zh_b', 20).getlength(act), vy + 52], radius=9, fill=WHITE, outline=INK, width=3)
            T_(pd, vx + 28, vy + 33, act + (' 视图' if act in ('2D', '3D') else ''), F('zh_b', 20), INK)
            pd.text((vx + vw - 16, vy + 33), 'OpenGL 3.3  ·  Vulkan', font=F('mono', 17), fill=INK2, anchor='rm')
            # flash on tab switch
            if since > 0 and tl - since < 0.2:
                fl = 1 - (tl - since) / 0.2
                pd.rectangle([vx, vy, vx + vw, vy + vh], fill=(255, 255, 255, int(120 * fl)))
            # ---- inspector
            ix, iy, iw, ih = ox + 1220, oy + 122, 460, 676
            pd.rectangle([ix, iy, ix + iw, iy + ih], fill=(250, 243, 228), outline=INK, width=5)
            pd.rectangle([ix, iy, ix + iw, iy + 52], fill=(240, 232, 214))
            pd.line([(ix, iy + 52), (ix + iw, iy + 52)], fill=INK, width=4)
            T_(pd, ix + 18, iy + 26, '检查器', F('zh_b', 23), INK)
            T_(pd, ix + 110, iy + 26, 'AI 助手', F('zh', 21), INK2)
            pd.line([(ix + 96, iy + 6), (ix + 96, iy + 48)], fill=INK, width=3)
            node_name = {'2D': 'Player', '3D': 'World3D', '蓝图': 'JumpFX', '脚本': 'player.gelua', 'AI': 'Agent', '场景': 'Main'}.get(act, 'Player')
            T_(pd, ix + 20, iy + 84, node_name, F('zh_b', 28), INK)
            pd.rounded_rectangle([ix + 330, iy + 68, ix + iw - 20, iy + 100], radius=16, fill=SKY, outline=INK, width=3)
            pd.text((ix + 330 + (iw - 350) / 2, iy + 84), 'Node2D', font=F('mono_b', 18), fill=INK, anchor='mm')
            pd.line([(ix, iy + 116), (ix + iw, iy + 116)], fill=INK, width=3)
            T_(pd, ix + 20, iy + 144, 'Transform', F('zh_b', 22), INK)
            rows = [('X', 120 + int(math.sin(tl * 1.5) * 8)), ('Y', 343), ('旋转', int(sin_(tl) * 0))]
            for k, (lab, val) in enumerate(rows):
                y = iy + 180 + k * 44
                T_(pd, ix + 24, y, lab, F('zh', 20), INK2)
                pd.rounded_rectangle([ix + 92, y - 16, ix + 322, y + 16], radius=8, fill=WHITE, outline=INK, width=3)
                pd.rounded_rectangle([ix + 98, y - 10, ix + 98 + 60 + (val % 50), y + 10], radius=5, fill=with_a(SKY, 0.7))
                pd.text((ix + 314, y), str(val), font=F('mono_b', 19), fill=INK, anchor='rm')
            pd.line([(ix, iy + 312), (ix + iw, iy + 312)], fill=INK, width=3)
            T_(pd, ix + 20, iy + 340, '物理 · PhysicsBody2D', F('zh_b', 22), INK)
            for k, (lab, val, col) in enumerate([('速度', 220, SKY), ('生命', 100, GREEN), ('伤害', 24, RED)]):
                y = iy + 378 + k * 42
                T_(pd, ix + 24, y, lab, F('zh', 20), INK2)
                frac = {'速度': 0.72, '生命': 0.5 + 0.48 * abs(math.sin(tl * 1.8)), '伤害': 0.34}[lab]
                frac = clamp(frac)
                pd.rounded_rectangle([ix + 92, y - 14, ix + 322, y + 14], radius=8, fill=WHITE, outline=INK, width=3)
                pd.rounded_rectangle([ix + 96, y - 10, ix + 96 + 222 * frac, y + 10], radius=5, fill=col)
                pd.text((ix + 410, y), str(val), font=F('mono_b', 19), fill=INK, anchor='rm')
            pd.line([(ix, iy + 512), (ix + iw, iy + 512)], fill=INK, width=3)
            T_(pd, ix + 20, iy + 538, '组件', F('zh_b', 22), INK)
            comps = ['Sprite2D', 'Collider2D · Box2D', 'Script · player.gelua', 'GEBehavior · chase']
            for k, s in enumerate(comps):
                y = iy + 572 + k * 36
                pd.rounded_rectangle([ix + 20, y - 13, ix + iw - 20, y + 13], radius=7, fill=WHITE, outline=INK, width=2)
                pd.rounded_rectangle([ix + 30, y - 7, ix + 44, y + 7], radius=3, fill=[TEAL, BLUE, PURPLE, ORANGE][k], outline=INK, width=2)
                T_(pd, ix + 54, y, s, F('zh', 19), INK)
            # AI box
            pd.rounded_rectangle([ix + 16, iy + ih - 62, ix + iw - 16, iy + ih - 14], radius=10, fill=GREEN, outline=INK, width=4)
            pr = 9 + 4 * (0.5 + 0.5 * math.sin(tl * 6))
            pd.ellipse([ix + 34 - pr, iy + ih - 38 - pr, ix + 34 + pr, iy + ih - 38 + pr], fill=WHITE, outline=INK, width=3)
            T_(pd, ix + 58, iy + ih - 38, 'AI 助手 · MCP 已连接  (12 tools)', F('zh_b', 21), INK)
            # ---- log panel
            lx0, ly0, lw, lh = ox + 282, oy + 566, 928, 232
            pd.rectangle([lx0, ly0, lx0 + lw, ly0 + lh], fill=(250, 243, 228), outline=INK, width=5)
            pd.rectangle([lx0, ly0, lx0 + lw, ly0 + 40], fill=(240, 232, 214))
            pd.line([(lx0, ly0 + 40), (lx0 + lw, ly0 + 40)], fill=INK, width=4)
            for i, s in enumerate(['输出', '文件管理器', '错误/调试', '资源加载', '搜索']):
                xx = lx0 + 20 + i * 96
                if i == 0:
                    pd.rounded_rectangle([xx - 8, ly0 + 6, xx + 44, ly0 + 34], radius=6, fill=YEL, outline=INK, width=3)
                T_(pd, xx, ly0 + 20, s, F('zh_b' if i == 0 else 'zh', 18), INK)
            shown = [lg for lg in self.logs if tl >= lg[3]]
            vis = shown[-4:]
            for k, (tag, msg, col, _) in enumerate(vis):
                y = ly0 + 68 + k * 40
                pd.text((lx0 + 20, y), tag, font=F('mono_b', 19), fill=col if col in (PURPLE, GREEN, RED, BLUE) else INK2, anchor='lm')
                pd.text((lx0 + 118, y), msg, font=F('mono', 19), fill=INK, anchor='lm')
            # status bar
            pd.rectangle([ox, oy + 798, ox + ww, oy + hh], fill=INK)
            T_(pd, ox + 20, oy + 820, '● 已停止    帧率 0    节点数 7    选中: %s' % node_name, F('zh', 18), (240, 232, 214))
            pd.text((ox + ww - 20, oy + 820), 'GEngine v0.20  ·  开源免费', font=F('zh_b', 18), fill=YEL, anchor='rm')

        wp = phase(tl, 0.0, 0.3)
        if wp > 0:
            stamp(fr, 960, 452, 1680, 840, ang=ang, fill=WHITE, r=26, sh=16, scale=sc, alpha=smooth(wp * 2.5), content_fn=cont, ow=6)
        # cursor moving between tabs and clicking
        def tab_abs(name):
            i = self.tabs.index(name)
            return (120 + self.tab_cx[i] + 10, 40 + 74 + 16)
        if tl > 0.62:
            # path: start near 2D -> 蓝图@1.85 -> 脚本@3.55 -> 3D@5.25
            keys = [(0.62, '2D'), (1.55, '2D'), (1.85, '蓝图'), (3.25, '蓝图'), (3.55, '脚本'), (4.95, '脚本'), (5.25, '3D'), (7.4, '3D')]
            pos = tab_abs(keys[0][1])
            for k in range(len(keys) - 1):
                t0_, n0 = keys[k]
                t1_, n1 = keys[k + 1]
                if tl >= t0_:
                    p = ease_io(phase(tl, t0_, max(0.01, t1_ - t0_)))
                    a_, b_ = tab_abs(n0), tab_abs(n1)
                    pos = (lerp(a_[0], b_[0], p) + (40 if n0 != n1 else 0) * math.sin(p * math.pi),
                           lerp(a_[1], b_[1], p) - 26 * math.sin(p * math.pi))
                    if n0 == n1:
                        pos = (a_[0] + 8 * math.sin(tl * 3), a_[1] + 6 * math.cos(tl * 2.4))
            press = 0.0
            for (ts, _n) in self.clicks:
                press = max(press, bell(tl, ts, 0.12))
                pr = phase(tl, ts, 0.34)
                if 0 < pr < 1:
                    tx, ty = tab_abs(_n)
                    rr = 30 + 90 * ease_out(pr)
                    fr.d.ellipse([tx - rr, ty - rr, tx + rr, ty + rr], outline=with_a(RED, 1 - pr), width=6)
                    sb_ = 34 * bell(tl, ts, 0.18)
                    if sb_ > 1:
                        starburst(fr, tx + 30, ty - 24, sb_, sb_ * 0.5, YEL, rot=ts, n=8, ow=4, shadow=4, seed=3)
            cursor_arrow(fr, pos[0] - press * 5, pos[1] - press * 5, 1.45, ang=0.0)
        # mascot peeking top-right
        mp = phase(tl, 0.3, 0.4)
        if mp > 0:
            e = ease_elastic(mp)
            mascot(fr, 1712, 72 + math.sin(tl * 3) * 4, 92 * (0.4 + 0.6 * e), tl, pose='wave' if tl > 0.9 else 'idle', look=(-0.6, 0.5))
        # caption
        pop_text(fr, (960, 950), '像 Godot 一样顺手。', F('zh_b', 88), INK, tl, 0.75, per=0.04, dur=0.34,
                 shadow=(150, 140, 120), sh=(5, 6), bounce=0.45, bounce_amp=4.0)
        sp = phase(tl, 1.35, 0.4)
        if sp > 0:
            highlighter(fr, 250, 1670, 1026, 40, SKY, sp, 0.75, 14)
            text(fr, (960, 1022), '场景树  ·  检查器  ·  资源面板  ·  内置代码编辑器  ·  蓝图工作区  ·  2D / 3D / 脚本一键切换', F('zh', 31), INK, alpha=smooth(sp * 1.5))


def sin_(t):
    return math.sin(t)


# =====================================================================
# 8 - ZOMBIE PRESSURE TEST  (38.2 - 42.8)
# =====================================================================
class ZombieScene(SceneBase):
    def __init__(self):
        super().__init__(4.6, seed=8)
        self.TN = 3.40
        r = random.Random(88)
        self.z = []
        for i in range(250):
            self.z.append(dict(a=r.uniform(0, math.tau), r0=r.uniform(0.86, 1.05), kind=i % 11, dead=r.uniform(0.35, self.TN - 0.05),
                               size=r.uniform(7.5, 13), twist=r.uniform(-1, 1)))
        self.splats = []
        # precompute splats from kills
        for i, zz in enumerate(self.z):
            rr = random.Random(i * 3 + 1)
            self.splats.append([(rr.uniform(-1, 1) * 210, rr.uniform(-1, 1) * 210, rr.uniform(12, 26), [LIME, GREEN, YEL, ORANGE, RED][i % 5]) for _ in range(4)])

    def zpos(self, i, zz, tl):
        cx, cy = 960, 500
        if tl < self.TN:
            base = lerp(540, 168, ease_out(clamp(tl / 3.35)))
            rad = base * zz['r0'] + math.sin(tl * 2.6 + i) * 12
            return cx + math.cos(zz['a']) * rad, cy + math.sin(zz['a']) * rad * 0.80, rad
        q = clamp((tl - self.TN) / 0.75)
        base = 168 * zz['r0']
        rad = base + ease_out(q) * (900 + zz['r0'] * 260)
        return cx + math.cos(zz['a']) * rad, cy + math.sin(zz['a']) * rad * 0.80, rad

    def draw(self, fr, tl):
        fr.img.paste(paper_bg())
        halftone(fr, (0, 0, 430, 330), LIME, 15, 6, 'radial-in', 170)
        halftone(fr, (1490, 750, 1920, 1080), RED, 15, 6, 'radial-in', 150)
        # arena scribble ring
        scribble_ring(fr, 960, 500, 512, 410, INK, 7, p=phase(tl, 0.05, 0.4), loops=1.12, seed=4, alpha=0.5)
        # zombies
        nova = phase(tl, self.TN, 0.3)
        for i, zz in enumerate(self.z):
            if tl >= zz['dead'] and tl < self.TN:
                # splat burst
                dt = tl - zz['dead']
                if dt < 0.32:
                    x0, y0, _ = self.zpos(i, zz, zz['dead'])
                    e = ease_out(dt / 0.32)
                    for (dx, dy, rr, col) in self.splats[i]:
                        circle(fr, x0 + dx * 0.45 * e, y0 + dy * 0.45 * e, rr * (1 - e * 0.75), fill=col, outline=INK, w=3)
                    starburst(fr, x0, y0, 34 * e, 18 * e, WHITE, rot=i, n=8, ow=4, shadow=0)
                continue
            x, y, rad = self.zpos(i, zz, tl)
            if x < -40 or x > W + 40 or y < -40 or y > H + 40:
                continue
            col = [LIME, GREEN, LIME, (190, 225, 80), GREEN, ORANGE if zz['kind'] == 0 else LIME][i % 6]
            if i % 17 == 0:
                col = RED
            rr = zz['size']
            wob = 1 + 0.08 * math.sin(tl * 9 + i)
            # googly eyes
            ex = math.cos(zz['a']) * -1.6
            ey = math.sin(zz['a']) * -1.6
            circle(fr, x + 3, y + 4, rr * wob, fill=with_a(INK, 0.3))
            circle(fr, x, y, rr * wob, fill=col, outline=INK, w=3)
            if rr > 9:
                circle(fr, x - rr * 0.3 + ex, y - rr * 0.15 + ey, rr * 0.24, fill=WHITE, outline=INK, w=2)
                circle(fr, x + rr * 0.3 + ex, y - rr * 0.15 + ey, rr * 0.24, fill=WHITE, outline=INK, w=2)
                circle(fr, x - rr * 0.3 + ex * 1.8, y - rr * 0.15 + ey * 1.8, rr * 0.10, fill=INK)
                circle(fr, x + rr * 0.3 + ex * 1.8, y - rr * 0.15 + ey * 1.8, rr * 0.10, fill=INK)
        # hero mascot
        if tl < self.TN:
            spin = tl * 5.0
            # muzzle bullets: spiral tracers
            for k in range(5):
                a = spin + k * math.tau / 5
                x0, y0 = 960 + math.cos(a) * 40, 500 + math.sin(a) * 40
                x1, y1 = 960 + math.cos(a) * 205, 500 + math.sin(a) * 205
                fr.d.line([(x0, y0), (x1, y1)], fill=INK, width=11)
                fr.d.line([(x0, y0), (x1, y1)], fill=YEL, width=5)
            mascot(fr, 960, 506, 118, tl, pose='idle' if tl < 2.8 else 'jump', look=(0, 0), mouth='open')
            scribble_ring(fr, 960, 505, 108 + 6 * math.sin(tl * 8), 108 + 6 * math.sin(tl * 8), SKY, 6, p=phase(tl, 0.0, 0.4), loops=1.2, seed=2)
        else:
            # nova explosion
            np_ = phase(tl, self.TN, 0.55)
            e = ease_out(np_)
            ring_p = phase(tl, self.TN, 0.7)
            if ring_p < 1:
                rr = 80 + 900 * ease_out(ring_p)
                fr.d.ellipse([960 - rr, 500 - rr * 0.82, 960 + rr, 500 + rr * 0.82], outline=INK, width=26)
                fr.d.ellipse([960 - rr, 500 - rr * 0.82, 960 + rr, 500 + rr * 0.82], outline=YEL, width=14)
            if tl < self.TN + 0.34:
                rad2 = 130 + 420 * e
                starburst(fr, 960, 500, rad2, rad2 * 0.6, RED, rot=tl * 3, n=16, ow=10, shadow=12, seed=5)
                starburst(fr, 960, 500, rad2 * 0.66, rad2 * 0.4, YEL, rot=-tl * 2, n=13, ow=7, shadow=0, seed=6)
                stroke_text(fr, (960 + 6, 500 + 8), 'BOOM!', F('imp', 172), INK, INK, 0)
                stroke_text(fr, (960, 500), 'BOOM!', F('imp', 172), WHITE, INK, 13)
            else:
                mascot(fr, 960, 205 + math.sin(tl * 3) * 5, 132, tl, pose='wave', look=(0, 0.5), mouth='open')
        # top-left game tag
        tp = phase(tl, 0.05, 0.3)
        if tp > 0:
            e = ease_back(tp, 2.0)
            stamp(fr, 300 - (1 - e) * 260, 74, 470, 70, ang=-0.03, fill=INK, r=12, sh=6, content=('DEAD GRID  ·  2D 肉鸽波次生存', F('zh_b', 30), YEL))
        # stats after nova
        sp = phase(tl, self.TN + 0.28, 0.3)
        if sp > 0 and tl > self.TN + 0.3:
            cnt = ease_out(clamp((tl - self.TN - 0.3) / 0.5))
            znum = int(5000 * cnt)
            fnum = int(173 * cnt)
            # highlighter blocks
            highlighter(fr, 190, 830, 632, 96, YEL, sp, 0.92, 16)
            highlighter(fr, 1080, 1730, 632, 96, SKY, sp, 0.8, 16)
            # big numbers slam
            es = ease_back(sp, 2.4)
            for (txt, xx, col, fnt) in (('{:,}'.format(znum), 505, BLUE, F('imp', 182)), ('{} FPS'.format(fnum), 1410, RED, F('imp', 182))):
                gp = glyph_patch(txt, fnt, col, 9, INK, None)
                if abs(es - 1) > 0.03:
                    gp = gp.resize((max(2, int(gp.width * (0.55 + 0.45 * es))), max(2, int(gp.height * (0.55 + 0.45 * es)))), Image.Resampling.BILINEAR)
                gp = gp.rotate(-2.0 + math.sin(tl * 2 + xx) * 0.4, resample=Image.Resampling.BICUBIC, expand=True)
                fr.img.paste(gp, (int(xx - gp.width / 2), int(660 - gp.height / 2)), gp)
            pop_text(fr, (505, 790), '僵尸同屏压力测试', F('zh_b', 46), INK, tl, self.TN + 0.42, per=0.02, dur=0.25)
            pop_text(fr, (1410, 790), '粒子上万 · 依然丝滑', F('zh_b', 46), INK, tl, self.TN + 0.52, per=0.02, dur=0.25)
            # sub tag
            sj = phase(tl, self.TN + 0.7, 0.3)
            if sj > 0:
                e = ease_back(sj, 2.6)
                stamp(fr, 960, 912, 640, 86, ang=-0.02, fill=GREEN, r=18, sh=8, scale=0.5 + 0.5 * e, alpha=smooth(sj * 3),
                      content=('5000 僵尸实测 · 渲染零抖动', F('zh_b', 40), INK), ow=5)
        # bottom hint bar
        hints = 'WASD 移动 · 自动瞄准 · 空格 新星爆发 · 压力测试模板'
        hp = smooth(phase(tl, 0.7, 0.4)) * (1 - sp)
        text(fr, (960, 1044), hints, F('zh', 26), INK2, alpha=0.85 * hp)
        # corner doodles
        if tl > 1.2 and tl < self.TN:
            for k in range(3):
                sx = [1760, 150, 1700][k]
                sy = [150, 860, 940][k]
                starburst(fr, sx, sy, 36 + 10 * math.sin(tl * 7 + k), 20, [RED, YEL, SKY][k], rot=tl * (1 + k), n=9, ow=5, shadow=5)


# =====================================================================
# 9 - FPS RANGE  (42.8 - 46.4)
# =====================================================================
class FpsScene(SceneBase):
    def __init__(self):
        super().__init__(3.6, seed=9)
        r = random.Random(99)
        self.slots = []
        for i in range(5):
            self.slots.append(dict(x=r.uniform(640, 1280), y=r.uniform(330, 560), col=[PINK, SKY, LIME, YEL, ORANGE][i],
                                   per=[1.15, 1.3, 1.05, 1.4, 1.25][i], ph=[0.0, 0.42, 0.75, 0.25, 0.9][i], size=r.uniform(46, 64)))
        self.hits = []  # (time, x, y, slot)

    def slot_state(self, sl, tl):
        """returns ('wait'|'live'|'hit', q, hit_left)"""
        q = ((tl + sl['ph']) % sl['per']) / sl['per']
        if q < 0.62:
            return 'live', q / 0.62
        if q < 0.86:
            return 'hit', (q - 0.62) / 0.24
        return 'wait', 0.0

    def draw(self, fr, tl):
        fr.img.paste(paper_bg())
        # sky
        fr.d.rectangle([0, 0, W, 470], fill=(252, 222, 236))
        halftone(fr, (0, 0, W, 300), PINK, 18, 5.5, 'down', 130)
        # sun with stripes
        sx, sr = 960, 250
        fr.d.chord([sx - sr, 470 - sr * 2, sx + sr, 470], 180, 360, fill=YEL, outline=INK, width=8)
        for k in range(1, 7):
            yy = 470 - k * 34
            if abs(yy - 470 + sr) < sr:
                half = math.sqrt(max(0.0, sr * sr - (k * 34) ** 2))
                fr.d.rectangle([sx - half + 4, yy - 5, sx + half - 4, yy + 5], fill=PINK)
        # floor
        fr.d.rectangle([0, 470, W, H], fill=(74, 46, 138))
        for k in range(-14, 15):
            x1 = 960 + k * 190
            fr.d.line([(960, 470), (x1, H)], fill=(214, 180, 255), width=3)
        for k in range(1, 12):
            yy = 470 + (k ** 1.9) * 5.2
            if yy < H:
                fr.d.line([(0, yy), (W, yy)], fill=(214, 180, 255), width=3)
        fr.d.line([(0, 470), (W, 470)], fill=INK, width=8)
        # targets
        score = 0
        cross = [960.0, 470.0]
        aiming = None
        for si, sl in enumerate(self.slots):
            st, q = self.slot_state(sl, tl)
            if st == 'live':
                sc = 1.0
                if q < 0.18:
                    sc = ease_back(q / 0.18, 2.6)
                if q > 0.85:
                    sc = 1 + (q - 0.85) * 1.2
                x, y = sl['x'], sl['y'] + math.sin(tl * 3 + si) * 10
                self._target(fr, x, y, sl['size'] * sc, sl['col'], tl + si)
                if aiming is None or abs(q - 0.97) < 0.2:
                    pass
                # pick a slot that is about to finish (q near 1) as aim target
                if q > 0.45:
                    if aiming is None or q > aiming[0]:
                        aiming = (q, x, y, si)
            elif st == 'hit':
                score += 150
                x, y = sl['x'], sl['y']
                self._hit_fx(fr, x, y, q, sl['col'], si)
                if q < 0.4:
                    aiming = (2.0, x, y, si)
        # score & hud
        p = phase(tl, 0.0, 0.3)
        e = ease_back(p, 2.0)
        stamp(fr, 240 - (1 - e) * 280, 76, 400, 76, ang=-0.04, fill=INK, r=14, sh=7, content=('NEON RANGE', F('en_b', 44), PINK), ow=5)
        text(fr, (86, 152), '3D FPS · 靶场训练', F('zh_b', 34), INK2, anchor='lm', alpha=0.9)
        sc_cnt = score + int(300 * clamp((tl % 1.0) / 0.7))
        gp = glyph_patch('SCORE', F('zh_b', 34), INK, 0, INK)
        text(fr, (1840, 62), 'SCORE', F('en_b', 34), INK, anchor='rm')
        text(fr, (1840, 140), '{:,}'.format(sc_cnt), F('imp', 104), RED, anchor='rm')
        sparkle(fr, 1660, 140, 26 * (0.5 + 0.5 * math.sin(tl * 8)), YEL, tl * 2, outline=INK)
        # crosshair (chases aim target, snaps on hit)
        tgt = (960 + math.sin(tl * 2.2) * 40, 470 + math.cos(tl * 3.1) * 26)
        if aiming is not None:
            sf = smooth(phase(tl, tl, 0.01))
            tgt = (aiming[1], aiming[2])
        cross[0] = lerp(cross[0], tgt[0], 0.55) if False else tgt[0]
        cross[1] = tgt[1]
        cx_, cy_ = cross
        recoil = 0
        for sl in self.slots:
            st, q = self.slot_state(sl, tl)
            if st == 'hit' and q < 0.3:
                recoil = max(recoil, 1 - q / 0.3)
        self._crosshair(fr, cx_, cy_, 1.0 + recoil * 0.35)

        # bottom hud
        hp = phase(tl, 0.1, 0.3)
        if hp > 0:
            stamp(fr, 250, 1006, 330, 66, ang=0.02, fill=WHITE, r=14, sh=5, alpha=smooth(hp * 2),
                  content=('AMMO  30 / ∞', F('mono_b', 30), INK), ow=4)
        text(fr, (1840, 1018), 'WASD 移动 · 鼠标瞄准 · 左键射击', F('zh', 28), (240, 232, 220), anchor='rm', alpha=0.92 * smooth(phase(tl, 0.5, 0.4)))
        # mascot bottom-left on floor
        mp = phase(tl, 0.25, 0.35)
        if mp > 0:
            e = ease_elastic(mp)
            mascot(fr, 560, 1010 + math.sin(tl * 3.2) * 4, 118 * (0.4 + 0.6 * e), tl, pose='wave' if tl > 0.9 else 'idle', look=(1, -0.7), mouth='open')
        # vignette letterbox top/bottom? skip
        # floating stickers
        if tl > 0.9:
            tape(fr, 1650, 250, 240, 54, YEL, ang=0.08, text_='3D · 合成波', font=F('zh_b', 26))
        if tl > 1.4:
            dap = ease_back(phase(tl, 1.4, 0.3), 2.4)
            starburst(fr, 260, 250, 96 * dap, 60 * dap, YEL, rot=tl, n=11, ow=6, shadow=7, seed=2)
            stroke_text(fr, (260, 250), 'NICE!', F('imp', 56), INK, INK, 0)

    def _target(self, fr, x, y, r, col, t):
        circle(fr, x + 6, y + 7, r, fill=with_a(INK, 0.45))
        circle(fr, x, y, r, fill=WHITE, outline=INK, w=max(4, int(r * 0.08)))
        for k, cc in enumerate((col, WHITE, col, INK)):
            rr = r * (0.78 - k * 0.18)
            if rr > 4:
                fr.d.ellipse([x - rr, y - rr, x + rr, y + rr], fill=with_a(cc, 1.0), outline=INK, width=max(2, int(r * 0.04)))
        # spin arcs
        fr.d.arc([x - r - 16, y - r - 16, x + r + 16, y + r + 16], math.degrees(t * 2) % 360, math.degrees(t * 2) % 360 + 70, fill=INK, width=5)

    def _hit_fx(self, fr, x, y, q, col, si):
        e = ease_out(clamp(q * 2.6))
        R = 120 * e + 30
        starburst(fr, x, y, R, R * 0.56, YEL, rot=si + q, n=12, ow=7, shadow=7, seed=si + 3)
        starburst(fr, x, y, R * 0.6, R * 0.34, RED, rot=-q, n=9, ow=0, shadow=0, seed=si)
        stroke_text(fr, (x, y), 'HIT!', F('imp', 66), WHITE, INK, 8)
        if q < 0.75:
            gp = glyph_patch('+150', F('imp', 54), RED, 7, INK, INK, (4, 5))
            gp = gp.rotate(math.degrees(-0.12 + q * 0.2), resample=Image.Resampling.BICUBIC, expand=True)
            fr.img.paste(gp, (int(x + 90 - gp.width / 2), int(y - 110 - q * 90 - gp.height / 2)), gp)
        # confetti bits
        rnd = random.Random(si * 7)
        for k in range(8):
            a = rnd.uniform(0, math.tau)
            d = (40 + rnd.uniform(0, 110)) * e
            c = [PINK, SKY, LIME, YEL, ORANGE][k % 5]
            pxs, pys = x + math.cos(a) * d, y + math.sin(a) * d + 60 * q * q
            s = 9 * (1 - q * 0.6)
            pts = poly_rot(pxs, pys, [(-s, -s * 0.5), (s, -s * 0.5), (s, s * 0.5), (-s, s * 0.5)], a + q * 4)
            fr.d.polygon(pts, fill=c, outline=INK)

    def _crosshair(self, fr, x, y, sc):
        col = INK if True else RED
        r = 26 * sc
        # white halo then ink ring
        circle(fr, x, y, r, fill=None, outline=WHITE, w=int(11 * sc))
        circle(fr, x, y, r, fill=None, outline=RED if sc > 1.12 else INK, w=int(5 * sc))
        for (dx, dy) in ((1, 0), (-1, 0), (0, 1), (0, -1)):
            fr.d.line([(x + dx * r * 0.55, y + dy * r * 0.55), (x + dx * r * 1.5, y + dy * r * 1.5)], fill=WHITE, width=int(9 * sc))
            fr.d.line([(x + dx * r * 0.55, y + dy * r * 0.55), (x + dx * r * 1.5, y + dy * r * 1.5)], fill=RED if sc > 1.12 else INK, width=int(4 * sc))
        circle(fr, x, y, 4 * sc, fill=RED if sc > 1.12 else INK)


# =====================================================================
# 10 - FEATURES: MCP + EXPORT  (46.4 - 52.4)
# =====================================================================
class FeaturesScene(SceneBase):
    def __init__(self):
        super().__init__(6.4, seed=10)
        self.T2 = 3.0
        self.cards = [('Qoder', 'AI IDE · MCP Client', 360, 260, SKY, -0.035),
                      ('Trae', 'AI IDE · MCP Client', 360, 620, LIME, 0.03),
                      ('WorkBuddy', 'AI Agent · MCP Client', 1560, 260, ORANGE, 0.03),
                      ('任意 MCP 客户端', 'Claude · Cursor · Custom Agent', 1560, 620, PURPLE, -0.03)]

    def phase_a(self, fr, tl):
        halftone(fr, (0, 0, 380, 300), BLUE, 15, 6, 'radial-in', 150)
        halftone(fr, (1540, 760, 1920, 1080), PURPLE, 15, 6, 'radial-in', 150)
        ticker(fr, 42, 'MCP · MODEL CONTEXT PROTOCOL · STDIO · 零依赖 · 一行接入 · 12 TOOLS', F('zh_b', 24), WHITE, BLUE, tl, speed=150, h=52, dot=True)
        hub_x, hub_y = 960, 420
        # cables
        for i, (name, sub, cx, cy, col, ang) in enumerate(self.cards):
            p = phase(tl, 0.5 + i * 0.11, 0.42)
            if p <= 0:
                continue
            # cable from hub edge to card edge
            dx, dy = cx - hub_x, cy - hub_y
            d = math.hypot(dx, dy)
            ux, uy = dx / d, dy / d
            p0 = (hub_x + ux * 90, hub_y + uy * 90)
            p3 = (cx - ux * 200, cy - uy * 60)
            p1 = (p0[0] + ux * 130, p0[1])
            p2 = (p3[0] - ux * 130, p3[1])
            pts = bez(p0, p1, p2, p3, 30)
            pp = bez_partial(pts, ease_io(p))
            fr.d.line(pp, fill=INK, width=16, joint='curve')
            fr.d.line(pp, fill=col, width=7, joint='curve')
            if p < 1:
                hx, hy = pp[-1]
                # plug head
                for sgn in (-1, 1):
                    fr.d.line([(hx, hy + sgn * 14), (hx + ux * 26, hy + sgn * 14 + uy * 4)], fill=INK, width=7)
                rrect(fr, [hx - 18, hy - 22, hx + 18, hy + 22], 8, fill=YEL, outline=INK, w=5)
            else:
                # flowing sparks along cable
                for k in range(3):
                    f = (tl * 0.9 + k / 3 + i * 0.17) % 1.0
                    idx = int(f * (len(pts) - 1))
                    qx, qy = pts[idx]
                    circle(fr, qx, qy, 10, fill=YEL, outline=INK, w=4)
                # landed spark at card
                bq = phase(tl, 0.5 + i * 0.11 + 0.42, 0.3)
                if bq < 1:
                    rr = 20 + 70 * ease_out(bq)
                    starburst(fr, p3[0], p3[1], rr, rr * 0.48, YEL, rot=tl * 3 + i, n=9, ow=4, shadow=0)
        # hub: mascot + rotating ring
        hp = phase(tl, 0.0, 0.45)
        if hp > 0:
            e = ease_elastic(hp)
            # dashed rotating ring
            for k in range(16):
                a0 = k * math.tau / 16 + tl * 0.8
                fr.d.arc([hub_x - 140, hub_y - 140, hub_x + 140, hub_y + 140], math.degrees(a0), math.degrees(a0) + 12, fill=INK, width=10)
            mascot(fr, hub_x, hub_y, 210 * (0.3 + 0.7 * e), tl, pose='wave' if tl > 0.8 else 'idle', look=(0, 0.2), mouth='open' if tl > 0.8 else None)
        lp = phase(tl, 0.35, 0.35)
        if lp > 0:
            e = ease_back(lp, 2.2)
            stamp(fr, hub_x, 614, 470, 74, ang=-0.015, fill=INK, r=16, sh=8, scale=0.5 + 0.5 * e, alpha=smooth(lp * 3), content=('GEngine MCP Server', F('en_b', 40), WHITE), ow=5)
            text(fr, (hub_x, 676), 'stdio · 零依赖 · 一行接入 · 12 个高粒度工具', F('zh_b', 30), INK, alpha=smooth((tl - 0.55) * 2))
        # client cards
        for i, (name, sub, cx, cy, col, ang) in enumerate(self.cards):
            cp = phase(tl, 0.26 + i * 0.11, 0.34)
            if cp > 0:
                e = ease_back(cp, 2.6)
                w_ = 400 if len(name) > 8 else (350 if len(name) > 7 else 310)

                def card_cont(pd, ox, oy, ww, hh, name=name, sub=sub, col=col):
                    pd.ellipse([ox + 18, oy + hh / 2 - 14, ox + 46, oy + hh / 2 + 14], fill=col, outline=INK, width=4)
                    pd.text((ox + 60, oy + 38), name, font=F('zh_b', 30 if len(name) > 8 else 36), fill=INK, anchor='lm')
                    pd.text((ox + 26, oy + 78), sub, font=F('mono_b', 16 if len(name) > 8 else 18), fill=INK2, anchor='lm')
                stamp(fr, cx, cy + (1 - e) * 30, w_, 108, ang=ang + math.sin(tl * 2.2 + i) * 0.012, fill=WHITE, r=16, sh=9,
                      scale=0.4 + 0.6 * e, alpha=smooth(cp * 3), content_fn=card_cont, ow=5)
        # headline
        pop_text(fr, (960, 838), '内置 MCP，让 AI 直接帮你做游戏。', F('zh_b', 82), INK, tl, 0.62, per=0.028, dur=0.32,
                 shadow=(150, 140, 120), sh=(5, 6), bounce=0.45, bounce_amp=4.0)
        sp = phase(tl, 1.3, 0.4)
        if sp > 0:
            highlighter(fr, 250, 1670, 926, 42, YEL, sp, 0.9, 14)
            text(fr, (960, 920), '连接 Qoder / Trae / WorkBuddy —— 一句话创建节点、写脚本、跑测试、一键打包。', F('zh', 32), INK, alpha=smooth(sp * 1.5))
        # little robot "AI" thought bubbles around hub
        if tl > 1.0:
            for k, s in enumerate(['创建节点', '写脚本', '跑测试', '打包发布']):
                bp = phase(tl, 1.0 + k * 0.12, 0.3)
                if bp > 0:
                    e = ease_elastic(bp)
                    bx, by = [640, 640, 1280, 1280][k], [330, 540, 330, 540][k]
                    stamp(fr, bx, by + math.sin(tl * 3 + k) * 6, 172, 50, ang=(-0.06, 0.05, 0.05, -0.05)[k], fill=YEL, r=25, sh=5,
                          scale=e, alpha=smooth(bp * 3), content=(s, F('zh_b', 24), INK), ow=4)

    def phase_b(self, fr, tl):
        halftone(fr, (0, 0, 380, 300), ORANGE, 15, 6, 'radial-in', 150)
        halftone(fr, (1540, 780, 1920, 1080), GREEN, 15, 6, 'radial-in', 130)
        # ---------------- left dialog
        x0, y0, w, h = 520, 464, 710, 580
        prog = ease_io(phase(tl, 0.55, 0.95))
        done = prog >= 1.0
        ap = phase(tl, 0.0, 0.36)

        def dialog(pd, ox, oy, ww, hh):
            pd.rounded_rectangle([ox, oy, ox + ww, oy + 62], radius=18, fill=INK)
            pd.rectangle([ox, oy + 40, ox + ww, oy + 62], fill=INK)
            pd.text((ox + 24, oy + 31), '导出 / 打包', font=F('zh_b', 32), fill=WHITE, anchor='lm')
            pd.rounded_rectangle([ox + ww - 100, oy + 14, ox + ww - 22, oy + 48], radius=17, fill=YEL, outline=WHITE, width=3)
            pd.text((ox + ww - 61, oy + 31), 'Build', font=F('mono_b', 21), fill=INK, anchor='mm')
            # rows
            fy = oy + 98
            for (lab, val) in [('工程名', 'Dead Grid'), ('启动场景', 'scenes/main.gescene'), ('输出目录', 'builds/DeadGrid'), ('可执行文件', 'DeadGrid.exe')]:
                pd.text((ox + 26, fy), lab, font=F('zh_b', 23), fill=INK2, anchor='lm')
                pd.rounded_rectangle([ox + 168, fy - 19, ox + ww - 26, fy + 19], radius=9, fill=WHITE, outline=INK, width=3)
                pd.text((ox + 184, fy), val, font=F('mono_b', 22), fill=INK, anchor='lm')
                fy += 50
            # checkboxes
            for j, lab in enumerate(['压缩资源 pak', '打包后自动试跑验证', '隐藏控制台窗口（无黑框）']):
                bx, by = ox + 28, fy + 10 + j * 40
                pd.rounded_rectangle([bx, by - 16, bx + 32, by + 16], radius=7, fill=YEL, outline=INK, width=4)
                bq = clamp((tl - 0.15 - j * 0.12) / 0.25)
                if bq > 0.3:
                    # hand tick
                    t1 = (bx + 7, by), (bx + 14, by + 8), (bx + 26, by - 10)
                    if bq < 0.6:
                        pd.line([t1[0], (lerp(t1[0][0], t1[1][0], (bq - 0.3) / 0.3), lerp(t1[0][1], t1[1][1], (bq - 0.3) / 0.3))], fill=INK, width=6, joint='curve')
                    else:
                        pd.line([t1[0], t1[1], (lerp(t1[1][0], t1[2][0], (bq - 0.6) / 0.4), lerp(t1[1][1], t1[2][1], (bq - 0.6) / 0.4))], fill=INK, width=6, joint='curve')
                pd.text((bx + 48, by), lab, font=F('zh_b' if j == 2 else 'zh', 24), fill=INK if j == 2 else INK2, anchor='lm')
            # progress bar
            pby = oy + hh - 150
            pd.rounded_rectangle([ox + 26, pby - 24, ox + ww - 26, pby + 24], radius=14, fill=WHITE, outline=INK, width=4)
            fw = (ww - 60) * prog
            if fw > 6:
                bar = Image.new('RGBA', (int(fw), 40), (0, 0, 0, 0))
                bd = ImageDraw.Draw(bar)
                bd.rounded_rectangle([0, 0, fw, 40], radius=10, fill=with_a(GREEN if done else YEL, 1))
                off = int((tl * 70) % 34)
                for sx in range(-40 + off, int(fw), 34):
                    bd.polygon([(sx, 40), (sx + 16, 40), (sx + 34, 0), (sx + 18, 0)], fill=(255, 255, 255, 70))
                pd._image.paste(bar, (int(ox + 30), int(pby - 20)), bar)
                pd.rounded_rectangle([ox + 26, pby - 24, ox + ww - 26, pby + 24], radius=14, outline=INK, width=4)
            label = '打包完成 · 100%' if done else ('打包中  %d%%' % int(prog * 100) if prog > 0 else '开始打包')
            pd.text((ox + ww / 2, pby), label, font=F('zh_b', 26), fill=INK, anchor='mm',
                    stroke_width=4, stroke_fill=WHITE if prog > 0.12 else None)
            # stage chips
            stages = ['收集资源', '写入 pak', '复制 DLL', '修补子系统', '试跑验证']
            sx = ox + 26
            for j, s in enumerate(stages):
                on = tl >= 0.6 + j * 0.17
                col = GREEN if on else (210, 202, 186)
                cy_ = oy + hh - 62
                wd = F('zh_b', 19).getlength(s) + 44
                pd.rounded_rectangle([sx, cy_ - 18, sx + wd, cy_ + 18], radius=18, fill=col, outline=INK, width=3)
                pd.ellipse([sx + 10, cy_ - 6, sx + 22, cy_ + 6], fill=INK if on else GREY)
                pd.text((sx + 30, cy_), s, font=F('zh_b', 19), fill=INK, anchor='lm')
                sx += wd + 10
        if ap > 0:
            e = ease_back(ap, 2.0)
            stamp(fr, x0 + (1 - e) * -60, y0, w, h, ang=-0.012, fill=WHITE, r=22, sh=12, alpha=smooth(ap * 2.5), content_fn=dialog, ow=6)
        # ---------------- right result card
        rx0, ry0, rw, rh = 1420, 452, 640, 540
        rp = phase(tl, 1.05, 0.4)
        if rp > 0:
            re = ease_back(rp, 2.0)
            files = [('DeadGrid.exe', '22.4 MB', SKY), ('assets.pak', '1.8 MB', ORANGE), ('runtime dll × 3', '3.2 MB', PURPLE), ('game icon + version', 'v1.0.0', GREEN)]

            def result(pd, ox, oy, ww, hh):
                pd.text((ox + 26, oy + 44), 'builds/DeadGrid/', font=F('mono_b', 30), fill=GREEN, anchor='lm')
                for j, (nm, sz, col) in enumerate(files):
                    fq = clamp((tl - 1.2 - j * 0.12) / 0.25)
                    if fq <= 0:
                        continue
                    yy = oy + 108 + j * 56 + (1 - ease_out(fq)) * 14
                    pd.rounded_rectangle([ox + 26, yy - 18, ox + 62, yy + 18], radius=8, fill=col, outline=INK, width=4)
                    pd.text((ox + 76, yy), nm, font=F('mono_b', 23), fill=with_a(INK, fq), anchor='lm')
                    pd.text((ox + ww - 26, yy), sz, font=F('mono', 21), fill=with_a(INK2, fq), anchor='rm')
                pd.line([(ox + 26, oy + hh - 86), (ox + ww - 26, oy + hh - 86)], fill=INK, width=3)
                vq = phase(tl, 1.75, 0.3)
                if vq > 0:
                    yy = oy + hh - 46
                    pd.ellipse([ox + 24, yy - 16, ox + 56, yy + 16], fill=GREEN, outline=INK, width=4)
                    pd.line([(ox + 32, yy), (ox + 39, yy + 8), (ox + 51, yy - 9)], fill=INK, width=5, joint='curve')
                    pd.text((ox + 70, yy), '试跑验证通过 · 退出码 0 · 独立窗口', font=F('zh_b', 22), fill=with_a(INK, smooth(vq * 2)), anchor='lm')
            stamp(fr, rx0 + (1 - re) * 70, ry0, rw, rh, ang=0.012, fill=WHITE, r=22, sh=12, scale=0.82 + 0.18 * re, alpha=smooth(rp * 2.5), content_fn=result, ow=6)
            # big green stamp "完成" slam
            sq = phase(tl, 1.8, 0.26)
            if sq > 0:
                se = ease_back(sq, 2.2)
                ssc = 1.9 - 0.9 * se
                rot = -0.2 + 0.06 * math.sin(tl * 2)
                stamp(fr, rx0 + rw / 2 - 110, ry0 - 6, 260, 104, ang=rot, fill=GREEN, r=18, sh=7, scale=ssc, alpha=smooth(sq * 3) * 0.96,
                      content=('完 成 !', F('zh_b', 58), INK), ow=7)
                if tl - 1.8 - 0.26 < 0.4:
                    pr = clamp((tl - 1.8 - 0.26) / 0.4)
                    rr = 60 + 260 * ease_out(pr)
                    fr.d.ellipse([rx0 + rw / 2 - 110 - rr, ry0 - 6 - rr * 0.6, rx0 + rw / 2 - 110 + rr, ry0 - 6 + rr * 0.6], outline=with_a(GREEN, 1 - pr), width=9)
        # mascot carrying a box at bottom-left
        mp = phase(tl, 0.2, 0.4)
        if mp > 0:
            e = ease_back(mp, 2.0)
            mx = 110 + math.sin(tl * 3.2) * 4
            mascot(fr, mx, 900 + (1 - e) * 160, 130, tl, pose='wave' if tl > 1.2 else 'idle', look=(0.8, -0.1), mouth='open' if tl > 1.6 else None)
        # headline
        pop_text(fr, (960, 846), '一键打包，独立游戏即刻发布。', F('zh_b', 84), INK, tl, 0.42, per=0.03, dur=0.32,
                 shadow=(150, 140, 120), sh=(5, 6), bounce=0.45, bounce_amp=4.0)
        sp = phase(tl, 1.15, 0.4)
        if sp > 0:
            highlighter(fr, 250, 1670, 936, 42, ORANGE, sp, 0.8, 14)
            text(fr, (960, 930), '自带运行时 · 资源打包 · 自动试跑 · 安装器可选装 GEngine-CLI', F('zh', 32), INK, alpha=smooth(sp * 1.5))

    def draw(self, fr, tl):
        fr.img.paste(paper_bg())
        if tl < self.T2:
            self.phase_a(fr, tl)
            tp = phase(tl, 0.05, 0.3)
            if tp > 0:
                e = ease_back(tp, 2.0)
                tape(fr, 1750 - (1 - e) * 240, 140, 250, 48, PINK, ang=0.05, text_='AI · MCP', font=F('mono_b', 24))
        else:
            tl2 = tl - self.T2
            self.phase_b(fr, tl2)
            tp = phase(tl2, 0.04, 0.3)
            if tp > 0:
                e = ease_back(tp, 2.0)
                tape(fr, 170, 60, 260, 48, LIME, ang=-0.05, text_='EXPORT · 打包', font=F('zh_b', 24))


# =====================================================================
# 11 - FINALE  (52.4 - 59.5)
# =====================================================================
class FinaleScene(SceneBase):
    def __init__(self):
        super().__init__(9.4, seed=11)
        r = random.Random(111)
        cols = [RED, YEL, TEAL, BLUE, PINK, ORANGE, GREEN, PURPLE]
        self.conf = [(r.uniform(0, W), 1.2 + r.uniform(0, 4.4), r.uniform(220, 420), cols[i % 8], r.uniform(10, 20), i % 3) for i in range(52)]
        self.conf2 = [(r.uniform(0, W), 0.1 + r.uniform(0, 0.4), r.uniform(300, 520), cols[(i + 5) % 8], r.uniform(12, 20), i % 3) for i in range(34)]
        self.pills = [('开源 免费', LIME), ('轻量', SKY), ('Fusion UI', ORANGE), ('GUI 框架', PINK), ('AI · MCP', YEL), ('一键打包', (200, 190, 250))]

    def draw(self, fr, tl):
        fr.img.paste(paper_bg())
        halftone(fr, (0, 0, 460, 400), BLUE, 15, 6, 'radial-in', 150)
        halftone(fr, (1460, 0, 1920, 400), PINK, 15, 6, 'radial-in', 150)
        halftone(fr, (0, 720, 460, 1080), TEAL, 15, 6, 'radial-in', 140)
        halftone(fr, (1500, 720, 1920, 1080), YEL, 15, 6, 'radial-in', 180)
        # starburst behind mascot
        bp = phase(tl, 0.02, 0.45)
        if bp > 0:
            e = ease_back(bp, 1.7)
            starburst(fr, 960, 292, 258 * e, 172 * e, YEL, rot=tl * 0.45, n=13, ow=8, shadow=13, seed=3)
        confetti_draw(fr, self.conf, 0, tl)
        # mascot
        mp = phase(tl, 0.08, 0.5)
        if mp > 0:
            e = ease_elastic(mp)
            ms = 252 * (0.3 + 0.7 * e)
            my = 292 - math.sin(clamp(mp) * math.pi) * 120 + math.sin(tl * 3.1) * 5
            mascot(fr, 960, my, ms, tl, pose='wave' if tl > 3.35 else 'idle', look=(-0.8, 0.2) if 1.2 < tl < 1.7 else ((0.8, 0.2) if 1.7 <= tl < 2.2 else (0, 0)),
                   mouth='open' if tl > 3.35 else None)
        # wordmark
        pop_text(fr, (960, 580), 'GEngine 4.1', F('en_b', 156), BLUE, tl, 0.5, per=0.045, dur=0.4, sw=13, stroke=INK,
                 shadow=INK, sh=(9, 10), bounce=0.42, bounce_amp=6.0, track=2)
        # slogan two-tone
        pop_text(fr, (655, 722), '游戏引擎，', F('zh_b', 104), INK, tl, 1.45, per=0.04, dur=0.32,
                 shadow=(150, 140, 120), sh=(5, 6), bounce=0.5, bounce_amp=4.0)
        pop_text(fr, (1255, 722), '难点消失。', F('zh_b', 104), RED, tl, 1.72, per=0.04, dur=0.32, sw=8, stroke=INK,
                 shadow=INK, sh=(6, 7), bounce=0.5, bounce_amp=4.5)
        sp = phase(tl, 2.5, 0.42)
        if sp > 0:
            highlighter(fr, 890, 1630, 786, 40, YEL, sp, 0.92, 18)
        # tagline typing
        typing(fr, '今天你想创造什么？', 960, 822, F('brush', 72), tl, 2.95, cps=11.5, fill=INK, anchor='m', cursor_col=RED)
        # pills
        f_p = F('zh_b', 32)
        ws = [f_p.getlength(s) + 52 for s, _ in self.pills]
        gap = 16
        total_w = sum(ws) + gap * (len(self.pills) - 1)
        px = 960 - total_w / 2
        for i, (s, col) in enumerate(self.pills):
            pp = phase(tl, 3.62 + i * 0.075, 0.3)
            if pp > 0:
                e = ease_back(pp, 2.6)
                ang = (-0.05, 0.04, -0.03, 0.05, -0.04, 0.03)[i] + math.sin(tl * 3 + i) * 0.012
                stamp(fr, px + ws[i] / 2, 908, ws[i], 66, ang=ang, fill=col, r=33, sh=6, scale=0.4 + 0.6 * e, alpha=smooth(pp * 3),
                      content=(s, f_p, INK), ow=4)
            px += ws[i] + gap
        # tech line
        fp = smooth(phase(tl, 4.15, 0.45))
        if fp > 0:
            text(fr, (960, 1002), 'C++  ·  SDL2  ·  VULKAN / OPENGL 3.3  ·  LUA 5.4  ·  BOX2D  ·  MIT', F('mono_b', 23), INK2, alpha=0.85 * fp)
        # release stamp (extra hold beat for the longer finale)
        rp = phase(tl, 4.55, 0.3)
        if rp > 0:
            re = ease_back(rp, 2.4)
            stamp(fr, 960, 82, 380, 58, ang=-0.02, fill=INK, r=12, sh=6, scale=0.5 + 0.5 * re, alpha=smooth(rp * 3),
                  content=('GENGINE 4.1.0  ·  RELEASE', F('mono_b', 22), YEL), ow=4)
            starburst(fr, 960, 82, 130 * re, 74 * re, YEL, rot=tl, n=12, ow=0, shadow=0, alpha=0.35)
        # tapes
        tp = phase(tl, 0.12, 0.32)
        if tp > 0:
            e = ease_back(tp, 2.0)
            tape(fr, 186 - (1 - e) * 240, 74, 290, 50, YEL, ang=-0.06, text_='GENGINE · 4.1.0', font=F('mono_b', 23))
        tp2 = phase(tl, 3.95, 0.3)
        if tp2 > 0:
            e = ease_back(tp2, 2.2)
            stamp(fr, 1740 + (1 - e) * 240, 96, 250, 68, ang=0.07, fill=RED, r=12, sh=7, scale=0.5 + 0.5 * e, alpha=smooth(tp2 * 3),
                  content=('THANK YOU!', F('imp', 40), WHITE), ow=5)
        # sparkles
        for k, (sx, sy, col, phs) in enumerate([(440, 520, TEAL, 0.9), (1500, 600, YEL, 1.3), (1440, 500, PINK, 1.9), (480, 640, BLUE, 2.4)]):
            rv = 34 * bell(tl % 2.4, phs if phs < 2.4 else 0.4, 0.45)
            if tl > 1.6:
                sparkle(fr, sx, sy, rv, col, tl * (1.6 + k * 0.3), outline=INK)
        confetti_draw(fr, self.conf2, 0, tl)