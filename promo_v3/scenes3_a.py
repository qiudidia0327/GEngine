# -*- coding: utf-8 -*-
"""promo v3 scenes A: open / spark / wall / logo / blueprint / duo"""
import math
import random
from PIL import Image, ImageDraw, ImageFont
from core3 import *


def cursor_arrow(fr, x, y, sc=1.8, ang=0.0, alpha=1.0, col=WHITE):
    base = [(-2, -2), (-2, 30), (7, 22), (14, 38), (21, 35), (14, 19), (26, 19)]
    pts = poly_rot(x, y, [(px * sc, py * sc) for px, py in base], ang)
    fr.d.polygon([(p[0] + 4, p[1] + 5) for p in pts], fill=with_a(INK, 0.8 * alpha))
    fr.d.polygon(pts, fill=with_a(col, alpha), outline=with_a(INK, alpha))
    fr.d.line(pts + [pts[0]], fill=with_a(INK, alpha), width=5, joint='curve')


# =====================================================================
# 1 - OPEN  (0.0 - 2.2)
# =====================================================================
class OpenScene(SceneBase):
    def __init__(self):
        super().__init__(2.2, seed=1)
        r = random.Random(11)
        cols = [RED, BLUE, TEAL, PINK, ORANGE, GREEN, PURPLE, YEL]
        self.conf = [(r.uniform(0, W), -r.uniform(0.0, 0.6), r.uniform(260, 460), cols[i % 8], r.uniform(12, 22), i % 3) for i in range(26)]
        self.conf2 = [(r.uniform(0, W), 0.42 + r.uniform(0.0, 0.3), r.uniform(300, 520), cols[(i + 3) % 8], r.uniform(10, 18), i % 3) for i in range(22)]

    def draw(self, fr, tl):
        fr.img.paste(paper_bg())
        halftone(fr, (0, 700, 520, 1080), BLUE, 16, 6, 'radial-in', 150)
        halftone(fr, (1400, 0, 1920, 380), PINK, 16, 6, 'radial-in', 150)
        # spinning starburst
        bp = phase(tl, 0.02, 0.42)
        if bp > 0:
            e = ease_back(bp, 1.6)
            starburst(fr, 960, 500, 400 * e, 250 * e, YEL, rot=tl * 0.55, n=13, ow=8, shadow=14, seed=4)
            ring_p = tl * 1.4
            scribble_ring(fr, 960, 500, 450, 450, RED, 7, p=phase(tl, 0.25, 0.5), loops=1.3, seed=5)
        # mascot: pop -> look -> shrug -> run away
        if tl < 1.72:
            jp = phase(tl, 0.08, 0.46)
            if tl < 1.25:
                e = ease_elastic(jp)
                msize = 300 * (0.3 + 0.7 * e)
                my = 500 - math.sin(clamp(jp) * math.pi) * 150
                pose = 'shrug' if tl > 0.82 else 'idle'
                lk = (-1, 0.1) if 0.5 < tl < 0.66 else ((1, 0.1) if 0.66 <= tl < 0.82 else (0, 0))
                mascot(fr, 960, my, msize, tl, pose=pose, look=lk, mouth='o' if pose == 'shrug' else None)
                if tl > 0.9:  # sweat drop
                    sp = phase(tl, 0.9, 0.3)
                    dy = ease_in(sp) * 60
                    dx = 1090
                    sy = 360 + dy
                    fr.d.polygon([(dx, sy - 24), (dx + 14, sy + 6), (dx - 14, sy + 6)], fill=SKY, outline=INK)
                    circle(fr, dx, sy + 8, 14, fill=SKY, outline=INK, w=4)
            else:
                rp = phase(tl, 1.25, 0.47)
                rx = 960 + ease_in(rp) * 1150
                mascot(fr, rx, 520, 300, tl, pose='run', shadow=True)
                # speed lines behind
                for k in range(5):
                    yy = 380 + k * 60
                    x0 = rx - 230 - rp * 260 - k * 14
                    line(fr, [(x0, yy), (x0 - 150 - k * 30, yy)], INK, 7, 0.8 * (1 - abs(k - 2) / 3))
        # tape + title top-left
        tp = phase(tl, 0.12, 0.35)
        if tp > 0:
            e = ease_back(tp, 2.0)
            stamp(fr, 300 - (1 - e) * 260, 96, 440, 76, ang=-0.055, fill=BLUE, r=12, sh=7,
                  content=('GEngine 4.1', F('en_b', 44), WHITE))
        # ticker bottom
        ticker(fr, 1012, 'GENGINE 4.1 · GAME ENGINE · DIFFICULTY DISAPPEARS · 游戏引擎 难点消失', F('zh_b', 27), INK, YEL, tl, speed=190, h=62, tilt=-0.014)
        confetti_draw(fr, self.conf, 0, tl)
        confetti_draw(fr, self.conf2, 0, tl)


# =====================================================================
# 2 - SPARK  (2.2 - 7.0)
# =====================================================================
class SparkScene(SceneBase):
    def __init__(self):
        super().__init__(4.8, seed=2)
        r = random.Random(22)
        cols = [RED, BLUE, TEAL, PINK, ORANGE, GREEN, PURPLE, YEL]
        self.conf = [(r.uniform(0, W), 2.35 + r.uniform(0, 0.5), r.uniform(300, 500), cols[i % 8], r.uniform(10, 18), i % 3) for i in range(22)]

    def draw(self, fr, tl):
        fr.img.paste(paper_bg())
        halftone(fr, (0, 0, 460, 340), YEL, 15, 6, 'radial-in', 190)
        halftone(fr, (1480, 760, 1920, 1080), RED, 15, 6, 'radial-in', 130)
        # ---- lightbulb doodle (tl 0 - 2.5)
        bp = phase(tl, 0.05, 0.45)
        if bp > 0 and tl < 2.9:
            be = clamp(tl / 2.9)
            out = ease_in(phase(tl, 2.45, 0.4))
            bx, by = 960, 215 - out * 500
            br = 78 * ease_back(bp, 2.0) * (1 + 0.05 * math.sin(tl * 9))
            # rays
            for i in range(12):
                a = i * math.tau / 12 + tl * 0.6
                r0 = br + 34 + 8 * math.sin(tl * 8 + i)
                r1 = r0 + (40 if i % 2 == 0 else 26) * smooth(bp * 2)
                line(fr, [(bx + math.cos(a) * r0, by + math.sin(a) * r0), (bx + math.cos(a) * r1, by + math.sin(a) * r1)],
                     ORANGE if i % 2 else INK, 9 if i % 2 == 0 else 7, 0.95)
            circle(fr, bx + 7, by + 8, br, fill=INK)
            circle(fr, bx, by, br, fill=YEL, outline=INK, w=8)
            # filament
            fr.d.arc([bx - 34, by - 26, bx + 34, by + 34], 200, 340, fill=INK, width=8)
            line(fr, [(bx - 20, by + 40), (bx - 14, by + 66)], INK, 8)
            line(fr, [(bx + 20, by + 40), (bx + 14, by + 66)], INK, 8)
            # base
            rrect(fr, [bx - 36, by + br - 14, bx + 36, by + br + 34], 10, fill=(210, 204, 190), outline=INK, w=7)
            for yy in (by + br + 2, by + br + 18):
                line(fr, [(bx - 26, yy), (bx + 26, yy)], INK, 6)
            sparkle(fr, bx - br - 44, by - br - 10, 22 * smooth(bell(tl, 0.9, 0.5)), RED, tl * 2)
            sparkle(fr, bx + br + 50, by - br + 6, 18 * smooth(bell(tl, 1.3, 0.5)), BLUE, -tl * 2)
        # ---- title 1 (tl 0.12 ->)
        if tl < 2.45:
            out = ease_in(phase(tl, 2.2, 0.25))
            dy = -out * 260
            pop_text(fr, (960, 470 + dy), '每一款伟大的游戏', F('zh_b', 108), INK, tl, 0.12, per=0.045, dur=0.34,
                     shadow=(150, 140, 120), sh=(5, 6), bounce=0.55, bounce_amp=3.5)
            pop_text(fr, (960, 600 + dy), '都始于一个念头。', F('zh_b', 108), INK, tl, 0.48, per=0.045, dur=0.34,
                     shadow=(150, 140, 120), sh=(5, 6), bounce=0.55, bounce_amp=3.5)
            # red scribble underline under 念头
            up = phase(tl, 1.05, 0.35)
            if up > 0:
                highlighter(fr, 1048, 1300, 674 + dy, 22, RED, up, 0.85, skew=18)
                scribble_ring(fr, 1176, 596 + dy, 120, 66, RED, 7, p=phase(tl, 1.2, 0.4), loops=1.25, seed=8)
        # ---- second phrase (RED, chunky)
        pop_text(fr, (960, 430), '可是，做游戏', F('zh_b', 118), RED, tl, 2.42, per=0.04, dur=0.3, sw=9, stroke=INK,
                 shadow=INK, sh=(6, 7), bounce=0.6, bounce_amp=4.0)
        pop_text(fr, (960, 585), '为什么总是这么难？', F('zh_b', 118), RED, tl, 2.62, per=0.04, dur=0.3, sw=9, stroke=INK,
                 shadow=INK, sh=(6, 7), bounce=0.6, bounce_amp=4.0)
        # underline doodle
        if tl > 3.05:
            doodle_arrow(fr, bez((470, 690), (700, 710), (1000, 676), (1380, 700), 26), INK, 8, p=phase(tl, 3.05, 0.4), head=26)
        # ---- mascot right, pointing at bulb -> shrug with sweat
        mp = phase(tl, 0.2, 0.4)
        if mp > 0:
            me = ease_back(mp, 2.0)
            mx = 1570 + (1 - me) * 320
            if tl < 2.3:
                mascot(fr, mx, 640, 250, tl, pose='point', look=(-1, -0.6), mouth='open' if tl > 1.2 else None)
            else:
                sp = phase(tl, 2.35, 0.35)
                mascot(fr, 1580, 660 + math.sin(tl * 3) * 4, 250, tl, pose='shrug', look=(0, -0.2))
                if sp > 0:
                    sy = 470 + ease_in(sp) * 40
                    fr.d.polygon([(1700, sy - 30), (1718, sy + 6), (1682, sy + 6)], fill=SKY, outline=INK)
                    circle(fr, 1700, sy + 8, 18, fill=SKY, outline=INK, w=5)
        # floating question marks + swirls after 2.9
        if tl > 2.9:
            qs = [(1840, 250, '?', YEL, 0.0), (230, 330, '?', BLUE, 1.1), (1760, 830, '?', TEAL, 2.0), (170, 760, '?', PINK, 0.6), (1220, 200, '?', ORANGE, 1.6)]
            for i, (qx, qy0, qc, col, phs) in enumerate(qs):
                qp = phase(tl, 3.0 + i * 0.09, 0.35)
                if qp > 0:
                    e = ease_elastic(qp)
                    yy = qy0 + math.sin(tl * 5 + phs) * 16
                    gp = glyph_patch(qc, F('imp', 96), col, 8, INK, INK, (5, 6))
                    gp = gp.resize((int(gp.width * e), int(gp.height * e)), Image.Resampling.BILINEAR) if abs(e - 1) > 0.03 else gp
                    gp = gp.rotate(math.degrees(math.sin(tl * 4 + phs) * 0.22), resample=Image.Resampling.BICUBIC, expand=True)
                    fr.img.paste(gp, (int(qx - gp.width / 2), int(yy - gp.height / 2)), gp)
            # doodle swirls
            for i in range(4):
                a = tl * 2.2 + i * 1.6
                cx = 960 + math.cos(a) * (620 - i * 55)
                cy = 560 + math.sin(a * 1.3) * (300 - i * 40)
                scribble_ring(fr, cx, cy, 46, 40, [INK, RED, BLUE, TEAL][i], 6, p=phase(tl, 3.0, 0.5), loops=2.2, seed=i + 1, alpha=0.75)
        confetti_draw(fr, self.conf, 0, tl)


# =====================================================================
# 3 - WALL OF PAIN  (7.0 - 11.4)
# =====================================================================
class WallScene(SceneBase):
    def __init__(self):
        super().__init__(4.4, seed=3)
        self.notes = ['不会写代码', '引擎太重了', '蓝图看不懂', '3D 搞不定', '环境配置太烦', '启动就报错',
                      '打包太大', 'UI 不会写', '没时间学', '物理太难调', '担心做不完']
        r = random.Random(33)
        cols = [YEL, PINK, SKY, LIME, ORANGE, (200, 190, 250)]
        xs = [360, 770, 1180, 1590]
        ys = [230, 440, 650]
        slots = [(xs[c], ys[rw]) for rw in range(3) for c in range(4)]
        slots.pop(10)  # leave room bottom-center-right for mascot
        self.cards = []
        for i, s in enumerate(self.notes):
            x, y = slots[i]
            ang = r.uniform(-0.10, 0.10)
            self.cards.append((x, y, ang, cols[i % len(cols)], s, i))
        self.TCUT = 2.62

    def _note(self, fr, x, y, ang, col, s, scale=1.0, alpha=1.0, jit=0.0, half=0, fly=0.0, t=0.0, i=0):
        w, h = 300, 132
        a = ang + jit
        if half == 0:
            stamp(fr, x, y, w, h, ang=a, fill=col, r=10, sh=9, scale=scale, alpha=alpha,
                  content_fn=lambda pd, ox, oy, ww, hh: (
                      pd.text((ox + ww / 2, oy + hh / 2 - 6), s, font=F('zh_b', 46), fill=with_a(INK, 1.0), anchor='mm'),
                      pd.line([(ox + 22, oy + 12), (ox + 34, oy + 22)], fill=with_a(INK, 0.6), width=4)))
        else:
            # flying halves as raw polygons
            if fly <= 0:
                return
            r_ = random.Random(i * 7 + half)
            if half == 1:
                vx, vy, vr = -1, -1, -1
            else:
                vx, vy, vr = 1, 1, 1
            dx = vx * fly * (520 + r_.uniform(0, 240))
            dy = vy * fly * (300 + r_.uniform(0, 160)) + fly * fly * 620
            aa = a + vr * fly * 3.4
            hw, hh = w / 2, h / 2
            if half == 1:
                loc = [(-hw, -hh - 8), (hw, -hh - 8), (hw, -2), (-hw, 4)]
            else:
                loc = [(-hw, 6), (hw, 0), (hw, hh + 8), (-hw, hh + 8)]
            pts = poly_rot(x + dx, y + dy, loc, aa)
            fr.d.polygon([(p[0] + 7, p[1] + 8) for p in pts], fill=with_a(INK, 0.5 * alpha))
            fr.d.polygon(pts, fill=with_a(col, alpha), outline=with_a(INK, alpha))
            fr.d.line(pts + [pts[0]], fill=with_a(INK, alpha), width=5, joint='curve')

    def draw(self, fr, tl):
        fr.img.paste(paper_bg())
        halftone(fr, (0, 0, 520, 300), TEAL, 15, 6, 'radial-in', 150)
        halftone(fr, (1500, 780, 1920, 1080), PINK, 15, 6, 'radial-in', 150)
        # small "?" doodles
        for i in range(5):
            qx = 140 + i * 410 + math.sin(tl * 2 + i) * 20
            qy = 900 + math.cos(tl * 2.3 + i) * 18
            gp = glyph_patch('?', F('imp', 70), [YEL, SKY, PINK, LIME, ORANGE][i], 7, INK)
            gp = gp.rotate(math.degrees(math.sin(tl * 3 + i) * 0.3), resample=Image.Resampling.BICUBIC, expand=True)
            fr.img.paste(gp, (int(qx - gp.width / 2), int(qy - gp.height / 2)), gp)
        # mascot being buried (behind notes)
        mp = phase(tl, 0.05, 0.35)
        if mp > 0 and tl < self.TCUT:
            shake = math.sin(tl * 34) * 5 if tl > 1.5 else 0
            mascot(fr, 1290 + shake, 838, 190, tl, pose='shrug' if tl > 0.6 else 'idle', look=(-0.6 if tl < 0.6 else 0, -0.2), mouth='o' if tl > 0.6 else None)
            if tl > 1.0 and tl < 1.9:
                sw = phase(tl, 1.0, 0.3)
                sy = 700 + sw * 30
                fr.d.polygon([(1385, sy - 22), (1400, sy + 4), (1370, sy + 4)], fill=SKY, outline=INK)
                circle(fr, 1385, sy + 6, 13, fill=SKY, outline=INK, w=4)
        # notes
        for (x, y, ang, col, s, i) in self.cards:
            t0 = 0.10 + i * 0.105
            p = phase(tl, t0, 0.32)
            jit = math.sin(tl * 2.4 + i * 1.3) * 0.012
            if tl < self.TCUT:
                if p > 0:
                    e = ease_back(p, 2.4)
                    self._note(fr, x, y, ang, col, s, scale=0.4 + 0.6 * e + 0.05 * math.sin(p * math.pi), alpha=smooth(p * 3), jit=jit, i=i)
            else:
                fly = clamp((tl - self.TCUT) / 1.1)
                self._note(fr, x, y, ang, col, s, half=1, fly=fly, alpha=clamp(1.25 - fly * 0.9), i=i)
                self._note(fr, x, y, ang, col, s, half=2, fly=fly, alpha=clamp(1.25 - fly * 0.9), i=i)
        # the slash
        sp = phase(tl, self.TCUT - 0.10, 0.16)
        if 0 < sp < 1:
            u = ease_out(sp)
            xx = lerp(-200, 2120, u)
            wide = 90
            fr.d.polygon([(xx - 240, 1120), (xx - 40, 1120), (xx + 380, -40), (xx + 180, -40)], fill=RED)
            fr.d.polygon([(xx - 190, 1120), (xx - 140, 1120), (xx + 280, -40), (xx + 230, -40)], fill=WHITE)
        # POW starburst
        pp = phase(tl, self.TCUT + 0.02, 0.28)
        if pp > 0:
            e = ease_elastic(clamp(pp * 1.6))
            rr = 250 * e * clamp(1.25 - (tl - self.TCUT) * 0.32)
            if rr > 10:
                starburst(fr, 800, 380, rr, rr * 0.62, RED, rot=tl * 0.8, n=14, ow=8, shadow=12, seed=9)
                stroke_text(fr, (800 + 5, 380 + 6), 'POW!', F('imp', 118), INK, INK, 0)
                stroke_text(fr, (800, 380), 'POW!', F('imp', 118), WHITE, INK, 9)
        # phrase
        pop_text(fr, (960, 520), '如果，换一种方式？', F('zh_b', 128), INK, tl, self.TCUT + 0.34, per=0.04, dur=0.32,
                 shadow=YEL, sh=(9, 0), bounce=0.5, bounce_amp=5.0)
        if tl > self.TCUT + 0.9:
            highlighter(fr, 300, 1660, 612, 34, YEL, phase(tl, self.TCUT + 0.9, 0.35), 0.85, 22)
        # mascot pops up happy
        hp = phase(tl, self.TCUT + 0.5, 0.4)
        if hp > 0:
            e = ease_elastic(hp)
            mascot(fr, 1500, lerp(980, 840, e), 250 * (0.6 + 0.4 * e), tl, pose='jump' if tl < self.TCUT + 0.75 else 'wave', look=(-0.6, -0.4), mouth='open')
            # hand-drawn arrow
            if tl > self.TCUT + 0.85:
                doodle_arrow(fr, bez((1320, 760), (1380, 690), (1350, 700), (1390, 720), 16), RED, 9, p=phase(tl, self.TCUT + 0.85, 0.3), head=26)
        tp = phase(tl, 0.06, 0.3)
        if tp > 0:
            e = ease_back(tp, 2.0)
            stamp(fr, 960, 78 - (1 - e) * 120, 520, 74, ang=0.02, fill=INK, r=12, sh=7, content=('做游戏，怎么这么多坑？', F('zh_b', 38), WHITE))
        confetti_draw(fr, [(1200 + i * 90, self.TCUT + 0.3 + i * 0.02, 460 + i * 20, [RED, YEL, TEAL, BLUE, PINK][i % 5], 16, i % 3) for i in range(10)], 0, tl)


# =====================================================================
# 4 - LOGO REVEAL  (11.4 - 15.4)
# =====================================================================
class LogoScene(SceneBase):
    def __init__(self):
        super().__init__(4.0, seed=4)
        r = random.Random(44)
        cols = [RED, BLUE, TEAL, PINK, ORANGE, GREEN, PURPLE, YEL]
        self.conf = [(r.uniform(0, W), 0.05 + r.uniform(0, 0.3), r.uniform(300, 520), cols[i % 8], r.uniform(12, 20), i % 3) for i in range(30)]
        self.conf2 = [(r.uniform(0, W), 1.9 + r.uniform(0, 0.5), r.uniform(280, 480), cols[(i + 4) % 8], r.uniform(10, 18), i % 3) for i in range(26)]
        self.pills = [('开源 免费', LIME), ('轻量', SKY), ('Fusion UI', ORANGE), ('2D / 3D', PINK), ('AI 原生', YEL)]
        self.px = [400, 630, 880, 1120, 1345]

    def draw(self, fr, tl):
        fr.img.paste(paper_bg())
        halftone(fr, (0, 0, 480, 380), BLUE, 15, 6, 'radial-in', 160)
        halftone(fr, (1440, 0, 1920, 380), PINK, 15, 6, 'radial-in', 160)
        halftone(fr, (0, 720, 420, 1080), TEAL, 15, 6, 'radial-in', 150)
        halftone(fr, (1500, 720, 1920, 1080), YEL, 15, 6, 'radial-in', 190)
        # starburst behind mascot
        bp = phase(tl, 0.02, 0.45)
        if bp > 0:
            e = ease_back(bp, 1.7)
            starburst(fr, 960, 318, 255 * e, 168 * e, YEL, rot=tl * 0.45, n=12, ow=7, shadow=12, seed=3)
        # mascot
        mp = phase(tl, 0.05, 0.5)
        if mp > 0:
            e = ease_elastic(mp)
            ms = 250 * (0.3 + 0.7 * e)
            my = 318 - math.sin(clamp(mp) * math.pi) * 110 + math.sin(tl * 3.1) * 5
            pose = 'wave' if tl > 1.55 else 'idle'
            lk = (-0.8, 0.2) if 0.5 < tl < 0.95 else ((0.8, 0.2) if 0.95 <= tl < 1.4 else (0, 0))
            mascot(fr, 960, my, ms, tl, pose=pose, look=lk, mouth='open' if tl > 1.55 else None)
        # wordmark
        pop_text(fr, (960, 622), 'GEngine 4.1', F('en_b', 144), BLUE, tl, 0.16, per=0.045, dur=0.38, sw=12, stroke=INK,
                 shadow=INK, sh=(8, 9), bounce=0.5, bounce_amp=5.5, track=2)
        # underline marker
        hp = phase(tl, 0.62, 0.35)
        if hp > 0:
            highlighter(fr, 470, 1450, 706, 30, RED, hp, 0.92, skew=22)
        sparkle(fr, 395, 545, 34 * bell(tl, 0.95, 0.5), YEL, tl * 2.0, outline=INK)
        sparkle(fr, 1535, 610, 30 * bell(tl, 1.35, 0.5), TEAL, -tl * 2.2, outline=INK)
        sparkle(fr, 1470, 520, 20 * bell(tl, 1.75, 0.45), PINK, tl * 1.7, outline=INK)
        # tagline typewriter
        typing(fr, '今天你想创造什么？', 960, 782, F('brush', 74), tl, 0.98, cps=12.0, fill=INK, anchor='m', cursor_col=RED)
        # sticker pills
        for i, (s, col) in enumerate(self.pills):
            pp = phase(tl, 1.86 + i * 0.085, 0.3)
            if pp > 0:
                e = ease_back(pp, 2.6)
                sc = 0.4 + 0.6 * e
                ang = (-0.07, 0.045, -0.03, 0.06, -0.05)[i] + math.sin(tl * 3 + i) * 0.012
                stamp(fr, self.px[i] + (5 - i) * 0 + i * 24, 892, 206, 66, ang=ang, fill=col, r=33, sh=6, scale=sc, alpha=smooth(pp * 3),
                      content=(s, F('zh_b', 31), INK), ow=4)
        # footer tech line
        fp = smooth(phase(tl, 2.35, 0.4))
        if fp > 0:
            text(fr, (960, 986), 'C++  ·  SDL2  ·  OPENGL 3.3 / VULKAN  ·  LUA 5.4  ·  BOX2D  ·  MIT', F('mono_b', 23), INK2, alpha=0.85 * fp)
        # corner tape
        tp = phase(tl, 0.1, 0.3)
        if tp > 0:
            e = ease_back(tp, 2.0)
            tape(fr, 190 - (1 - e) * 220, 86, 290, 50, PINK, ang=-0.07, text_='V4.1 · 2026', font=F('mono_b', 22))
        confetti_draw(fr, self.conf, 0, tl)
        confetti_draw(fr, self.conf2, 0, tl)


# =====================================================================
# 5 - BLUEPRINT  (15.4 - 23.0)
# =====================================================================
class BlueprintScene(SceneBase):
    def __init__(self):
        super().__init__(7.0, seed=5)
        self.TDRAG0 = 4.45
        self.TDRAG1 = 5.35
        self.TSNAP = 5.45
        # nodes: id, x, y, w, h, title, color, lines[(t, col)], row_h
        self.nodes = [
            dict(id='A', x=290, y=330, w=330, h=118, title='事件 On Update', col=TEAL, tag='EVENT', rows=[('每帧执行', INK)]),
            dict(id='B', x=700, y=350, w=350, h=216, title='分支 Branch', col=YEL, tag='FLOW',
                 rows=[('执行流', INK), ('条件:  ?', INK2), ('True', GREEN), ('False', RED)]),
            dict(id='C', x=1190, y=170, w=340, h=124, title='动作 Jump 跳跃', col=BLUE, tag='ACTION', rows=[('目标: Player', INK)]),
            dict(id='D', x=1600, y=205, w=300, h=112, title='粒子 Emit', col=PINK, tag='FX', rows=[('爆发 24 粒子', INK)]),
            dict(id='E', x=1190, y=530, w=340, h=132, title='Lua 函数', col=PURPLE, tag='LUA', rows=[('ge.play_sfx("jump")', GREEN)], mono=True),
            dict(id='F', x=560, y=690, w=330, h=112, title='按键 Key Down', col=GREEN, tag='INPUT', rows=[('键:  SPACE', INK)]),
        ]
        self.N = {n['id']: n for n in self.nodes}
        # wires: (from_id, from_port(0=out right, 'T','F','COND'), to_id, to_port(0=in left))
        self.wires = [('A', 'out', 'B', 'in'), ('B', 'T', 'C', 'in'), ('C', 'out', 'D', 'in'), ('B', 'F', 'E', 'in')]

    def _port(self, nid, which):
        n = self.N[nid]
        x, y, w, h = n['x'], n['y'], n['w'], n['h']
        if which in ('out', 'T', 'F'):
            if which == 'out':
                return (x + w, y + h / 2)
            if which == 'T':
                return (x + w, y + 78)
            return (x + w, y + 138)
        if which == 'COND':
            return (x, y + 108)
        return (x, y + h / 2)

    def _draw_node(self, fr, n, scale=1.0, tl=0.0, appear=1.0):
        x, y, w, h, col = n['x'], n['y'], n['w'], n['h'], n['col']
        hh = 44

        def cont(pd, ox, oy, ww, hh_):
            pd.rounded_rectangle([ox, oy, ox + ww, oy + hh], radius=12, fill=col, outline=INK, width=4)
            pd.rectangle([ox, oy + hh - 14, ox + ww, oy + hh], fill=col)
            pd.line([(ox, oy + hh), (ox + ww, oy + hh)], fill=INK, width=4)
            pd.text((ox + 14, oy + hh / 2), n['title'], font=F('zh_b', 25), fill=INK, anchor='lm')
            pd.text((ox + ww - 14, oy + hh / 2), n['tag'], font=F('mono_b', 14), fill=INK2, anchor='rm')
            ry = oy + hh + 36
            if n.get('mono'):
                pd.text((ox + 24, ry + 4), n['rows'][0][0], font=F('mono_b', 23), fill=n['rows'][0][1], anchor='lm')
            else:
                for (rt, rc) in n['rows']:
                    pd.text((ox + 26, ry), rt, font=F('zh_b' if rc is not INK else 'zh', 23), fill=rc, anchor='lm')
                    ry += 36
        stamp(fr, x + w / 2, y + h / 2, w, h, ang=0.0, fill=WHITE, r=16, sh=8, scale=scale, alpha=appear, content_fn=cont, ow=4)
        # ports
        for which in ('out', 'in', 'T', 'F'):
            if which in ('T', 'F') and n['id'] != 'B':
                continue
            if which == 'in' and n['id'] == 'A':
                continue
            if which == 'out' and n['id'] in ('D', 'E', 'F'):
                continue
            px, py = self._port(n['id'], which)
            circle(fr, px + 3, py + 4, 12 * scale, fill=with_a(INK, 0.45 * appear))
            circle(fr, px, py, 12 * scale, fill=WHITE, outline=INK, w=4)
            circle(fr, px, py, 5 * scale, fill=col)

    def draw(self, fr, tl):
        fr.img.paste(paper_bg())
        # tilted grid sheet
        sheet_p = phase(tl, 0.0, 0.32)
        se = ease_out(sheet_p)
        sw, shh = 1780, 830
        scx, scy = 960, 474 - (1 - se) * 60

        def sheet_content(pd, ox, oy, ww, hh):
            # blue grid inside
            for gx in range(0, ww, 46):
                pd.line([(ox + gx, oy), (ox + gx, oy + hh)], fill=(40, 70, 200, 30), width=2)
            for gy in range(0, hh, 46):
                pd.line([(ox, oy + gy), (ox + ww, oy + gy)], fill=(40, 70, 200, 30), width=2)
            pd.rounded_rectangle([ox + 22, oy + 20, ox + 300, oy + 66], radius=10, fill=with_a(SKY, 0.55), outline=INK, width=4)
            pd.text((ox + 161, oy + 43), 'player_jump — 逻辑图', font=F('zh_b', 23), fill=INK, anchor='mm')
        stamp(fr, scx, scy, sw, shh, ang=-0.014, fill=WHITE, r=20, sh=14, scale=0.92 + 0.08 * se, alpha=smooth(sheet_p * 2), content_fn=sheet_content, ow=5)
        # sheet offset helper: transform our design coords (designed on 0..1920, sheet center 960, 474, w 1780 -> left=70, top=59)
        # our node coordinates are in screen space already (sheet spans x 70..1850, y 59..889 after settle). ok.
        # wires
        for wi, (a, ap, b, bp_) in enumerate(self.wires):
            t0 = 0.35 + wi * 0.3
            p = phase(tl, t0, 0.34)
            if p <= 0:
                continue
            p0 = self._port(a, ap)
            p1 = self._port(b, bp_)
            if ap == 'out':
                c1 = (p0[0] + 90, p0[1]); c2 = (p1[0] - 90, p1[1])
            else:
                c1 = (p0[0] + 80, p0[1] + 10); c2 = (p1[0] - 80, p1[1] + (60 if bp_ == 'in' else 0))
            pts = bez(p0, c1, c2, p1, 26)
            pp = bez_partial(pts, ease_out(p))
            fr.d.line(pp, fill=INK, width=11, joint='curve')
            fr.d.line(pp, fill=WHITE, width=4, joint='curve')
            # flowing dashes
            if p >= 1:
                for k in range(3):
                    f = ((tl * 0.55 + k / 3.0 + wi * 0.13) % 1.0)
                    idx = int(f * (len(pts) - 1))
                    q = pts[idx]
                    circle(fr, q[0], q[1], 8, fill=YEL, outline=INK, w=3)
        # dragged red wire from F.out to B.COND
        dp = phase(tl, self.TDRAG0, self.TDRAG1 - self.TDRAG0)
        pF = self._port('F', 'out')
        pBc = self._port('B', 'COND')
        curve = bez(pF, (pF[0] + 120, pF[1] - 20), (pBc[0] - 160, pBc[1] + 80), pBc, 30)
        if dp > 0:
            pe = ease_io(dp)
            pp = bez_partial(curve, pe)
            fr.d.line(pp, fill=INK, width=13, joint='curve')
            fr.d.line(pp, fill=RED, width=6, joint='curve')
            cx_, cy_ = pp[-1]
            if tl < self.TDRAG1 + 0.02:
                cursor_arrow(fr, cx_ + 2, cy_ - 2, 1.7, ang=-0.15)
        # snap burst
        sb = phase(tl, self.TSNAP, 0.3)
        if sb > 0:
            e = ease_elastic(clamp(sb * 1.6))
            rr = 80 * e * clamp(1.3 - (tl - self.TSNAP) * 0.9)
            if rr > 6:
                starburst(fr, pBc[0] - 4, pBc[1], rr, rr * 0.5, YEL, rot=tl * 2, n=10, ow=5, shadow=5, seed=6)
                stroke_text(fr, (pBc[0] - 66, pBc[1] + 42), '叮!', F('zh_b', 40), YEL, INK, 8)
        # nodes with appearance + cascade boings
        for i, n in enumerate(self.nodes):
            ap = phase(tl, 0.14 + i * 0.11, 0.3)
            if ap <= 0:
                continue
            e = ease_back(ap, 2.2)
            sc = 0.55 + 0.45 * e
            tb = self.TSNAP + 0.06 + i * 0.13
            sc += 0.10 * bell(tl, tb, 0.2)
            if n['id'] == 'B':
                sc += 0.10 * bell(tl, self.TSNAP, 0.2)
            self._draw_node(fr, n, scale=sc, tl=tl, appear=smooth(ap * 3))
        # mascot sitting on sheet's top-right corner
        mp = phase(tl, 0.5, 0.35)
        if mp > 0:
            me = ease_back(mp, 2.0)
            pose = 'point' if tl < self.TDRAG0 else ('idle' if tl < self.TSNAP else 'jump' if tl < self.TSNAP + 0.3 else 'wave')
            mascot(fr, 1750, 108 - (1 - me) * -130 + math.sin(tl * 3.2) * 4, 128, tl, pose=pose, look=(-1, 0.3), mouth='open' if tl > self.TSNAP else None)
        # captions
        tp = phase(tl, 0.85, 0.4)
        if tp > 0:
            pop_text(fr, (960, 948), '拖拽连线，写出你的第一个游戏逻辑。', F('zh_b', 80), INK, tl, 0.85, per=0.03, dur=0.32,
                     shadow=(150, 140, 120), sh=(4, 5), bounce=0.45, bounce_amp=3.0)
        sp = phase(tl, 1.45, 0.4)
        if sp > 0:
            highlighter(fr, 610, 1310, 1024, 42, YEL, sp, 0.9, 14)
            text(fr, (960, 1020), '零代码上手  ·  GESheet 事件表  ·  预设行为  ·  蓝图可直接调用 Lua 函数', F('zh', 34), INK, alpha=smooth(sp * 1.5))
        tpp = phase(tl, 0.08, 0.3)
        if tpp > 0:
            e = ease_back(tpp, 2.0)
            tape(fr, 210 - (1 - e) * 240, 40, 300, 52, SKY, ang=-0.05, text_='蓝图 · BLUEPRINT', font=F('zh_b', 24))


# =====================================================================
# 6 - DUO: blueprint <-> lua  (23.0 - 30.8)
# =====================================================================
class DuoScene(SceneBase):
    def __init__(self):
        super().__init__(6.6, seed=6)
        K, FN, STR, COM, NUM, W_ = PURPLE, RED, ORANGE, GREY, TEAL, INK
        self.lines = [
            [('-- ', COM), ('player.gelua', COM)],
            [('local ', K), ('player ', W_), ('= ', W_), ('ge.', W_), ('find', FN), ('("Player")', STR)],
            [('function ', K), ('jump_logic', FN), ('()', W_)],
            [('  player:', W_), ('jump', FN), ('(', W_), ('12', NUM), (')', W_)],
            [('  ge:', W_), ('play_sfx', FN), ('(', W_), ('"jump"', STR), (')', W_)],
            [('  ge:', W_), ('run_blueprint', FN), ('(', W_), ('"JumpFX"', STR), (')', W_)],
            [('end', K)],
            [('ge.', W_), ('on', FN), ('(', W_), ('"key_space"', STR), (', ', W_), ('jump_logic', FN), (')', W_)],
            [('ge.', W_), ('run_blueprint', FN), ('(', W_), ('"JumpFX"', STR), (')', W_)],
        ]
        self.CPS = 42.0
        self.TTYPE = 0.72
        self.flat = []
        self.line_start = []
        acc = 0
        for li, toks in enumerate(self.lines):
            self.line_start.append(acc)
            for ch in ''.join(t for t, _ in toks):
                self.flat.append((li, ch))
                acc += 1
            self.flat.append((li, None))
            acc += 1
        self.line_len = [sum(len(t) for t, _ in toks) for toks in self.lines]
        self.line_end = []
        a = 0
        for L in self.line_len:
            self.line_end.append(self.TTYPE + (a + L) / self.CPS)
            a += L + 1
        self.t_line6 = self.line_end[5]

    def plane(self, fr, x, y, ang, col=WHITE, sc=1.0, alpha=1.0):
        pts = poly_rot(x, y, [(-34 * sc, -4 * sc), (34 * sc, 0), (-26 * sc, 20 * sc), (-18 * sc, 6 * sc)], ang)
        fr.d.polygon([(p[0] + 4, p[1] + 5) for p in pts], fill=with_a(INK, 0.35 * alpha))
        fr.d.polygon(pts, fill=with_a(col, alpha), outline=with_a(INK, alpha))
        fr.d.line(pts + [pts[0]], fill=with_a(INK, alpha), width=max(3, int(4 * sc)), joint='curve')
        fr.d.line([pts[0], pts[3], pts[1]], fill=with_a(INK, alpha), width=max(2, int(3 * sc)))

    def draw(self, fr, tl):
        fr.img.paste(paper_bg())
        halftone(fr, (0, 0, 380, 320), SKY, 15, 6, 'radial-in', 150)
        halftone(fr, (1520, 740, 1920, 1080), PURPLE, 15, 6, 'radial-in', 150)
        # ---------------- left card: mini blueprint
        lx, ly = 420, 438
        bob = math.sin(tl * 1.6) * 0.008
        lrot = -0.022 + bob

        def left_cont(pd, ox, oy, ww, hh):
            pd.rounded_rectangle([ox + 20, oy + 18, ox + 232, oy + 60], radius=8, fill=with_a(TEAL, 1), outline=INK, width=3)
            pd.text((ox + 126, oy + 39), '跳跃 (Jump)', font=F('zh_b', 22), fill=INK, anchor='mm')
            nodes = [(ox + 46, oy + 110, 150, 74, YEL, '每帧'), (ox + 240, oy + 230, 150, 74, BLUE, 'Branch'),
                     (ox + 430, oy + 110, 176, 74, PINK, 'JumpFX')]
            # wires
            pd.line([(ox + 196, oy + 147), (ox + 260, oy + 230)], fill=INK, width=4)
            pd.line([(ox + 390, oy + 250), (ox + 470, oy + 150)], fill=INK, width=4)
            for (x, y, w, h, col, t) in nodes:
                pd.rounded_rectangle([x + 4, y + 5, x + w + 4, y + h + 5], radius=10, fill=INK)
                pd.rounded_rectangle([x, y, x + w, y + h], radius=10, fill=WHITE, outline=INK, width=4)
                pd.rounded_rectangle([x, y, x + w, y + 26], radius=10, fill=col, outline=INK, width=3)
                pd.rectangle([x, y + 16, x + w, y + 26], fill=col)
                pd.line([(x, y + 26), (x + w, y + 26)], fill=INK, width=3)
                pd.text((x + w / 2, y + 52), t, font=F('zh_b', 24), fill=INK, anchor='mm')
                pd.ellipse([x - 9, y + h / 2 - 9, x + 9, y + h / 2 + 9], fill=WHITE, outline=INK, width=3)
                pd.ellipse([x + w - 9, y + h / 2 - 9, x + w + 9, y + h / 2 + 9], fill=WHITE, outline=INK, width=3)
        bp = phase(tl, 0.0, 0.4)
        if bp > 0:
            be = ease_back(bp, 1.9)
            stamp(fr, lx, ly + (1 - be) * 40, 640, 560, ang=lrot, fill=WHITE, r=22, sh=12, scale=0.8 + 0.2 * be, alpha=smooth(bp * 3), content_fn=left_cont, ow=5)
        # jumping mini mascot on left card (bouncing loop)
        if tp_ok := (bp > 0.6):
            jp = (tl * 1.1) % 1.0
            mj_y = 400 - abs(math.sin(jp * math.pi)) * 70
            mascot(fr, 560, mj_y, 74, tl, pose='jump' if jp < 0.5 else 'idle', look=(0.6, -0.3), shadow=False)
        # ---------------- right card: code terminal
        rx, ry, rw, rh = 1410, 400, 760, 560
        rp = phase(tl, 0.08, 0.4)

        def right_cont(pd, ox, oy, ww, hh):
            pd.rounded_rectangle([ox, oy, ox + ww, oy + 52], radius=18, fill=(38, 36, 46), outline=INK, width=4)
            pd.rectangle([ox, oy + 30, ox + ww, oy + 52], fill=(38, 36, 46))
            pd.line([(ox, oy + 52), (ox + ww, oy + 52)], fill=INK, width=4)
            for k, cc in enumerate((RED, YEL, GREEN)):
                pd.ellipse([ox + 22 + k * 28, oy + 17, ox + 40 + k * 28, oy + 35], fill=cc, outline=INK, width=3)
            pd.text((ox + ww / 2 + 10, oy + 26), 'player.gelua', font=F('mono_b', 24), fill=WHITE, anchor='mm')
            pd.rounded_rectangle([ox + ww - 84, oy + 12, ox + ww - 18, oy + 40], radius=14, fill=GREEN, outline=INK, width=3)
            pd.text((ox + ww - 51, oy + 26), 'Lua', font=F('mono_b', 18), fill=INK, anchor='mm')
        if rp > 0:
            re = ease_back(rp, 1.9)
            stamp(fr, rx + (1 - re) * 60, ry, rw, rh, ang=0.014, fill=(32, 30, 40), r=20, sh=12, scale=0.8 + 0.2 * re, alpha=smooth(rp * 3), content_fn=right_cont, ow=5)
        # code text
        if rp > 0.5:
            ca = smooth(phase(tl, 0.3, 0.3))
            fc = F('mono_b', 25)
            cw = fc.getlength('M')
            tx0 = rx - rw / 2 + 40
            ty0 = ry - rh / 2 + 98
            lh = 48
            n = int(clamp((tl - self.TTYPE) * self.CPS, 0, len(self.flat)))
            cur_line, cur_col = 0, 0
            for i in range(n):
                li, ch = self.flat[i]
                if ch is None:
                    cur_line, cur_col = li + 1, 0
                else:
                    cur_line, cur_col = li, i - self.line_start[li]
            # highlighter per line as it completes (yellow marker behind code)
            for li in range(len(self.lines)):
                hp = phase(tl, self.line_end[li], 0.22)
                if hp > 0:
                    yy = ty0 + li * lh
                    hlw = cw * (self.line_len[li] + 1) + 30
                    xe = tx0 + hlw * ease_out(hp)
                    fr.d.rectangle([tx0 - 12, yy - 21, xe, yy + 21], fill=with_a(YEL if li in (2, 5, 8) else (255, 236, 150), 0.42))
            for li, toks in enumerate(self.lines):
                ly_ = ty0 + li * lh
                if li > cur_line or tl < self.TTYPE:
                    break
                if li == cur_line and cur_col == 0 and n <= self.line_start[li] and li > 0:
                    # show line only when reached
                    if tl < self.TTYPE + self.line_start[li] / self.CPS:
                        break
                text(fr, (tx0 - 34, ly_), str(li + 1), F('mono', 19), (120, 114, 130), anchor='rm', alpha=0.9 * ca)
                limit = 10 ** 9 if (li < cur_line or tl >= self.line_end[li]) else cur_col
                cx_ = tx0
                for tk, col in toks:
                    if limit <= 0:
                        break
                    s = tk[:limit]
                    limit -= len(tk)
                    if s:
                        fr.d.text((cx_, ly_), s, font=fc, fill=with_a(col if col is not GREY else (150, 144, 150), ca), anchor='lm')
                        cx_ += cw * len(s)
            # blinking cursor
            if tl > self.TTYPE and (int(tl * 5) % 2 == 0) and tl < self.line_end[-1] + 0.6:
                fr.d.rectangle([tx0 + cur_col * cw - 2, ty0 + cur_line * lh - 16, tx0 + cur_col * cw + cw * 0.75, ty0 + cur_line * lh + 18], fill=with_a(SKY, 0.9))
            # "运行" badge appears when finished
            done = phase(tl, self.line_end[-1] + 0.05, 0.3)
            if done > 0:
                e = ease_back(done, 2.2)
                stamp(fr, rx + 150, ry + rh / 2 - 42, 250, 56, ang=-0.05, fill=GREEN, r=28, sh=5, scale=0.5 + 0.5 * e, alpha=smooth(done * 3),
                      content=('JumpFX 已加载', F('zh_b', 24), INK), ow=4)
        # ---------------- center badge
        bcx, bcy = 880, 404
        bp2 = phase(tl, 0.45, 0.42)
        if bp2 > 0:
            e = ease_back(bp2, 2.2)
            r = 92 * e
            wob = math.sin(tl * 2.6) * 0.22
            shadow = circle(fr, bcx + 7, bcy + 8, r, fill=INK)
            circle(fr, bcx, bcy, r, fill=WHITE, outline=INK, w=8)
            # two arc arrows rotating slightly
            bb = [bcx - 52, bcy - 52, bcx + 52, bcy + 52]
            fr.d.arc(bb, 200 + math.degrees(wob) * 0.6, 336 + math.degrees(wob) * 0.6, fill=BLUE, width=13)
            ang = math.radians(336 + math.degrees(wob) * 0.6)
            arrowhead(fr, (bcx + math.cos(ang) * 52, bcy + math.sin(ang) * 52), ang + math.pi / 2, 24, BLUE)
            fr.d.arc(bb, 20 - math.degrees(wob) * 0.6, 156 - math.degrees(wob) * 0.6, fill=RED, width=13)
            ang = math.radians(156 - math.degrees(wob) * 0.6)
            arrowhead(fr, (bcx + math.cos(ang) * 52, bcy + math.sin(ang) * 52), ang - math.pi / 2, 24, RED)
            stamp(fr, bcx, bcy + 142, 190, 58, ang=0.03 + wob * 0.12, fill=YEL, r=12, sh=6, scale=min(1.0, 0.5 + 0.5 * e),
                  content=('双向互通', F('zh_b', 32), INK), ow=4)
        # ---------------- paper planes
        # left -> right
        for k, ev in enumerate([1.45, 2.75, 4.05, 5.35, 6.65]):
            q = phase(tl, ev, 0.7)
            if 0 < q < 1:
                e = ease_io(q)
                path = bez((700, 240), (820, 150), (1000, 190), (1180, 250), 40)
                idx = int(e * (len(path) - 1))
                x, y = path[idx]
                x2, y2 = path[min(len(path) - 1, idx + 1)]
                ang = math.atan2(y2 - y, x2 - x)
                for j in range(1, 7):
                    jj = idx - j * 2
                    if jj >= 0:
                        circle(fr, path[jj][0], path[jj][1], 7 - j * 0.7, fill=SKY, outline=INK, w=2)
                self.plane(fr, x, y, ang, SKY, 1.05)
        # right -> left
        for k, ev in enumerate([self.t_line6 + 0.05, self.t_line6 + 1.35, self.t_line6 + 2.65]):
            q = phase(tl, ev, 0.72)
            if 0 < q < 1:
                e = ease_io(q)
                path = bez((1050, 540), (1010, 640), (860, 600), (720, 520), 40)
                idx = int(e * (len(path) - 1))
                x, y = path[idx]
                x2, y2 = path[max(0, idx - 1)]
                ang = math.atan2(y - y2, x - x2)
                for j in range(1, 7):
                    jj = idx - j * 2
                    if jj >= 0:
                        circle(fr, path[jj][0], path[jj][1], 7 - j * 0.7, fill=PINK, outline=INK, w=2)
                self.plane(fr, x, y, ang, PINK, 1.05)
        # captions under cards
        cp = smooth(phase(tl, 0.9, 0.4))
        if cp > 0:
            stamp(fr, 420, 762, 520, 58, ang=-0.012, fill=WHITE, r=14, sh=5, alpha=cp, ow=4,
                  content=[('蓝图调用 Lua 函数', F('zh', 26), INK2), ('jump_logic() → 粉色飞机', F('zh_b', 24), PURPLE)], )
            stamp(fr, 1420, 758, 520, 58, ang=0.012, fill=WHITE, r=14, sh=5, alpha=cp, ow=4,
                  content=[('Lua 运行蓝图资源', F('zh', 26), INK2), ('ge.run_blueprint("JumpFX")', F('mono_b', 24), RED)])
        # headline
        pop_text(fr, (960, 892), '蓝图与 Lua，双向互通', F('zh_b', 96), INK, tl, 2.35, per=0.035, dur=0.32,
                 shadow=(150, 140, 120), sh=(5, 6), bounce=0.45, bounce_amp=4.0)
        if tl > 2.9:
            highlighter(fr, 520, 1400, 956, 26, YEL, phase(tl, 2.9, 0.4), 0.9, 16)
        sp = smooth(phase(tl, 3.3, 0.4))
        text(fr, (960, 1008), '新手拖蓝图  ·  进阶写 Lua  ·  内置脚本编辑器：语法高亮 / 自动补全 / 热运行', F('zh', 30), INK2, alpha=0.95 * sp)
        # corner tape
        tp = phase(tl, 0.05, 0.3)
        if tp > 0:
            e = ease_back(tp, 2.0)
            tape(fr, 168 - (1 - e) * 240, 70, 250, 50, LIME, ang=-0.06, text_='DUO · 双向', font=F('zh_b', 24))
        # mascot top center divider
        mp = phase(tl, 0.35, 0.4)
        if mp > 0:
            e = ease_elastic(mp)
            mascot(fr, 880, 168 + math.sin(tl * 3) * 5, 120 * (0.4 + 0.6 * e), tl, pose='idle', look=(-0.5 if 1.0 < tl < 2.4 else (0.5 if 3.0 < tl < 4.4 else 0), 0.3))