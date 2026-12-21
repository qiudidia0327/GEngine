#!/usr/bin/env python3
"""Generates every procedural asset for the DEAD GRID zombie roguelike template.

Outputs (all deterministic, no third-party libraries needed):
  assets/textures/floor.png     seamless dark concrete/asphalt arena tile (128x128)
  assets/textures/zombies.png   8x4 sprite sheet, 64px frames: 4 rows of zombie types,
                                columns 0..3 = walk cycle, columns 4..7 = attack pose
  assets/textures/player.png    64x64 top-down survivor (faces camera; gun is drawn separately)
  assets/textures/gun.png       48x20 rifle pointing right
  assets/textures/bullet.png    32x16 glowing energy bolt pointing right
  assets/textures/gem.png       32x32 XP shard
  assets/scenes/main.gescene    orthographic 2D scene with the game script attached
  project.geproj                template metadata
"""
import math
import os
import random
import struct
import zlib

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))


# --------------------------------------------------------------------------- PNG helpers
class Canvas:
    def __init__(self, w, h, clear=(0, 0, 0, 0)):
        self.w = w
        self.h = h
        self.px = bytearray(bytes(clear) * (w * h))

    def get(self, x, y):
        if 0 <= x < self.w and 0 <= y < self.h:
            i = (y * self.w + x) * 4
            return self.px[i], self.px[i + 1], self.px[i + 2], self.px[i + 3]
        return 0, 0, 0, 0

    def put(self, x, y, c):
        if len(c) == 3:
            c = (c[0], c[1], c[2], 255)
        if 0 <= x < self.w and 0 <= y < self.h:
            i = (y * self.w + x) * 4
            self.px[i:i + 4] = bytes((max(0, min(255, int(c[0]))), max(0, min(255, int(c[1]))),
                                      max(0, min(255, int(c[2]))), max(0, min(255, int(c[3])))))

    def blend(self, x, y, c):
        if len(c) == 3:
            c = (c[0], c[1], c[2], 255)
        if not (0 <= x < self.w and 0 <= y < self.h):
            return
        i = (y * self.w + x) * 4
        a = c[3] / 255.0
        if a >= 0.999:
            self.px[i:i + 4] = bytes((int(c[0]), int(c[1]), int(c[2]), 255))
            return
        da = self.px[i + 3] / 255.0
        oa = a + da * (1.0 - a)
        if oa <= 0.0001:
            return
        for k in range(3):
            self.px[i + k] = int((c[k] * a + self.px[i + k] * da * (1.0 - a)) / oa)
        self.px[i + 3] = int(oa * 255)

    def rect(self, x0, y0, x1, y1, c):
        for y in range(int(y0), int(y1)):
            for x in range(int(x0), int(x1)):
                self.put(x, y, c)

    def ellipse(self, cx, cy, rx, ry, c, blend=False):
        if len(c) == 3:
            c = (c[0], c[1], c[2], 255)
        if rx <= 0 or ry <= 0:
            return
        for y in range(int(cy - ry) - 1, int(cy + ry) + 2):
            for x in range(int(cx - rx) - 1, int(cx + rx) + 2):
                dx = (x + 0.5 - cx) / rx
                dy = (y + 0.5 - cy) / ry
                d = dx * dx + dy * dy
                if d <= 1.0:
                    # soft antialias fringe on the boundary
                    if d > 0.82 and c[3] >= 200:
                        aa = (1.0 - d) / 0.18
                        cc = (c[0], c[1], c[2], int(c[3] * min(1.0, aa)))
                        if blend:
                            self.blend(x, y, cc)
                        else:
                            self.put(x, y, cc)
                    else:
                        if blend:
                            self.blend(x, y, c)
                        else:
                            self.put(x, y, c)

    def thick_line(self, x0, y0, x1, y1, r, c, blend=False):
        steps = max(2, int(max(abs(x1 - x0), abs(y1 - y0)) * 2))
        for i in range(steps + 1):
            t = i / steps
            x = x0 + (x1 - x0) * t
            y = y0 + (y1 - y0) * t
            self.ellipse(x, y, r, r, c, blend)

    def save(self, path):
        raw = bytearray()
        stride = self.w * 4
        for y in range(self.h):
            raw.append(0)
            raw.extend(self.px[y * stride:(y + 1) * stride])

        def chunk(tag, data):
            return (struct.pack('>I', len(data)) + tag + data +
                    struct.pack('>I', zlib.crc32(tag + data) & 0xffffffff))

        png = b'\x89PNG\r\n\x1a\n'
        png += chunk(b'IHDR', struct.pack('>IIBBBBB', self.w, self.h, 8, 6, 0, 0, 0))
        png += chunk(b'IDAT', zlib.compress(bytes(raw), 9))
        png += chunk(b'IEND', b'')
        os.makedirs(os.path.dirname(path), exist_ok=True)
        with open(path, 'wb') as f:
            f.write(png)


def shade(c, mul):
    return (max(0, min(255, c[0] * mul)), max(0, min(255, c[1] * mul)),
            max(0, min(255, c[2] * mul)), c[3] if len(c) > 3 else 255)


def mix(a, b, t):
    return tuple(a[k] + (b[k] - a[k]) * t for k in range(4))


OUTLINE = (10, 12, 16, 255)


# --------------------------------------------------------------------------- floor tile
def gen_floor():
    W = H = 128
    rng = random.Random(1337)
    c = Canvas(W, H, (30, 34, 42, 255))
    # base mottled concrete (periodic noise via wrapped blobs)
    for _ in range(160):
        cx, cy = rng.uniform(0, W), rng.uniform(0, H)
        r = rng.uniform(4, 16)
        tone = rng.choice([(26, 30, 38), (36, 41, 50), (40, 46, 56), (33, 38, 47)])
        for dy in range(-int(r), int(r) + 1):
            for dx in range(-int(r), int(r) + 1):
                if dx * dx + dy * dy <= r * r:
                    x = int(cx + dx) % W
                    y = int(cy + dy) % H
                    c.blend(x, y, (tone[0], tone[1], tone[2], 26))
    # faint tile seams (wrapped): every 64 px cross
    for i in range(W):
        for t in range(2):
            c.blend(i, (0 + t) % H, (14, 17, 22, 150))
            c.blend((0 + t) % W, i, (14, 17, 22, 150))
        c.blend(i, 1, (58, 70, 86, 40))
        c.blend(1, i, (58, 70, 86, 40))
    # cracks
    for _ in range(5):
        x, y = rng.uniform(8, W - 8), rng.uniform(8, H - 8)
        ang = rng.uniform(0, math.tau)
        for _ in range(rng.randint(8, 20)):
            ang += rng.uniform(-0.7, 0.7)
            nx = x + math.cos(ang) * 2.0
            ny = y + math.sin(ang) * 2.0
            c.blend(int(nx) % W, int(ny) % H, (15, 17, 22, 170))
            x, y = nx % W, ny % H
    # teal moss specks + hazard chips
    for _ in range(26):
        x, y = rng.randrange(W), rng.randrange(H)
        c.blend(x, y, rng.choice([(38, 96, 88, 110), (34, 74, 80, 100), (92, 44, 54, 90)]))
    # tiny center bolt dots in tile
    c.ellipse(32, 32, 2.2, 2.2, (16, 19, 25, 220))
    c.blend(31, 31, (86, 104, 124, 130))
    c.ellipse(96, 96, 2.2, 2.2, (16, 19, 25, 220))
    c.blend(95, 95, (86, 104, 124, 130))
    c.save(os.path.join(ROOT, 'assets', 'textures', 'floor.png'))


# --------------------------------------------------------------------------- zombies atlas
ZOMBIE_KINDS = [
    # name, skin, shirt, pants, eye, detail accent
    dict(name='shambler', skin=(92, 168, 92), shirt=(70, 84, 112), pants=(42, 48, 66),
         eye=(255, 224, 84), accent=(148, 214, 128), scale=1.0, bulk=1.0),
    dict(name='runner', skin=(186, 196, 86), shirt=(168, 62, 58), pants=(58, 46, 44),
         eye=(255, 120, 50), accent=(238, 232, 120), scale=0.93, bulk=0.86),
    dict(name='brute', skin=(140, 108, 176), shirt=(64, 58, 84), pants=(44, 38, 56),
         eye=(88, 228, 255), accent=(196, 172, 236), scale=1.12, bulk=1.32),
    dict(name='boss', skin=(206, 58, 70), shirt=(42, 36, 46), pants=(30, 26, 34),
         eye=(255, 240, 170), accent=(255, 116, 92), scale=1.24, bulk=1.42),
]


def draw_zombie_frame(c, ox, oy, kind, frame, attack=False):
    s = kind['scale']
    b = kind['bulk']
    skin = kind['skin']
    shirt = kind['shirt']
    pants = kind['pants']
    eye = kind['eye']
    accent = kind['accent']
    phase = frame % 4
    bob = [0, 1, 0, -1][phase]
    swing = [-1.0, 0.0, 1.0, 0.0][phase]
    cx = ox + 32
    # baked soft ground shadow (not scaled for boss to keep inside frame)
    c.ellipse(ox + 32, oy + 52, 15 * min(s, 1.1), 4.6 * min(s, 1.1), (0, 0, 0, 105), blend=True)
    cy = oy + 31 + bob
    # ---- legs (behind torso)
    leg_w = 5.5 * b * s
    lx0 = cx - 8 * b * s - swing * 1.8 * s
    lx1 = cx + 2.5 * b * s + swing * 1.8 * s
    for lx in (lx0, lx1):
        c.ellipse(lx + leg_w / 2 + 1.5, oy + 45.5, leg_w * 0.72 + 1.4, 6.2 * s + 1.6, OUTLINE)
        c.ellipse(lx + leg_w / 2, oy + 45, leg_w * 0.68, 5.8 * s, pants)
        c.ellipse(lx + leg_w / 2 - 1.0, oy + 47.5, leg_w * 0.66, 1.8 * s, shade(pants, 0.55))
    # ---- torso outline + body
    rx = 11.5 * b * s
    ry = 14.5 * s
    c.ellipse(cx, cy + 4, rx + 2.2, ry + 2.2, OUTLINE)
    c.ellipse(cx, cy + 4, rx, ry, shirt)
    # torso shading (volume) + belly highlight
    c.ellipse(cx - rx * 0.25, cy + 1, rx * 0.55, ry * 0.6, shade(shirt, 1.22), blend=True)
    c.ellipse(cx + rx * 0.2, cy + ry * 0.75, rx * 0.75, ry * 0.35, shade(shirt, 0.62), blend=True)
    # torn shirt holes showing skin
    c.ellipse(cx + rx * 0.3, cy + 5 * s, 3.4 * s, 2.6 * s, skin)
    c.ellipse(cx - rx * 0.35, cy + 9 * s, 2.4 * s, 2.2 * s, shade(skin, 0.85))
    # belt
    c.rect(cx - rx + 1.5, cy + ry * 0.62, cx + rx - 1.5, cy + ry * 0.62 + 2.2 * s, (26, 28, 34, 255))
    c.rect(cx - 2.2 * s, cy + ry * 0.62 - 0.4, cx + 2.2 * s, cy + ry * 0.62 + 2.6 * s, (150, 132, 74, 255))
    # ---- arms (raised zombie pose, alternate with walk cycle)
    arm_raise = 4.5 * s if not attack else 7.5 * s
    for side, sx in ((-1, -1), (1, 1)):
        shx = cx + side * rx * 0.82
        shy = cy - 2 * s
        swing_side = swing * side
        hx = cx + side * (rx + 8.5 * s) + swing_side * 1.5 * s
        hy = cy - 2 * s - arm_raise + swing_side * 2.2 * s
        arm_r = 4.6 * b * s * 0.9
        c.thick_line(shx, shy, hx, hy, arm_r + 2.0, OUTLINE)
        c.thick_line(shx, shy, hx, hy, arm_r, shirt)
        # sleeve torn: forearm skin
        mx = shx + (hx - shx) * 0.55
        my = shy + (hy - shy) * 0.55
        c.thick_line(mx, my, hx, hy, arm_r * 0.82, skin)
        c.ellipse(hx, hy, arm_r * 1.05, arm_r * 1.05, OUTLINE)
        c.ellipse(hx, hy, arm_r * 0.92, arm_r * 0.92, skin)
        # finger scar/highlight
        c.ellipse(hx - side * 1.0, hy - 1.2, arm_r * 0.45, arm_r * 0.4, shade(skin, 1.25), blend=True)
    # ---- head
    hr = 11.5 * s
    hy_c = cy - 12.5 * s
    c.ellipse(cx, hy_c, hr + 2.2, hr + 2.0, OUTLINE)
    c.ellipse(cx, hy_c, hr, hr * 0.95, skin)
    # skull highlight & jaw shade
    c.ellipse(cx - hr * 0.3, hy_c - hr * 0.35, hr * 0.5, hr * 0.4, shade(skin, 1.22), blend=True)
    c.ellipse(cx, hy_c + hr * 0.62, hr * 0.78, hr * 0.34, shade(skin, 0.68), blend=True)
    # type-specific head decoration
    if kind['name'] == 'runner':
        # red headband trailing
        c.rect(cx - hr, hy_c - hr * 0.42, cx + hr, hy_c - hr * 0.14, (196, 48, 48, 255))
        c.thick_line(cx - hr, hy_c - hr * 0.28, cx - hr - 6 * s, hy_c - hr * 0.1 + swing * 2, 1.6, (196, 48, 48, 255))
    elif kind['name'] == 'brute':
        # metal jaw plate + bolts
        c.ellipse(cx, hy_c + hr * 0.5, hr * 0.66, hr * 0.34, (92, 104, 124, 255))
        c.ellipse(cx, hy_c + hr * 0.46, hr * 0.58, hr * 0.25, (126, 142, 168, 255))
        c.ellipse(cx - hr * 0.42, hy_c + hr * 0.48, 1.7, 1.7, (34, 40, 52, 255))
        c.ellipse(cx + hr * 0.42, hy_c + hr * 0.48, 1.7, 1.7, (34, 40, 52, 255))
    elif kind['name'] == 'boss':
        # horns + crown of spikes
        for side in (-1, 1):
            bx0 = cx + side * hr * 0.55
            c.ellipse(bx0 + side * 4.5 * s + 1.2, hy_c - hr * 0.86 - 1.2, 4.6 * s + 1.5, 7.2 * s + 1.5, OUTLINE)
            c.ellipse(bx0 + side * 4.5 * s, hy_c - hr * 0.86, 4.2 * s, 6.6 * s, (238, 214, 168, 255))
            c.ellipse(bx0 + side * 4.5 * s - side * 1.0, hy_c - hr * 0.86 - 1.5, 1.8 * s, 2.8 * s, shade((238, 214, 168), 1.18), blend=True)
        # crown spikes on top
        for k in range(-1, 2):
            c.ellipse(cx + k * 5.2 * s, hy_c - hr * 0.92, 2.2 * s, 3.4 * s, (148, 40, 46, 255))
            c.ellipse(cx + k * 5.2 * s, hy_c - hr * 1.0 - 1.0, 1.2 * s, 1.8 * s, (255, 150, 96, 255))
    elif kind['name'] == 'shambler':
        # exposed brain patch + hair tuft
        c.ellipse(cx + hr * 0.1, hy_c - hr * 0.72, hr * 0.36, hr * 0.22, (26, 28, 34, 255))
        c.ellipse(cx + hr * 0.1, hy_c - hr * 0.72, hr * 0.28, hr * 0.15, (226, 148, 156, 255))
    # ---- face: glowing eyes
    eye_y = hy_c - 1.2 * s
    eye_dx = hr * 0.42
    eye_rx = 3.1 * s if kind['name'] != 'runner' else 2.6 * s
    eye_ry = 2.5 * s if kind['name'] != 'runner' else 1.9 * s
    for side in (-1, 1):
        ex = cx + side * eye_dx
        # eye socket
        c.ellipse(ex, eye_y, eye_rx + 2.0, eye_ry + 2.0, (18, 20, 26, 255))
        # glow halo (alpha blend)
        c.ellipse(ex, eye_y, eye_rx + 2.6, eye_ry + 2.4, (eye[0], eye[1], eye[2], 70), blend=True)
        c.ellipse(ex, eye_y, eye_rx, eye_ry, eye)
        c.ellipse(ex - 0.6, eye_y - 0.6, eye_rx * 0.42, eye_ry * 0.42, (255, 255, 255, 255))
    # angry brow
    c.thick_line(cx - hr * 0.72, eye_y - 4.6 * s, cx - hr * 0.16, eye_y - 2.2 * s, 1.5 * s, OUTLINE)
    c.thick_line(cx + hr * 0.72, eye_y - 4.6 * s, cx + hr * 0.16, eye_y - 2.2 * s, 1.5 * s, OUTLINE)
    # mouth with teeth + blood
    my = hy_c + hr * 0.48
    if kind['name'] != 'brute':
        c.ellipse(cx, my, hr * 0.46, hr * 0.24, (24, 14, 16, 255))
        for k in range(-2, 3):
            tx = cx + k * hr * 0.16
            c.rect(tx - 1.1 * s, my - hr * 0.22, tx + 1.1 * s, my - hr * 0.06, (232, 226, 204, 255))
            c.rect(tx - 1.0 * s, my + hr * 0.07, tx + 1.0 * s, my + hr * 0.2, (214, 206, 184, 255))
        # dripping blood
        c.thick_line(cx + hr * 0.12, my + hr * 0.16, cx + hr * 0.12 + swing * 1.2, my + hr * 0.52, 1.3 * s,
                     (168, 28, 36, 225))
    else:
        # brute/boss mouth grill vents on jaw plate
        for k in range(-2, 3):
            tx = cx + k * hr * 0.18
            c.rect(tx - 1.2, hy_c + hr * 0.34, tx + 1.2, hy_c + hr * 0.62, (26, 30, 38, 255))
    # rim light stripe top-left
    c.ellipse(cx - hr * 0.55, hy_c - hr * 0.6, hr * 0.2, hr * 0.12, (255, 255, 255, 70), blend=True)


def gen_zombies():
    cols, rows, fs = 8, 4, 64
    c = Canvas(cols * fs, rows * fs, (0, 0, 0, 0))
    for row, kind in enumerate(ZOMBIE_KINDS):
        for f in range(4):
            draw_zombie_frame(c, f * fs, row * fs, kind, f, attack=False)
        for f in range(4):
            draw_zombie_frame(c, (4 + f) * fs, row * fs, kind, f, attack=True)
    c.save(os.path.join(ROOT, 'assets', 'textures', 'zombies.png'))


# --------------------------------------------------------------------------- player + gun + bullet + gem
def gen_player():
    c = Canvas(64, 64, (0, 0, 0, 0))
    # ground shadow
    c.ellipse(32, 52, 15, 5.2, (0, 0, 0, 115), blend=True)
    skin = (232, 184, 140)
    jacket = (52, 116, 196)
    jacket_hi = (108, 168, 236)
    jacket_dk = (30, 68, 128)
    pants = (44, 52, 70)
    # legs
    for lx in (24, 34):
        c.ellipse(lx + 2, 49.5, 6.5, 6.2, OUTLINE)
        c.ellipse(lx + 1.5, 49, 5.4, 5.4, pants)
        c.ellipse(lx + 0.5, 52, 5.4, 1.8, (20, 24, 34, 255))
    # torso jacket
    c.ellipse(32, 35, 15.8, 17.5, OUTLINE)
    c.ellipse(32, 34.5, 14.2, 16.2, jacket)
    c.ellipse(26, 30, 7.4, 9.5, jacket_hi, blend=True)
    c.ellipse(37, 42, 10.5, 7.0, jacket_dk, blend=True)
    # jacket zipper + straps
    c.rect(31, 20, 33, 48, (20, 46, 92, 255))
    c.rect(31, 24, 33, 48, (220, 232, 248, 255))
    # shoulder pads
    for side in (-1, 1):
        c.ellipse(32 + side * 13.5, 25.5, 6.4, 6.8, OUTLINE)
        c.ellipse(32 + side * 13.5, 25, 5.2, 5.6, (238, 128, 52))
        c.ellipse(32 + side * 13.5 - 1.2, 23.6, 2.6, 2.8, (255, 182, 104), blend=True)
    # arms holding forward
    for side in (-1, 1):
        ahx = 32 + side * 9.0
        ahy = 38.5
        c.thick_line(32 + side * 13.0, 30.5, ahx, ahy, 4.6, OUTLINE)
        c.thick_line(32 + side * 13.0, 30.5, ahx, ahy, 3.4, jacket)
        c.ellipse(ahx, ahy + 1.2, 4.4, 4.2, OUTLINE)
        c.ellipse(ahx, ahy + 1.2, 3.4, 3.2, skin)
    # head
    hr = 11.4
    hy = 15.5
    c.ellipse(32, hy, hr + 2.2, hr + 2.0, OUTLINE)
    c.ellipse(32, hy, hr, hr * 0.95, skin)
    c.ellipse(28.6, 12.2, 5.8, 4.6, (252, 214, 176), blend=True)
    # hair (dark, spiky)
    c.ellipse(32, hy - 5.8, hr * 0.94, hr * 0.62, OUTLINE)
    c.ellipse(32, hy - 6.2, hr * 0.86, hr * 0.5, (44, 34, 30, 255))
    c.ellipse(27.5, hy - 8.2, 4.8, 2.4, (82, 62, 48, 255), blend=True)
    # goggles on forehead
    c.rect(23, 11, 41, 14, (30, 34, 44, 255))
    for gx in (26.5, 37.5):
        c.ellipse(gx, 12.4, 3.6, 2.8, (20, 24, 32, 255))
        c.ellipse(gx, 12.4, 2.6, 2.0, (96, 226, 255, 255))
        c.ellipse(gx - 0.8, 11.8, 1.0, 0.8, (255, 255, 255, 220))
    # face eyes + brow
    for side in (-1, 1):
        ex = 32 + side * 4.6
        c.rect(ex - 2.2, 17.2, ex + 2.2, 19.6, (24, 26, 32, 255))
        c.rect(ex - 1.6, 18.0, ex + 0.4, 19.2, (255, 255, 255, 255))
    c.rect(29.5, 22.4, 34.5, 23.6, (150, 88, 76, 255))
    c.rect(28.4, 26.6, 35.6, 28.4, (248, 244, 236, 255))  # teeth/clenched mouth
    # scarf splash of orange accent
    c.rect(22, 20, 42, 24, (238, 128, 52, 255))
    c.rect(22, 23, 42, 24.6, (170, 78, 28, 255))
    c.save(os.path.join(ROOT, 'assets', 'textures', 'player.png'))


def gen_gun():
    c = Canvas(48, 20, (0, 0, 0, 0))
    # dark rifle with orange energy coil, pointing right
    c.rect(3, 6, 46, 14, OUTLINE)
    c.rect(4, 7, 44, 13, (72, 82, 98))
    c.rect(6, 8, 38, 11, (128, 142, 164))
    c.rect(10, 2, 22, 7, OUTLINE)
    c.rect(11, 3, 21, 6, (56, 64, 78))
    c.rect(26, 8, 40, 12, (238, 132, 56))
    c.rect(30, 9, 40, 11, (255, 214, 128))
    c.rect(40, 7, 47, 13, (30, 34, 44))
    c.rect(42, 8, 47, 12, (188, 204, 226))
    c.rect(4, 10, 12, 17, OUTLINE)
    c.rect(5, 10, 11, 16, (52, 60, 74))
    c.save(os.path.join(ROOT, 'assets', 'textures', 'gun.png'))


def gen_bullet():
    c = Canvas(32, 16, (0, 0, 0, 0))
    # glow
    c.ellipse(16, 8, 15, 7.2, (64, 224, 255, 70), blend=True)
    c.ellipse(17, 8, 12, 4.4, (96, 236, 255, 130), blend=True)
    # core tapered bolt pointing right
    c.ellipse(16.5, 8, 10.2, 3.0, (36, 156, 224, 255))
    c.ellipse(17.5, 8, 8.2, 2.0, (196, 246, 255, 255))
    c.ellipse(20.5, 8, 4.2, 1.5, (255, 255, 255, 255))
    c.ellipse(6.5, 8, 3.4, 1.6, (72, 214, 255, 190), blend=True)
    c.save(os.path.join(ROOT, 'assets', 'textures', 'bullet.png'))


def gen_gem():
    c = Canvas(32, 32, (0, 0, 0, 0))
    c.ellipse(16, 16, 14, 14, (64, 255, 196, 50), blend=True)
    # diamond shape split into facets
    pts = [(16, 3), (27, 13), (16, 29), (5, 13)]
    for y in range(32):
        for x in range(32):
            # point in diamond test
            if (abs(x - 15.5) / 11.5 + abs(y - 15.5) / 13.5) <= 1.0:
                c.put(x, y, (22, 160, 132, 255))
    # inner facets
    for y in range(6, 26):
        for x in range(8, 24):
            if (abs(x - 15.5) / 8.0 + abs(y - 15.5) / 10.0) <= 1.0:
                c.put(x, y, (64, 226, 172, 255))
    for y in range(7, 17):
        for x in range(10, 16):
            if (abs(x - 15.5) / 8.0 + abs(y - 15.5) / 10.0) <= 1.0:
                c.put(x, y, (188, 255, 232, 230))
    # outline crystal edge
    for y in range(32):
        for x in range(32):
            if 0.92 <= (abs(x - 15.5) / 11.5 + abs(y - 15.5) / 13.5) <= 1.1:
                c.blend(x, y, (10, 84, 76, 220))
    c.ellipse(14.5, 10.5, 1.8, 1.4, (255, 255, 255, 255), blend=True)
    c.save(os.path.join(ROOT, 'assets', 'textures', 'gem.png'))


# --------------------------------------------------------------------------- scene + project
SCENE = '''{
  "format_version": 1,
  "name": "DeadGrid",
  "root": {
    "name": "DeadGrid",
    "kind": "Node",
    "uid": "c0de0000-0000-4000-8000-000000000001",
    "active": true,
    "transform": { "position": [0.0, 0.0, 0.0], "rotation": [0.0, 0.0, 0.0], "scale": [1.0, 1.0, 1.0] },
    "components": [],
    "children": [
      {
        "name": "Camera",
        "kind": "Node",
        "uid": "c0de0000-0000-4000-8000-000000000002",
        "active": true,
        "transform": { "position": [0.0, 0.0, 10.0], "rotation": [0.0, 0.0, 0.0], "scale": [1.0, 1.0, 1.0] },
        "components": [
          {
            "type": "CameraComponent",
            "orthographic": true,
            "orthoSize": 7.0,
            "fovY": 60.0,
            "near": 0.1,
            "far": 100.0,
            "clearColor": [0.02, 0.024, 0.032, 1.0],
            "primary": true
          }
        ],
        "children": []
      },
      {
        "name": "Game",
        "kind": "Node",
        "uid": "c0de0000-0000-4000-8000-000000000003",
        "active": true,
        "transform": { "position": [0.0, 0.0, 0.0], "rotation": [0.0, 0.0, 0.0], "scale": [1.0, 1.0, 1.0] },
        "script": "assets/scripts/zombie_rogue.gelua",
        "components": [],
        "children": []
      }
    ]
  }
}
'''

PROJECT = '''{
  "format_version": 1,
  "name": "Dead Grid",
  "engine_version": "4.0.0",
  "template": "zombie_rogue",
  "description": "2D 僵尸肉鸽（幸存者类）：自动瞄准射击、升级三选一、波次/BOSS、上千只僵尸同屏 —— 使用即时批绘制、单图集合批、空间哈希与 SoA 数组极致优化",
  "start_scene": "assets/scenes/main.gescene"
}
'''

if __name__ == '__main__':
    gen_floor()
    gen_zombies()
    gen_player()
    gen_gun()
    gen_bullet()
    gen_gem()
    os.makedirs(os.path.join(ROOT, 'assets', 'scenes'), exist_ok=True)
    with open(os.path.join(ROOT, 'assets', 'scenes', 'main.gescene'), 'w', encoding='utf-8') as f:
        f.write(SCENE)
    with open(os.path.join(ROOT, 'project.geproj'), 'w', encoding='utf-8') as f:
        f.write(PROJECT)
    print('zombie_rogue assets generated in', ROOT)