# -*- coding: utf-8 -*-
"""promo v3 scenes C: Fusion UI showcase / ge.gui framework / 4.1 toolbox"""
import math
import random
from PIL import Image, ImageDraw
from core3 import *
from scenes3_a import cursor_arrow

# Fusion dark palette
NV0 = (7, 13, 24)
NV1 = (11, 20, 35)
NV2 = (15, 28, 47)
NV3 = (20, 37, 60)
NV4 = (27, 49, 78)
ELINE = (48, 78, 112)
CYAN = (74, 226, 232)
CYAN2 = (46, 160, 194)
TXT = (229, 243, 250)
MUT = (132, 161, 186)
GREEN2 = (78, 222, 152)
PINK2 = (255, 116, 164)
YEL2 = (255, 205, 86)
ORANGE2 = (255, 148, 66)
PURP2 = (176, 152, 255)


def draw_rail_icon(pd, kind, cx, cy, col, lw=4):
    if kind == '场景':
        # isometric cube
        pd.line([(cx, cy - 17), (cx + 17, cy - 7), (cx, cy + 3), (cx - 17, cy - 7), (cx, cy - 17)], fill=col, width=lw, joint='curve')
        pd.line([(cx, cy + 3), (cx, cy + 19)], fill=col, width=lw)
        pd.line([(cx - 17, cy - 7), (cx - 17, cy + 9), (cx, cy + 19), (cx + 17, cy + 9), (cx + 17, cy - 7)], fill=col, width=lw, joint='curve')
    elif kind == '2D':
        pd.rounded_rectangle([cx - 18, cy - 16, cx + 18, cy + 16], radius=5, outline=col, width=lw)
        pd.ellipse([cx - 9, cy - 8, cx + 3, cy + 4], outline=col, width=lw)
        pd.line([(cx - 12, cy + 12), (cx + 14, cy - 12)], fill=col, width=lw)
    elif kind == '3D':
        pd.polygon([(cx, cy - 19), (cx + 18, cy - 8), (cx + 18, cy + 10), (cx, cy + 21), (cx - 18, cy + 10), (cx - 18, cy - 8)], outline=col, width=lw)
        pd.line([(cx, cy - 19), (cx, cy + 2), (cx + 18, cy + 10)], fill=col, width=lw)
        pd.line([(cx, cy + 2), (cx - 18, cy + 10)], fill=col, width=lw)
    elif kind == '蓝图':
        for (px, py) in ((cx - 14, cy - 10), (cx + 14, cy - 12), (cx, cy + 14)):
            pd.ellipse([px - 6, py - 6, px + 6, py + 6], fill=col)
        pd.line([(cx - 10, cy - 8), (cx + 9, cy - 10)], fill=col, width=lw)
        pd.line([(cx - 11, cy - 5), (cx - 3, cy + 10)], fill=col, width=lw)
        pd.line([(cx + 11, cy - 7), (cx + 3, cy + 10)], fill=col, width=lw)
    elif kind == '脚本':
        pd.line([(cx - 8, cy - 14), (cx - 20, cy), (cx - 8, cy + 14)], fill=col, width=lw, joint='curve')
        pd.line([(cx + 8, cy - 14), (cx + 20, cy), (cx + 8, cy + 14)], fill=col, width=lw, joint='curve')
        pd.line([(cx + 3, cy - 16), (cx - 3, cy + 16)], fill=col, width=lw)
    elif kind == 'UI':
        pd.rounded_rectangle([cx - 19, cy - 16, cx + 19, cy + 16], radius=4, outline=col, width=lw)
        pd.line([(cx - 19, cy - 5), (cx + 19, cy - 5)], fill=col, width=lw)
        pd.line([(cx - 6, cy - 5), (cx - 6, cy + 16)], fill=col, width=lw)
    elif kind == 'AI':
        for a in range(4):
            ang = a * math.pi / 2 + math.pi / 4
            rr = 19 if a % 2 == 0 else 16
            pd.line([(cx + math.cos(ang) * 5, cy + math.sin(ang) * 5), (cx + math.cos(ang) * rr, cy + math.sin(ang) * rr)], fill=col, width=lw)
        pd.ellipse([cx - 6, cy - 6, cx + 6, cy + 6], fill=col)


def dashed_rect(pd, box, col, alpha=255, dash=10, gap=8, width=2):
    x0, y0, x1, y1 = box
    fade = clamp(alpha / 255.0, 0, 1)
    c = mixc((13, 23, 40), col, fade)
    for (ax, ay, bx, by) in ((x0, y0, x1, y0), (x1, y0, x1, y1), (x1, y1, x0, y1), (x0, y1, x0, y0)):
        L = math.hypot(bx - ax, by - ay)
        if L <= 0:
            continue
        ux, uy = (bx - ax) / L, (by - ay) / L
        d = 0.0
        while d < L:
            e = min(L, d + dash)
            pd.line([(ax + ux * d, ay + uy * d), (ax + ux * e, ay + uy * e)], fill=c, width=width)
            d += dash + gap


# =====================================================================
# 7a - FUSION UI  (29.0 - 33.2)
# =====================================================================
class FusionScene(SceneBase):
    def __init__(self):
        super().__init__(4.2, seed=71)
        self.tabs = ['场景', '2D', '3D', '蓝图', '脚本', 'UI', 'AI']
        self.clicks = [(0.88, '2D'), (1.66, '3D'), (2.50, 'UI')]
        self.WW, self.HH = 1620, 780
        self.CX, self.CY = 960, 454
        self.ox0 = self.CX - self.WW / 2
        self.oy0 = self.CY - self.HH / 2

    def active_tab(self, tl):
        cur, since = '场景', 0.0
        for ts, name in self.clicks:
            if tl >= ts:
                cur, since = name, ts
        return cur, since

    def tab_abs(self, name):
        i = self.tabs.index(name)
        return (self.ox0 + 48, self.oy0 + 100 + i * 86)

    def _viewport(self, pd, vx, vy, vw, vh, act, tl):
        # draw on a temp layer at full patch size, then crop to the viewport rect (hard clip)
        target = pd._image
        tmp = Image.new('RGBA', target.size, (0, 0, 0, 0))
        pd = ImageDraw.Draw(tmp, 'RGBA')
        pd.rectangle([vx, vy, vx + vw, vy + vh], fill=(8, 16, 29))
        # subtle checker / grid
        for gx in range(0, int(vw), 44):
            pd.line([(vx + gx, vy), (vx + gx, vy + vh)], fill=(20, 38, 60), width=1)
        for gy in range(0, int(vh), 44):
            pd.line([(vx, vy + gy), (vx + vw, vy + gy)], fill=(20, 38, 60), width=1)
        if act in ('场景', '2D'):
            # tile arena
            for (tx, ty, tw, th, col) in ((vx + 70, vy + 340, 220, 46, (30, 62, 92)),
                                         (vx + 310, vy + 250, 180, 46, (30, 62, 92)),
                                         (vx + 560, vy + 330, 230, 46, (30, 62, 92)),
                                         (vx + 150, vy + 130, 150, 40, (25, 52, 80)),
                                         (vx + 590, vy + 150, 170, 40, (25, 52, 80))):
                pd.rounded_rectangle([tx, ty, tx + tw, ty + th], radius=8, fill=col, outline=(62, 108, 148), width=3)
                for k in range(1, 4):
                    pd.line([(tx + tw * k / 4, ty + 4), (tx + tw * k / 4, ty + th - 4)], fill=(22, 46, 72), width=2)
            # player
            pcx, pcy = vx + vw * 0.38, vy + vh * 0.58 + math.sin(tl * 5) * 5
            pd.rounded_rectangle([pcx - 25, pcy - 28, pcx + 25, pcy + 24], radius=12, fill=BLUE, outline=INK, width=4)
            pd.polygon([(pcx - 6, pcy - 9), (pcx - 6, pcy + 9), (pcx + 11, pcy)], fill=WHITE)
            # enemies
            for k in range(5):
                ex = vx + 610 + math.sin(tl * 1.7 + k * 1.2) * (40 + k * 14)
                ey = vy + 250 + math.cos(tl * 1.4 + k * 2.0) * 46
                pd.ellipse([ex - 13, ey - 13, ex + 13, ey + 13], fill=RED, outline=INK, width=3)
                pd.ellipse([ex - 6, ey - 5, ex - 1, ey], fill=WHITE)
                pd.ellipse([ex + 1, ey - 5, ex + 6, ey], fill=WHITE)
            pd.text((vx + vw - 16, vy + 30), 'Vulkan / OpenGL 3.3', font=F('mono', 16), fill=MUT, anchor='rm')
        elif act == '3D':
            hy = vy + int(vh * 0.52)
            pd.rectangle([vx, vy, vx + vw, hy], fill=(14, 22, 48))
            # sun
            sx, sr = vx + vw / 2, 132
            pd.chord([sx - sr, hy - sr * 2, sx + sr, hy], 180, 360, fill=(255, 198, 70), outline=INK, width=4)
            for k in range(1, 5):
                yy = hy - k * 24
                if sr * sr > (k * 24) ** 2:
                    half = math.sqrt(sr * sr - (k * 24) ** 2)
                    pd.rectangle([sx - half, yy - 3, sx + half, yy + 3], fill=(244, 110, 150))
            pd.rectangle([vx, hy, vx + vw, vy + vh], fill=(25, 22, 64))
            pd.line([(vx, hy), (vx + vw, hy)], fill=CYAN2, width=4)
            for k in range(-12, 13):
                pd.line([(sx, hy), (sx + k * 120, vy + vh)], fill=(84, 170, 200), width=2)
            for k in range(1, 10):
                yy = hy + (k ** 1.65) * 7
                if yy < vy + vh:
                    pd.line([(vx, yy), (vx + vw, yy)], fill=(84, 170, 200), width=2)
            # wire cubes
            cubes = [(-0.9, 0.55, CYAN), (0.75, 0.52, PINK2), (0.05, 1.25, YEL2)]
            edges = [(0, 1), (1, 2), (2, 3), (3, 0), (4, 5), (5, 6), (6, 7), (7, 4), (0, 4), (1, 5), (2, 6), (3, 7)]
            for ci, (ox_, oz, col) in enumerate(cubes):
                ca, sa = math.cos(tl * 1.4 + ci), math.sin(tl * 1.4 + ci)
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
                    f = 440
                    pts.append((sx + X * f / Z, hy + 14 + Y * f / Z))
                for (a, b) in edges:
                    pd.line([pts[a], pts[b]], fill=INK, width=6)
                    pd.line([pts[a], pts[b]], fill=col, width=3)
            pd.text((vx + vw - 16, vy + 30), 'Vulkan / OpenGL 3.3', font=F('mono', 16), fill=MUT, anchor='rm')
        elif act == '蓝图':
            nodes = [(vx + 150, vy + 180, 190, 74, TEAL, 'On Update'), (vx + 400, vy + 300, 190, 74, YEL, 'Branch'),
                     (vx + 640, vy + 160, 190, 74, PINK2, 'Jump FX')]
            pd.line([(vx + 340, vy + 217), (vx + 420, vy + 318)], fill=CYAN, width=6)
            pd.line([(vx + 590, vy + 336), (vx + 660, vy + 200)], fill=CYAN, width=6)
            for (x, y, w, h, col, t) in nodes:
                pd.rounded_rectangle([x, y + 6, x + w, y + h + 6], radius=12, fill=NV0)
                pd.rounded_rectangle([x, y, x + w, y + h], radius=12, fill=NV3, outline=CYAN2, width=3)
                pd.rounded_rectangle([x, y, x + w, y + 27], radius=10, fill=col)
                pd.text((x + 14, y + 46), t, font=F('mono_b', 20), fill=TXT, anchor='lm')
            pd.text((vx + vw - 16, vy + 30), '节点 · 连线 · 运行', font=F('zh', 16), fill=MUT, anchor='rm')
        elif act == '脚本':
            code = [(1, '-- ui_demo.gelua', GREY), (2, 'local ui = ge.gui', CYAN), (3, 'local btn = ui.button("开始")', WHITE),
                    (4, 'ui.set_anchor(btn, "center")', GREEN2), (5, 'ui.on_click(btn, start_game)', YEL2), (6, 'ui.update(dt)', WHITE)]
            for (ln, s, col) in code:
                yy = vy + 70 + (ln - 1) * 56
                pd.text((vx + 34, yy), str(ln), font=F('mono', 18), fill=MUT, anchor='rm')
                pd.text((vx + 54, yy), s, font=F('mono_b', 22), fill=col, anchor='lm')
                if ln == 4:
                    pd.rectangle([vx + 44, yy - 22, vx + 430, yy + 22], fill=(255, 205, 86, 34))
            pd.text((vx + vw - 16, vy + 30), '热重载 Lua 5.4', font=F('mono', 16), fill=MUT, anchor='rm')
        elif act == 'UI':
            # GUI framework preview inside viewport
            pd.rounded_rectangle([vx + 40, vy + 58, vx + vw - 40, vy + 86], radius=8, fill=NV3)
            pd.text((vx + 56, vy + 72), 'GUI SHOWCASE · ge.gui', font=F('mono_b', 14), fill=CYAN, anchor='lm')
            for k in range(3):
                cx0 = vx + 44 + k * 270
                pd.rounded_rectangle([cx0, vy + 112, cx0 + 244, vy + 226], radius=12, fill=NV3, outline=ELINE, width=2)
                pd.rectangle([cx0 + 14, vy + 128, cx0 + 20, vy + 206], fill=[CYAN, PINK2, YEL2][k])
                pd.text((cx0 + 34, vy + 148), ['实体', '帧率', '控件'][k], font=F('zh', 17), fill=MUT, anchor='lm')
                pd.text((cx0 + 34, vy + 188), ['128', '60', '18'][k], font=F('imp', 40), fill=TXT, anchor='lm')
            # progress + list
            for k in range(4):
                yy = vy + 270 + k * 58
                pd.rounded_rectangle([vx + 44, yy, vx + vw - 44, yy + 44], radius=10, fill=NV3, outline=ELINE, width=2)
                pd.ellipse([vx + 62, yy + 15, vx + 76, yy + 29], fill=[CYAN, GREEN2, YEL2, PINK2][k])
                pd.text((vx + 92, yy + 22), ['场景树', '检查器', '资源面板', '滚动列表'][k], font=F('zh_b', 18), fill=TXT, anchor='lm')
                pd.rounded_rectangle([vx + vw - 190, yy + 12, vx + vw - 60, yy + 32], radius=10, fill=NV4)
                pd.rounded_rectangle([vx + vw - 186, yy + 15, vx + vw - 186 + 50 + k * 12, yy + 29], radius=8, fill=CYAN)
            pd.text((vx + vw - 16, vy + 30), '所见即所得 · ECS 布局', font=F('zh', 16), fill=MUT, anchor='rm')
        else:
            pd.text((vx + vw / 2, vy + vh / 2), 'AI 助手 · 说说你想做什么…', font=F('zh_b', 32), fill=TXT, anchor='mm')
        crop = tmp.crop((int(vx), int(vy), int(vx + vw), int(vy + vh)))
        target.paste(crop, (int(vx), int(vy)), crop)

    def draw(self, fr, tl):
        fr.img.paste(paper_bg())
        halftone(fr, (0, 0, 360, 300), BLUE, 15, 6, 'radial-in', 140)
        halftone(fr, (1580, 790, 1920, 1080), CYAN, 15, 6, 'radial-in', 170)
        act, since = self.active_tab(tl)
        zp = phase(tl, 0.0, 0.42)
        ze = ease_out_quint(zp)
        sc = 1.07 - 0.07 * ze
        ang = 0.014 * (1 - ze) + 0.003 * math.sin(tl * 2.4)
        tw = 0.0
        for (ts, _n) in self.clicks:
            tw = max(tw, bell(tl, ts, 0.16))

        def T_(pd, x, y, s, f, col, anchor='lm'):
            pd.text((x, y), s, font=f, fill=col, anchor=anchor)

        def cont(pd, ox, oy, ww, hh):
            # titlebar
            pd.rectangle([ox, oy, ox + ww, oy + 48], fill=NV0)
            pd.line([(ox, oy + 48), (ox + ww, oy + 48)], fill=ELINE, width=2)
            # diamond logo
            dcx, dcy = ox + 30, oy + 24
            pd.polygon([(dcx, dcy - 13), (dcx + 13, dcy), (dcx, dcy + 13), (dcx - 13, dcy)], fill=CYAN)
            pd.polygon([(dcx, dcy - 6), (dcx + 6, dcy), (dcx, dcy + 6), (dcx - 6, dcy)], fill=NV0)
            T_(pd, ox + 52, oy + 24, 'GEngine', F('en_b', 24), TXT)
            pd.rounded_rectangle([ox + 176, oy + 10, ox + 232, oy + 38], radius=11, fill=(20, 54, 70), outline=CYAN, width=2)
            pd.text((ox + 204, oy + 24), '4.1', font=F('mono_b', 16), fill=CYAN, anchor='mm')
            pd.text((ox + ww / 2, oy + 24), 'Dead Grid   /   scenes   /   main.gescene', font=F('mono', 17), fill=MUT, anchor='mm')
            pd.rounded_rectangle([ox + ww - 178, oy + 10, ox + ww - 84, oy + 38], radius=14, fill=NV3, outline=CYAN2, width=2)
            pd.text((ox + ww - 131, oy + 24), 'FUSION UI', font=F('mono_b', 14), fill=CYAN, anchor='mm')
            for k, cc in enumerate((RED, YEL, GREEN)):
                pd.ellipse([ox + ww - 66 + k * 20, oy + 18, ox + ww - 50 + k * 20, oy + 34], fill=cc, outline=INK, width=2)
            # left rail
            pd.rectangle([ox, oy + 48, ox + 96, oy + 760], fill=NV0)
            pd.line([(ox + 96, oy + 48), (ox + 96, oy + 760)], fill=ELINE, width=2)
            for i, name in enumerate(self.tabs):
                cx_, cy_ = ox + 48, oy + 100 + i * 86
                is_act = (name == act)
                if is_act:
                    pd.rounded_rectangle([ox + 10, cy_ - 31, ox + 86, cy_ + 34], radius=12, fill=(18, 54, 70), outline=CYAN, width=2)
                col = CYAN if is_act else (148, 172, 196)
                draw_rail_icon(pd, name, cx_, cy_ - 4, col, 3)
                pd.text((cx_, cy_ + 25), name, font=F('zh_b', 14), fill=TXT if is_act else MUT, anchor='mm')
            # scene tree panel
            px0, px1 = ox + 96, ox + 350
            pd.rectangle([px0, oy + 48, px1, oy + 760], fill=NV1)
            pd.line([(px1, oy + 48), (px1, oy + 760)], fill=ELINE, width=2)
            pd.rounded_rectangle([px0 + 14, oy + 62, px0 + 114, oy + 92], radius=8, fill=NV3, outline=CYAN2, width=2)
            T_(pd, px0 + 64, oy + 77, '场景树', F('zh_b', 17), CYAN, 'mm')
            T_(pd, px0 + 170, oy + 77, '文件', F('zh', 17), MUT, 'mm')
            pd.rounded_rectangle([px0 + 14, oy + 106, px1 - 14, oy + 138], radius=8, fill=NV2, outline=ELINE, width=2)
            T_(pd, px0 + 28, oy + 122, '搜索节点…', F('zh', 15), MUT)
            tree = ['Main', 'Player', 'Arena', 'EnemySpawner', 'Camera2D', 'UI Canvas', 'HUD']
            sel = 'UI Canvas' if act == 'UI' else 'Player'
            for i, s in enumerate(tree):
                y = oy + 166 + i * 36
                if s == sel:
                    pd.rounded_rectangle([px0 + 12, y - 15, px1 - 12, y + 15], radius=8, fill=(18, 54, 70), outline=CYAN2, width=2)
                if i == 0:
                    pd.polygon([(px0 + 22, y - 6), (px0 + 22, y + 6), (px0 + 34, y)], fill=MUT)
                if i > 0:
                    pd.rounded_rectangle([px0 + 34, y - 5, px0 + 44, y + 5], radius=2, fill=[CYAN, PINK2, YEL2, TEAL, GREEN2][i % 5])
                T_(pd, px0 + (48 if i == 0 else 54), y, s, F('zh_b' if s == sel else 'zh', 18), TXT if s == sel else (186, 204, 220))
            pd.line([(px0 + 14, oy + 438), (px1 - 14, oy + 438)], fill=ELINE, width=2)
            T_(pd, px0 + 20, oy + 464, '资源', F('zh_b', 18), TXT)
            for i, (s, col) in enumerate([('main.gescene', CYAN), ('player.gelua', PURP2), ('ui_showcase.gelua', GREEN2), ('arena_tile.png', YEL2)]):
                y = oy + 496 + i * 34
                pd.rounded_rectangle([px0 + 22, y - 9, px0 + 38, y + 9], radius=4, fill=col)
                T_(pd, px0 + 50, y, s, F('mono_b', 15), (186, 204, 220))
            pd.rounded_rectangle([px0 + 14, oy + 676, px1 - 14, oy + 716], radius=10, fill=(15, 46, 40), outline=GREEN2, width=2)
            pd.ellipse([px0 + 28, oy + 689, px0 + 42, oy + 703], fill=GREEN2)
            T_(pd, px0 + 52, oy + 696, 'Fusion 主题已启用', F('zh_b', 15), GREEN2)
            # viewport
            vx, vy, vw, vh = ox + 366, oy + 66, 894, 508
            self._viewport(pd, vx, vy, vw, vh, act, tl)
            pd.rectangle([vx, vy, vx + vw, vy + vh], outline=ELINE, width=3)
            pd.rounded_rectangle([vx + 14, vy + 12, vx + 34 + F('zh_b', 18).getlength(act + ' 视图'), vy + 48], radius=9, fill=NV2, outline=CYAN2, width=2)
            T_(pd, vx + 26, vy + 30, act + ' 视图', F('zh_b', 18), CYAN)
            if since > 0 and tl - since < 0.22:
                fl = 1 - (tl - since) / 0.22
                pd.rectangle([vx + 2, vy + 2, vx + vw - 2, vy + vh - 2], outline=mixc(CYAN, WHITE, 0.55 * fl), width=5)
            # inspector
            ix, iy, iw, ih = ox + 1276, oy + 48, 344, 712
            pd.rectangle([ix, iy, ix + iw, iy + ih], fill=NV1)
            pd.line([(ix, iy), (ix, iy + ih)], fill=ELINE, width=2)
            pd.rounded_rectangle([ix + 14, iy + 14, ix + 18, iy + 44], radius=2, fill=CYAN)
            T_(pd, ix + 28, iy + 29, '检查器', F('zh_b', 20), TXT)
            T_(pd, ix + 110, iy + 29, 'Inspector', F('mono', 14), MUT)
            node_name = {'2D': 'Player', '3D': 'World3D', '蓝图': 'JumpFX', '脚本': 'player.gelua', 'AI': 'Agent', 'UI': 'UI Canvas', '场景': 'Main'}.get(act, 'Player')
            T_(pd, ix + 18, iy + 78, node_name, F('zh_b', 24), TXT)
            pd.rounded_rectangle([ix + 216, iy + 60, ix + iw - 16, iy + 94], radius=16, fill=NV3, outline=CYAN2, width=2)
            pd.text((ix + 216 + (iw - 232) / 2, iy + 77), 'GuiPanel' if act == 'UI' else ('Node3D' if act == '3D' else 'Node2D'), font=F('mono_b', 15), fill=CYAN, anchor='mm')
            pd.line([(ix + 14, iy + 110), (ix + iw - 14, iy + 110)], fill=ELINE, width=2)
            T_(pd, ix + 18, iy + 136, 'Transform', F('zh_b', 18), CYAN)
            for k, (lab, val) in enumerate([('X', 120 + int(math.sin(tl * 1.5) * 8)), ('Y', 343), ('W', 960), ('H', 540)]):
                y = iy + 170 + k * 42
                T_(pd, ix + 20, y, lab, F('mono', 17), MUT)
                pd.rounded_rectangle([ix + 50, y - 14, ix + 254, y + 14], radius=8, fill=NV2, outline=ELINE, width=2)
                pd.rounded_rectangle([ix + 54, y - 10, ix + 54 + 50 + (val % 90), y + 10], radius=6, fill=(40, 118, 148))
                pd.text((ix + iw - 20, y), str(val), font=F('mono_b', 16), fill=TXT, anchor='rm')
            pd.line([(ix + 14, iy + 330), (ix + iw - 14, iy + 330)], fill=ELINE, width=2)
            T_(pd, ix + 18, iy + 356, '组件', F('zh_b', 18), CYAN)
            comps = ['GuiPanel · Anchor', 'GuiRow · gap 12', 'GuiScrollView', 'GuiButton · hover'] if act == 'UI' else ['Sprite2D', 'Collider2D · Box2D', 'Script · player.gelua', 'GEBehavior · chase']
            for k, s in enumerate(comps):
                y = iy + 390 + k * 38
                pd.rounded_rectangle([ix + 16, y - 14, ix + iw - 16, y + 14], radius=7, fill=NV2, outline=ELINE, width=2)
                pd.rounded_rectangle([ix + 26, y - 7, ix + 40, y + 7], radius=3, fill=[CYAN, PINK2, YEL2, GREEN2][k])
                T_(pd, ix + 50, y, s, F('zh', 16), TXT if act == 'UI' else (190, 208, 224))
            pd.rounded_rectangle([ix + 16, iy + ih - 66, ix + iw - 16, iy + ih - 20], radius=10, fill=(14, 48, 42), outline=GREEN2, width=2)
            pr = 8 + 4 * (0.5 + 0.5 * math.sin(tl * 6))
            pd.ellipse([ix + 34 - pr, iy + ih - 43 - pr, ix + 34 + pr, iy + ih - 43 + pr], fill=GREEN2)
            T_(pd, ix + 56, iy + ih - 43, 'Fusion UI · 60 FPS · 1.6 ms', F('zh_b', 17), GREEN2)
            # bottom console
            lx0, ly0, lw, lh = ox + 366, oy + 590, 894, 170
            pd.rectangle([lx0, ly0, lx0 + lw, ly0 + lh], fill=NV1, outline=ELINE, width=2)
            pd.rectangle([lx0, ly0, lx0 + lw, ly0 + 38], fill=NV2)
            pd.line([(lx0, ly0 + 38), (lx0 + lw, ly0 + 38)], fill=ELINE, width=2)
            for i, s in enumerate(['输出', '问题', '调试', '搜索']):
                xx = lx0 + 22 + i * 86
                if i == 0:
                    pd.rounded_rectangle([xx - 8, ly0 + 5, xx + 40, ly0 + 33], radius=6, fill=(18, 54, 70), outline=CYAN2, width=2)
                T_(pd, xx, ly0 + 19, s, F('zh_b' if i == 0 else 'zh', 16), CYAN if i == 0 else MUT)
            logs = [('[fusion]', 'Fusion theme loaded · deep navy / cyan', CYAN, 0.25),
                    ('[ui]', 'vector icons ready · 7 workspaces', GREEN2, 0.62),
                    ('[render]', 'frame 1.6 ms · OpenGL 3.3 / Vulkan', YEL2, 1.05),
                    ('[core]', 'GEngine 4.1.0 · editing main.gescene', PINK2, 1.5)]
            shown = [lg for lg in logs if tl >= lg[3]][-3:]
            for k, (tag, msg, col, _) in enumerate(shown):
                y = ly0 + 66 + k * 36
                pd.text((lx0 + 22, y), tag, font=F('mono_b', 16), fill=col, anchor='lm')
                pd.text((lx0 + 124, y), msg, font=F('mono', 16), fill=TXT, anchor='lm')
            # statusbar
            pd.rectangle([ox, oy + 760, ox + ww, oy + 780], fill=NV0)
            pd.line([(ox, oy + 760), (ox + ww, oy + 760)], fill=ELINE, width=2)
            T_(pd, ox + 18, oy + 770, '● 就绪   main.gescene   UI 编辑模式', F('zh', 14), (186, 204, 220))
            pd.text((ox + ww - 18, oy + 770), 'GEngine 4.1.0  ·  Fusion UI', font=F('zh_b', 14), fill=CYAN, anchor='rm')

        wp = phase(tl, 0.0, 0.3)
        if wp > 0:
            stamp(fr, self.CX, self.CY, self.WW, self.HH, ang=ang, fill=NV1, r=24, sh=16, scale=sc, alpha=smooth(wp * 2.5), content_fn=cont, ow=6)
        # cursor interacting with the left rail
        def key_pos(name):
            return (self.ox0 + 48, self.oy0 + 100 + self.tabs.index(name) * 86 - 2)
        if tl > 0.35:
            keys = [(0.35, (520, 560)), (0.78, key_pos('2D')), (0.88, key_pos('2D')), (1.56, key_pos('3D')), (1.66, key_pos('3D')),
                    (2.40, key_pos('UI')), (2.50, key_pos('UI')), (2.72, (560, 610)), (4.2, (600, 640))]
            pos = keys[0][1]
            for k in range(len(keys) - 1):
                t0_, p0 = keys[k]
                t1_, p1 = keys[k + 1]
                if tl >= t0_:
                    p = ease_io(phase(tl, t0_, max(0.01, t1_ - t0_)))
                    pos = (lerp(p0[0], p1[0], p), lerp(p0[1], p1[1], p) - 26 * math.sin(p * math.pi))
            press = 0.0
            for (ts, name) in self.clicks:
                press = max(press, bell(tl, ts, 0.12))
                pr = phase(tl, ts, 0.34)
                if 0 < pr < 1:
                    tx, ty = key_pos(name)
                    rr = 26 + 80 * ease_out(pr)
                    fr.d.ellipse([tx - rr, ty - rr, tx + rr, ty + rr], outline=with_a(CYAN, 1 - pr), width=5)
                    sb_ = 30 * bell(tl, ts, 0.18)
                    if sb_ > 1:
                        starburst(fr, tx + 30, ty - 24, sb_, sb_ * 0.5, YEL, rot=ts, n=8, ow=4, shadow=4, seed=3)
            cursor_arrow(fr, pos[0] - press * 5, pos[1] - press * 5, 1.35, ang=0.0)
        # mascot peeking top-right
        mp = phase(tl, 0.25, 0.4)
        if mp > 0:
            e = ease_elastic(mp)
            mascot(fr, 1732, 74 + math.sin(tl * 3) * 4, 90 * (0.4 + 0.6 * e), tl, pose='wave' if tl > 0.9 else 'idle', look=(-0.6, 0.5))
        # tapes & caption
        tp = phase(tl, 0.05, 0.3)
        if tp > 0:
            e = ease_back(tp, 2.0)
            tape(fr, 190 - (1 - e) * 240, 27, 310, 48, CYAN, ang=-0.05, text_='FUSION UI · 4.1', font=F('mono_b', 24))
        pop_text(fr, (960, 926), '全新 Fusion UI，顺眼又顺手。', F('zh_b', 82), INK, tl, 0.55, per=0.03, dur=0.32,
                 shadow=(150, 140, 120), sh=(5, 6), bounce=0.45, bounce_amp=4.0)
        sp = phase(tl, 1.05, 0.4)
        if sp > 0:
            highlighter(fr, 1000, 1450, 986, 34, YEL, sp, 0.86, 16)
            text(fr, (960, 1014), '深蓝青主题  ·  图标工作区  ·  主界面 / 编辑器 / 安装器 全套换新', F('zh', 30), INK, alpha=smooth(sp * 1.5))


# =====================================================================
# 7b - ge.gui FRAMEWORK  (33.2 - 37.6)
# =====================================================================
class GuiScene(SceneBase):
    def __init__(self):
        super().__init__(4.4, seed=72)
        self.t_click = 2.05
        self.t_scroll0 = 2.50
        self.t_scroll1 = 3.45
        self.WW, self.HH = 820, 600
        self.CX, self.CY = 505, 430
        self.ox0 = self.CX - self.WW / 2
        self.oy0 = self.CY - self.HH / 2
        self.rows = [('重构 Fusion 主题', '进行中', CYAN), ('给 GUI 加滚动视图', '完成', GREEN2),
                     ('修复瓦片拾取', '进行中', YEL2), ('接入 MCP 工具', '完成', GREEN2),
                     ('写 4.1 发布说明', '待办', PINK2), ('导出一个 exe 试试', '待办', PINK2)]

    def draw(self, fr, tl):
        fr.img.paste(paper_bg())
        halftone(fr, (0, 0, 380, 300), BLUE, 15, 6, 'radial-in', 140)
        halftone(fr, (1540, 760, 1920, 1080), LIME, 15, 6, 'radial-in', 140)
        # layout guides fade in/out
        guide_a = 1.0 - smooth(phase(tl, 0.95, 0.35))
        # ============ left: a live UI panel built with ge.gui ============
        bp = phase(tl, 0.0, 0.36)
        if bp > 0:
            be = ease_back(bp, 1.9)

            def ui_cont(pd, ox, oy, ww, hh):
                # titlebar
                pd.rectangle([ox, oy, ox + ww, oy + 44], fill=NV0)
                pd.line([(ox, oy + 44), (ox + ww, oy + 44)], fill=ELINE, width=2)
                for k, cc in enumerate((RED, YEL, GREEN)):
                    pd.ellipse([ox + 18 + k * 24, oy + 15, ox + 34 + k * 24, oy + 31], fill=cc, outline=INK, width=2)
                pd.text((ox + ww / 2, oy + 22), 'TASK BOARD  ·  ge.gui', font=F('mono_b', 18), fill=TXT, anchor='mm')
                pd.rounded_rectangle([ox + ww - 82, oy + 11, ox + ww - 18, oy + 33], radius=11, fill=(15, 52, 44), outline=GREEN2, width=2)
                pd.text((ox + ww - 50, oy + 22), 'LIVE', font=F('mono_b', 13), fill=GREEN2, anchor='mm')
                # header
                pd.text((ox + 26, oy + 78), '任务面板', font=F('zh_b', 32), fill=TXT, anchor='lm')
                pd.text((ox + ww - 26, oy + 78), 'ECS UI · 60 FPS', font=F('mono', 15), fill=CYAN, anchor='rm')
                # stat cards
                vals = [(128, '实体', CYAN, 0.2), (18, '控件', PINK2, 0.3), (60, '帧率', YEL2, 0.4)]
                for k, (val, lab, col, dl) in enumerate(vals):
                    cx0 = ox + 26 + k * 266
                    cy0 = oy + 102
                    pd.rounded_rectangle([cx0, cy0, cx0 + 240, cy0 + 100], radius=12, fill=NV2, outline=ELINE, width=2)
                    pd.rectangle([cx0 + 12, cy0 + 14, cx0 + 17, cy0 + 86], fill=col)
                    pd.text((cx0 + 30, cy0 + 28), lab, font=F('zh', 17), fill=MUT, anchor='lm')
                    cnt = int(val * ease_out(phase(tl, dl, 0.7)))
                    pd.text((cx0 + 30, cy0 + 67), str(cnt), font=F('imp', 38), fill=TXT, anchor='lm')
                if guide_a > 0.01:
                    dashed_rect(pd, [ox + 22, oy + 58, ox + ww - 22, oy + 90], CYAN, int(210 * guide_a), 8, 6, 2)
                    dashed_rect(pd, [ox + 22, oy + 98, ox + ww - 22, oy + 206], CYAN, int(210 * guide_a), 8, 6, 2)
                # tab row + button
                ty = oy + 232
                for k, (lab, col) in enumerate([('全部', CYAN), ('进行中', MUT), ('完成', MUT)]):
                    xx = ox + 28 + k * 96
                    if k == 0:
                        pd.rounded_rectangle([xx - 10, ty - 16, xx + 54, ty + 16], radius=8, fill=NV3)
                        pd.line([(xx - 4, ty + 19), (xx + 48, ty + 19)], fill=CYAN, width=3)
                    pd.text((xx + 22, ty), lab, font=F('zh_b' if k == 0 else 'zh', 18), fill=col, anchor='mm')
                # button (hover + click)
                hover = smooth(phase(tl, 1.35, 0.25)) * (0.55 + 0.45 * math.exp(-((tl - self.t_click) / 0.2) ** 2 * 0))
                click = bell(tl, self.t_click, 0.22)
                btn_col = mixc(CYAN2, CYAN, hover * 0.85)
                bx0, by0, bw, bh = ox + ww - 26 - 150, ty - 25, 150, 50
                sc_ = 0.94 + 0.06 * clamp(hover) + 0.06 * click
                bx_c, by_c = bx0 + bw / 2, by0 + bh / 2
                bw2, bh2 = bw * sc_, bh * sc_
                pd.rounded_rectangle([bx_c - bw2 / 2 + 4, by_c - bh2 / 2 + 4, bx_c + bw2 / 2 + 4, by_c + bh2 / 2 + 4], radius=14, fill=NV0)
                pd.rounded_rectangle([bx_c - bw2 / 2, by_c - bh2 / 2, bx_c + bw2 / 2, by_c + bh2 / 2], radius=14, fill=btn_col, outline=CYAN, width=2)
                pd.text((bx_c, by_c), '＋ 新建任务', font=F('zh_b', 19), fill=NV0, anchor='mm')
                if guide_a > 0.01:
                    dashed_rect(pd, [ox + 22, ty - 30, ox + ww - 22, ty + 30], PINK2, int(190 * guide_a), 8, 6, 2)
                # scroll list layer (clipped manually)
                lx, ly, lw, lh = 26, 280, ww - 52, 248
                scroll = ease_io(phase(tl, self.t_scroll0, self.t_scroll1 - self.t_scroll0)) * 92
                layer = Image.new('RGBA', (int(lw), int(lh)), (0, 0, 0, 0))
                sd = ImageDraw.Draw(layer, 'RGBA')
                for i, (title, status, col) in enumerate(self.rows):
                    ry = i * 56 - scroll
                    if ry > lh + 8 or ry + 48 < -8:
                        continue
                    srow = 0.0
                    if 0 < i < len(self.rows) and self.rows[i][0] == '修复瓦片拾取':
                        srow = 1.0
                    sd.rounded_rectangle([0, ry, lw, ry + 46], radius=10, fill=with_a(NV3, 1), outline=with_a(CYAN if srow else ELINE, 1), width=2 if not srow else 3)
                    sd.ellipse([14, ry + 15, 28, ry + 29], fill=col)
                    sd.text((42, ry + 23), title, font=F('zh_b', 19), fill=TXT, anchor='lm')
                    pw = F('zh_b', 14).getlength(status) + 26
                    sd.rounded_rectangle([lw - pw - 12, ry + 10, lw - 12, ry + 36], radius=13, fill=mixc(col, NV0, 0.74), outline=col, width=2)
                    sd.text((lw - 12 - pw / 2, ry + 23), status, font=F('zh_b', 14), fill=col, anchor='mm')
                pd._image.paste(layer, (int(ox + lx), int(oy + ly)), layer)
                # scrollbar
                sx = ox + lx + lw + 6
                pd.rounded_rectangle([sx, oy + ly, sx + 6, oy + ly + lh], radius=3, fill=NV2)
                thumb_h = lh * 0.42
                thumb_y = oy + ly + (lh - thumb_h) * (scroll / 92 if 92 else 0)
                pd.rounded_rectangle([sx, thumb_y, sx + 6, thumb_y + thumb_h], radius=3, fill=CYAN2)
                if guide_a > 0.01:
                    dashed_rect(pd, [ox + 22, oy + ly - 4, ox + ww - 34, oy + ly + lh + 4], YEL2, int(200 * guide_a), 8, 6, 2)
                # footer
                pd.text((ox + 26, oy + hh - 22), 'ge.gui  ·  retained-mode  ·  HUD bridge', font=F('mono', 14), fill=MUT, anchor='lm')
                pd.rounded_rectangle([ox + ww - 152, oy + hh - 38, ox + ww - 22, oy + hh - 8], radius=10, fill=(15, 48, 42), outline=GREEN2, width=2)
                pd.text((ox + ww - 87, oy + hh - 23), '19 / 19 TESTS', font=F('mono_b', 13), fill=GREEN2, anchor='mm')

            stamp(fr, self.CX, self.CY + (1 - be) * 46, self.WW, self.HH, ang=-0.012, fill=NV1, r=22, sh=12, scale=0.86 + 0.14 * be,
                  alpha=smooth(bp * 3), content_fn=ui_cont, ow=6)
        # cursor: move to button, click, then go to list & scroll
        if tl > 0.3:
            btn_xy = (self.ox0 + self.WW - 26 - 75, self.oy0 + 232)
            list_xy = (self.ox0 + 420, self.oy0 + 430)
            keys = [(0.3, (760, 700)), (1.25, (700, 620)), (1.55, btn_xy), (self.t_click + 0.15, btn_xy),
                    (self.t_scroll0 + 0.05, list_xy), (self.t_scroll1, list_xy), (4.4, (560, 700))]
            pos = keys[0][1]
            for k in range(len(keys) - 1):
                t0_, p0 = keys[k]
                t1_, p1 = keys[k + 1]
                if tl >= t0_:
                    p = ease_io(phase(tl, t0_, max(0.01, t1_ - t0_)))
                    pos = (lerp(p0[0], p1[0], p), lerp(p0[1], p1[1], p) - 20 * math.sin(p * math.pi))
            press = 0.0
            pr = phase(tl, self.t_click, 0.36)
            if 0 < pr < 1:
                rx, ry = btn_xy
                rr = 30 + 95 * ease_out(pr)
                fr.d.ellipse([rx - rr, ry - rr, rx + rr, ry + rr], outline=with_a(CYAN, 1 - pr), width=6)
                sb_ = 34 * bell(tl, self.t_click, 0.2)
                if sb_ > 1:
                    starburst(fr, rx + 66, ry - 42, sb_, sb_ * 0.5, YEL, rot=tl * 2, n=9, ow=4, shadow=4, seed=4)
                press = bell(tl, self.t_click, 0.14)
            cursor_arrow(fr, pos[0] - press * 5, pos[1] - press * 5, 1.35, ang=0.0)
        # toast after click
        tp2 = phase(tl, self.t_click + 0.08, 0.26)
        if tp2 > 0:
            te = ease_back(tp2, 2.4)
            stamp(fr, self.ox0 + self.WW - 130, self.oy0 - 24, 238, 46, ang=0.03, fill=GREEN2, r=12, sh=5,
                  scale=0.5 + 0.5 * te, alpha=smooth(tp2 * 3), content=('on_click → 已触发', F('zh_b', 18), NV0), ow=3)
        # ============ right: code + ECS architecture ============
        # code card
        cp = phase(tl, 0.28, 0.36)
        if cp > 0:
            ce = ease_back(cp, 2.0)
            cw, ch = 760, 236
            ccx, ccy = 1435, 252

            def code_cont(pd, ox, oy, ww, hh):
                pd.rectangle([ox, oy, ox + ww, oy + 44], fill=NV0)
                pd.line([(ox, oy + 44), (ox + ww, oy + 44)], fill=ELINE, width=2)
                for k, cc in enumerate((RED, YEL, GREEN)):
                    pd.ellipse([ox + 16 + k * 22, oy + 15, ox + 30 + k * 22, oy + 29], fill=cc, outline=INK, width=2)
                pd.text((ox + ww / 2, oy + 22), 'ui_demo.gelua', font=F('mono_b', 17), fill=TXT, anchor='mm')
                code = [(1, [('local ', PURP2), ('ui = ', TXT), ('ge.gui', CYAN)]),
                        (2, [('local ', PURP2), ('btn = ', TXT), ('ui.button', CYAN), ('("Start")', ORANGE2)]),
                        (3, [('ui.set_anchor', CYAN), ('(btn, ', TXT), ('"center"', ORANGE2), (')', TXT)]),
                        (4, [('ui.on_click', CYAN), ('(btn, ', TXT), ('start_game', YEL2), (')', TXT)])]
                for ln, toks in code:
                    yy = oy + 78 + (ln - 1) * 38
                    pd.text((ox + 34, yy), str(ln), font=F('mono', 16), fill=MUT, anchor='rm')
                    xx = ox + 54
                    for tk, col in toks:
                        pd.text((xx, yy), tk, font=F('mono_b', 20), fill=col, anchor='lm')
                        xx += F('mono_b', 20).getlength(tk)
                pd.rounded_rectangle([ox + ww - 86, oy + 10, ox + ww - 16, oy + 34], radius=12, fill=(15, 52, 44), outline=GREEN2, width=2)
                pd.text((ox + ww - 51, oy + 22), 'Lua', font=F('mono_b', 13), fill=GREEN2, anchor='mm')

            stamp(fr, ccx + (1 - ce) * 70, ccy, cw, ch, ang=0.012, fill=(13, 23, 40), r=18, sh=10, scale=0.85 + 0.15 * ce,
                  alpha=smooth(cp * 3), content_fn=code_cont, ow=5)
        # ECS heading + flow
        ep = phase(tl, 0.72, 0.34)
        if ep > 0:
            text(fr, (1435, 414), 'ECS 驱动的 UI 内核', F('zh_b', 30), INK, alpha=smooth(ep * 2))
            highlighter(fr, 1290, 1580, 438, 24, YEL, phase(tl, 0.9, 0.35), 0.85, 12)
        nodes = [('Entity', CYAN), ('Layout', PINK2), ('Input', YEL2), ('Draw', GREEN2)]
        nxs = [1088, 1300, 1512, 1724]
        for i, (nm, col) in enumerate(nodes):
            np_ = phase(tl, 0.82 + i * 0.12, 0.3)
            if np_ <= 0:
                continue
            e = ease_back(np_, 2.4)
            cx_ = nxs[i]
            if i > 0 and e > 0.5:
                ax0, ax1 = nxs[i - 1] + 86, cx_ - 86
                # connector arrow
                fr.d.line([(ax0, 500), (ax1 - 8, 500)], fill=INK, width=7)
                arrowhead(fr, (ax1 + 2, 500), 0.0, 18, INK, smooth((e - 0.5) * 2))
            stamp(fr, cx_, 500, 168, 58, ang=(-0.04, 0.03, -0.03, 0.04)[i], fill=col, r=12, sh=6,
                  scale=0.4 + 0.6 * e, alpha=smooth(np_ * 3), content=(nm, F('mono_b', 24), INK), ow=4)
        fp2 = smooth(phase(tl, 1.35, 0.35))
        if fp2 > 0:
            text(fr, (1435, 566), '实体  →  布局  →  输入  →  绘制命令  →  HUD', F('zh', 21), INK2, alpha=fp2)
        # layout & event pill rows
        f_p = F('zh_b', 21)
        rows_pills = [('布局', [('Anchor', SKY), ('Row', YEL), ('Column', LIME), ('Grid', PINK), ('Scroll', ORANGE)]),
                      ('事件', [('Hover', YEL), ('Click', SKY), ('Drag', PINK), ('Tab 焦点', LIME), ('滚轮', ORANGE)])]
        for ri, (label, pills) in enumerate(rows_pills):
            ry = 642 + ri * 66
            lp_ = smooth(phase(tl, 1.28 + ri * 0.12, 0.3))
            if lp_ > 0:
                text(fr, (1040, ry), label, F('zh_b', 22), INK2, alpha=lp_, anchor='lm')
            px = 1120
            for pi, (s, col) in enumerate(pills):
                pp = phase(tl, 1.32 + ri * 0.1 + pi * 0.055, 0.26)
                if pp <= 0:
                    continue
                wd = f_p.getlength(s) + 38
                e = ease_back(pp, 2.6)
                stamp(fr, px + wd / 2, ry, wd, 44, ang=math.sin(pi + ri) * 0.025, fill=col, r=22, sh=4,
                      scale=0.45 + 0.55 * e, alpha=smooth(pp * 3), content=(s, f_p, INK), ow=3)
                px += wd + 12
        # API pill
        ap = phase(tl, 1.6, 0.3)
        if ap > 0:
            e = ease_back(ap, 2.2)
            stamp(fr, 1512, 782, 420, 54, ang=-0.015, fill=INK, r=12, sh=6, scale=0.5 + 0.5 * e, alpha=smooth(ap * 3),
                  content=('Lua API  ·  ge.gui.*  ·  update / render', F('mono_b', 19), CYAN), ow=4)
        # mascot top-right
        mp = phase(tl, 0.25, 0.4)
        if mp > 0:
            e = ease_elastic(mp)
            mascot(fr, 1750, 72 + math.sin(tl * 3) * 4, 88 * (0.4 + 0.6 * e), tl, pose='wave' if tl > 0.9 else 'idle', look=(-0.6, 0.6))
        # corner tape + captions
        tp = phase(tl, 0.05, 0.3)
        if tp > 0:
            e = ease_back(tp, 2.0)
            tape(fr, 220 - (1 - e) * 260, 48, 360, 50, PINK, ang=-0.05, text_='GUI FRAMEWORK · ge.gui', font=F('mono_b', 22))
        pop_text(fr, (960, 946), 'UI 框架，也给你备好了。', F('zh_b', 84), INK, tl, 0.55, per=0.03, dur=0.32,
                 shadow=(150, 140, 120), sh=(5, 6), bounce=0.45, bounce_amp=4.0)
        sp = phase(tl, 1.15, 0.4)
        if sp > 0:
            highlighter(fr, 1030, 1490, 1004, 34, YEL, sp, 0.86, 16)
            text(fr, (960, 1032), 'ECS 驱动  ·  锚点 / 布局 / 滚动 / 事件  ·  Lua 一行调用 ge.gui.*', F('zh', 30), INK, alpha=smooth(sp * 1.5))


# =====================================================================
# 10 - 4.1 TOOLBOX  (45.8 - 50.2)
# =====================================================================
def draw_tool_icon(pd, kind, cx, cy, col):
    if kind == 'anim':
        pd.line([(cx - 24, cy + 8), (cx + 24, cy - 8)], fill=INK, width=4)
        for k, px in enumerate((cx - 20, cx, cx + 20)):
            py = cy - k * 4 + 8
            pd.polygon([(px, py - 8), (px + 8, py), (px, py + 8), (px - 8, py)], fill=col, outline=INK)
            pd.line([(px, py - 8), (px + 8, py), (px, py + 8), (px - 8, py), (px, py - 8)], fill=INK, width=3)
        pd.polygon([(cx - 4, cy + 12), (cx - 4, cy + 26), (cx + 10, cy + 19)], fill=INK)
    elif kind == 'audio':
        for k, hh in enumerate((12, 24, 34, 20, 38, 26, 14, 22)):
            xx = cx - 24 + k * 7
            pd.line([(xx, cy - hh / 2), (xx, cy + hh / 2)], fill=INK, width=4)
            pd.line([(xx, cy - hh / 2), (xx, cy + hh / 2)], fill=col, width=2)
    elif kind == 'tile':
        for k in range(2):
            for j in range(2):
                x0 = cx - 24 + k * 26
                y0 = cy - 24 + j * 26
                pd.rectangle([x0, y0, x0 + 22, y0 + 22], fill=col if (k + j) % 2 == 0 else WHITE, outline=INK, width=3)
                if (k + j) % 2 == 0:
                    pd.line([(x0 + 6, y0 + 16), (x0 + 16, y0 + 6)], fill=INK, width=3)
    elif kind == 'light':
        pd.ellipse([cx - 14, cy - 14, cx + 14, cy + 14], fill=col, outline=INK, width=3)
        for k in range(8):
            a = k * math.tau / 8
            pd.line([(cx + math.cos(a) * 20, cy + math.sin(a) * 20), (cx + math.cos(a) * 28, cy + math.sin(a) * 28)], fill=INK, width=3)
    elif kind == 'physics':
        pd.polygon([(cx, cy - 22), (cx + 22, cy - 8), (cx + 22, cy + 14), (cx, cy + 26), (cx - 22, cy + 14), (cx - 22, cy - 8)], fill=col, outline=INK)
        pd.line([(cx, cy - 22), (cx, cy + 2), (cx + 22, cy + 14)], fill=INK, width=3)
        pd.line([(cx, cy + 2), (cx - 22, cy + 14)], fill=INK, width=3)
        pd.line([(cx - 30, cy + 30), (cx + 30, cy + 30)], fill=INK, width=4)
    elif kind == 'import':
        pd.rounded_rectangle([cx - 26, cy - 8, cx + 26, cy + 24], radius=6, fill=col, outline=INK, width=3)
        pd.line([(cx, cy - 26), (cx, cy + 4)], fill=INK, width=4)
        pd.polygon([(cx, cy + 10), (cx - 10, cy - 2), (cx + 10, cy - 2)], fill=INK)
    elif kind == 'cli':
        pd.rounded_rectangle([cx - 28, cy - 22, cx + 28, cy + 22], radius=6, fill=col, outline=INK, width=3)
        pd.line([(cx - 16, cy - 8), (cx - 6, cy), (cx - 16, cy + 8)], fill=INK, width=4, joint='curve')
        pd.line([(cx + 2, cy + 9), (cx + 18, cy + 9)], fill=INK, width=4)
    elif kind == 'profiler':
        for k, hh in enumerate((16, 30, 22, 38, 26)):
            x0 = cx - 25 + k * 11
            pd.rectangle([x0, cy + 22 - hh, x0 + 8, cy + 22], fill=col if k != 3 else PINK, outline=INK, width=2)
        pd.line([(cx - 30, cy + 25), (cx + 30, cy + 25)], fill=INK, width=3)


class ToolboxScene(SceneBase):
    def __init__(self):
        super().__init__(4.4, seed=73)
        self.cards = [
            ('动画编辑器', '关键帧 · 时间轴 · 缓动', PINK, 'anim', 0.02),
            ('音效编辑器', '波形 · 裁剪 · 音量', SKY, 'audio', -0.025),
            ('瓦片地图', '刷地块 · 自动图块', LIME, 'tile', 0.025),
            ('实时光照', '2D 光 · 柔和阴影', YEL, 'light', -0.02),
            ('3D 物理', '刚体 · 碰撞 · 约束', ORANGE, 'physics', 0.02),
            ('通用导入', 'PNG / TTF / OGG / glTF', (198, 184, 252), 'import', -0.025),
            ('GEngine-CLI', '构建 · 导出 · 自动化', (128, 224, 212), 'cli', 0.02),
            ('Profiler', '帧耗时 · 热点定位', (152, 206, 255), 'profiler', -0.02),
        ]

    def draw(self, fr, tl):
        fr.img.paste(paper_bg())
        halftone(fr, (0, 0, 420, 340), PINK, 15, 6, 'radial-in', 150)
        halftone(fr, (1500, 740, 1920, 1080), SKY, 15, 6, 'radial-in', 160)
        # top tag
        tp = phase(tl, 0.04, 0.3)
        if tp > 0:
            e = ease_back(tp, 2.0)
            stamp(fr, 960, 66 - (1 - e) * 100, 660, 68, ang=-0.008, fill=INK, r=14, sh=7,
                  content=('4.1 新工具箱 · 全都塞进去了', F('zh_b', 32), WHITE), ow=5)
        # 4x2 tool cards
        xs = [285, 735, 1185, 1635]
        ys = [320, 590]
        for i, (title, sub, col, kind, ang0) in enumerate(self.cards):
            x, y = xs[i % 4], ys[i // 4]
            pp = phase(tl, 0.14 + i * 0.105, 0.3)
            if pp <= 0:
                continue
            e = ease_back(pp, 2.4)
            sc = 0.45 + 0.55 * e + 0.035 * math.sin(tl * 3.2 + i * 1.4) * smooth(pp * 2)
            ang = ang0 + math.sin(tl * 2.2 + i * 0.9) * 0.012

            def card_cont(pd, ox, oy, ww, hh, title=title, sub=sub, col=col, kind=kind, i=i):
                # icon tile
                pd.rounded_rectangle([ox + 20, oy + hh / 2 - 40, ox + 100, oy + hh / 2 + 40], radius=18, fill=WHITE, outline=INK, width=4)
                draw_tool_icon(pd, kind, ox + 60, oy + hh / 2, col)
                pd.text((ox + 120, oy + hh / 2 - 30), title, font=F('zh_b', 32), fill=INK, anchor='lm')
                pd.text((ox + 121, oy + hh / 2 + 22), sub, font=F('zh', 19), fill=INK2, anchor='lm')
                pd.text((ox + ww - 20, oy + 22), '%02d' % (i + 1), font=F('mono_b', 16), fill=INK2, anchor='rm')
            stamp(fr, x, y, 396, 196, ang=ang, fill=col, r=20, sh=9, scale=sc, alpha=smooth(pp * 3), content_fn=card_cont, ow=5)
        # caption
        pop_text(fr, (960, 852), '编辑、调参、打包，一条龙。', F('zh_b', 84), INK, tl, 1.05, per=0.028, dur=0.32,
                 shadow=(150, 140, 120), sh=(5, 6), bounce=0.45, bounce_amp=4.0)
        sp = phase(tl, 1.65, 0.4)
        if sp > 0:
            highlighter(fr, 1040, 1480, 910, 36, YEL, sp, 0.88, 16)
            text(fr, (960, 960), '动画 / 音效 / 瓦片 / 光照 / 3D 物理 / 通用导入 / GEngine-CLI / Profiler', F('zh', 28), INK, alpha=smooth(sp * 1.5))
        # mascot left + 8-piece burst right
        mp = phase(tl, 0.35, 0.4)
        if mp > 0:
            e = ease_elastic(mp)
            mascot(fr, 165, 862 + math.sin(tl * 3.2) * 4, 124 * (0.4 + 0.6 * e), tl, pose='wave' if tl > 1.1 else 'idle', look=(0.8, -0.2), mouth='open' if tl > 1.2 else None)
        bp = phase(tl, 1.5, 0.3)
        if bp > 0:
            e = ease_back(bp, 2.3)
            rr = 88 * e
            starburst(fr, 1740, 862, rr, rr * 0.58, RED, rot=tl * 0.9, n=12, ow=6, shadow=7, seed=7)
            stroke_text(fr, (1740, 862), '8 件套', F('zh_b', 30), WHITE, INK, 7)