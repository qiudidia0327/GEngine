# -*- coding: utf-8 -*-
"""GEngine 4.1 Official Trailer renderer (VeeStudio, 2026).
Renders a 180s 1920x1080@30fps motion-graphics film with PIL + ffmpeg.
Usage:
  python promo/render_trailer.py --preview 12,30,58,130,176
  python promo/render_trailer.py --render
"""
import os, sys, math, random, subprocess, time, argparse
from functools import lru_cache
import numpy as np
from PIL import Image, ImageDraw, ImageFont, ImageFilter

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
WEBSITE = os.path.join(ROOT, 'website')
PROMO = os.path.join(ROOT, 'promo')
W, H, FPS, DUR = 1920, 1080, 30, 180.0

# ---------- palette ----------
CYAN = (94, 234, 212)
VIOLET = (139, 124, 255)
PINK = (255, 111, 181)
GOLD = (255, 209, 102)
BLUE = (96, 165, 250)
GREEN = (110, 231, 183)
WHITE = (244, 247, 255)
SOFT = (176, 190, 220)
DIM = (110, 124, 158)
INK = (5, 7, 15)
BLACK = Image.new('RGB', (W, H), (0, 0, 0))

# ---------- fonts ----------
F_BOLD = r'C:\Windows\Fonts\msyhbd.ttc'
F_REG = r'C:\Windows\Fonts\msyh.ttc'
F_LIGHT = r'C:\Windows\Fonts\msyhl.ttc'
F_EN = r'C:\Windows\Fonts\segoeuib.ttf'
F_ENL = r'C:\Windows\Fonts\segoeuil.ttf'
F_MONO = r'C:\Windows\Fonts\consola.ttf'
F_MONOB = r'C:\Windows\Fonts\consolab.ttf'

@lru_cache(maxsize=512)
def font(path, size):
    return ImageFont.truetype(path, size)

# ---------- easing ----------
def clamp(x, a=0.0, b=1.0): return a if x < a else (b if x > b else x)
def lerp(a, b, t): return a + (b - a) * t
def smooth(t):
    t = clamp(t); return t * t * (3 - 2 * t)
def ease_out(t):
    t = clamp(t); return 1 - (1 - t) ** 3
def ease_in_out(t):
    t = clamp(t); return 4 * t * t * t if t < .5 else 1 - (-2 * t + 2) ** 3 / 2
def ease_out_back(t):
    t = clamp(t); c1 = 1.70158; c3 = c1 + 1
    return 1 + c3 * (t - 1) ** 3 + c1 * (t - 1) ** 2
def seg(t, a, b):
    if b <= a: return 1.0 if t >= b else 0.0
    return clamp((t - a) / (b - a))
def fade_io(t, t0, t1, din=0.45, dout=0.45):
    return clamp(seg(t, t0, t0 + din)) * (1 - clamp(seg(t, t1 - dout, t1)))

# ---------- text sprites ----------
ALPHA_TABLES = [bytes(min(255, int(i * k / 255)) for i in range(256)) for k in range(256)]

def _hex(c):
    return (c, c, c) if isinstance(c, int) else c

@lru_cache(maxsize=700)
def text_sprite(text, fpath, size, fill=(255, 255, 255), glow=None, glow_r=18,
                glow_a=170, shadow=True, spacing=0, align='left', grad=None, weight=0):
    """Return RGBA sprite with baked glow/shadow. grad = tuple of rgb colors for horizontal gradient."""
    f = font(fpath, size)
    lines = text.split('\n')
    tmp = Image.new('L', (10, 10)); d = ImageDraw.Draw(tmp)
    asc, desc = f.getmetrics()
    line_h = int((asc + desc) * 1.16)
    widths = []
    for ln in lines:
        if spacing:
            w = 0.0
            for ch in ln:
                w += d.textlength(ch, font=f) + spacing
            w = max(0.0, w - spacing)
        else:
            w = d.textlength(ln, font=f)
        widths.append(int(math.ceil(w)))
    tw = max(1, max(widths))
    th = (asc + desc) + line_h * (len(lines) - 1)
    pad = max(glow_r * 3 if glow else 8, abs(weight) * 2 + 8, 12)
    sw, sh = tw + pad * 2, th + pad * 2

    mask = Image.new('L', (sw, sh), 0)
    md = ImageDraw.Draw(mask)
    y = pad
    for i, ln in enumerate(lines):
        lw = widths[i]
        if align == 'center': x = pad + (tw - lw) // 2
        elif align == 'right': x = pad + (tw - lw)
        else: x = pad
        if spacing:
            cx = float(x)
            for ch in ln:
                md.text((cx, y), ch, font=f, fill=255)
                cx += d.textlength(ch, font=f) + spacing
        else:
            md.text((x, y), ln, font=f, fill=255)
        y += line_h

    out = Image.new('RGBA', (sw, sh), (0, 0, 0, 0))
    # shadow
    if shadow:
        shmask = mask.filter(ImageFilter.GaussianBlur(max(4, size // 14)))
        shimg = Image.new('RGBA', (sw, sh), (0, 0, 0, 0))
        shimg.paste((0, 0, 0, 190), (0, 0), shmask)
        out.alpha_composite(shimg, (0, max(2, size // 28)))
    # glow
    if glow:
        gm = mask.filter(ImageFilter.GaussianBlur(glow_r))
        if glow_a < 255:
            gm = gm.point(bytes(min(255, int(i * glow_a / 255)) for i in range(256)))
        gcol = Image.new('RGBA', (sw, sh), _hex(glow) + (255,))
        g = Image.new('RGBA', (sw, sh), (0, 0, 0, 0))
        g.paste(gcol, (0, 0), gm)
        out.alpha_composite(g)
        gm2 = mask.filter(ImageFilter.GaussianBlur(max(1, glow_r // 4)))
        gm2 = gm2.point(bytes(min(255, int(i * min(255, glow_a + 50) / 255)) for i in range(256)))
        g2 = Image.new('RGBA', (sw, sh), (0, 0, 0, 0))
        g2.paste(gcol, (0, 0), gm2)
        out.alpha_composite(g2)
    # crisp fill
    if grad:
        stops = [_hex(c) for c in grad]
        n = len(stops) - 1
        row = np.zeros((sw, 3), dtype=np.float32)
        for x in range(sw):
            p = x / max(1, sw - 1) * n
            i = min(n - 1, int(p)); frac = p - i
            row[x] = [(1 - frac) * stops[i][k] + frac * stops[i + 1][k] for k in range(3)]
        gradimg = Image.fromarray(np.repeat(row[None, :, :], sh, axis=0).astype(np.uint8), 'RGB').convert('RGBA')
        layer = Image.new('RGBA', (sw, sh), (0, 0, 0, 0))
        layer.paste(gradimg, (0, 0), mask)
    else:
        layer = Image.new('RGBA', (sw, sh), _hex(fill) + (255,))
        layer.putalpha(mask)
    out.alpha_composite(layer)
    out.info['pad'] = pad
    return out

def paste_rgba(base, spr, x, y, alpha=1.0):
    if alpha <= 0.004: return
    xi, yi = int(round(x)) - spr.info.get('pad', 0), int(round(y)) - spr.info.get('pad', 0)
    if xi > W or yi > H or xi + spr.width < 0 or yi + spr.height < 0: return
    if alpha >= 0.996:
        base.paste(spr, (xi, yi), spr.getchannel('A'))
    else:
        a = spr.getchannel('A').point(ALPHA_TABLES[int(clamp(alpha) * 255)])
        base.paste(spr, (xi, yi), a)

def put_text(base, x, y, text, fpath, size, fill=WHITE, alpha=1.0, **kw):
    spr = text_sprite(text, fpath, size, fill, **kw)
    pad = spr.info.get('pad', 0)
    tw = spr.width - pad * 2
    al = kw.get('align', 'left')
    if al == 'center': x -= tw / 2
    elif al == 'right': x -= tw
    paste_rgba(base, spr, x, y, alpha)
    return spr

def text_w(text, fpath, size, spacing=0):
    f = font(fpath, size); d = ImageDraw.Draw(Image.new('L', (4, 4)))
    if spacing:
        return int(sum(d.textlength(c, font=f) + spacing for c in text) - spacing)
    return int(d.textlength(text, font=f))

# ---------- image helpers ----------
@lru_cache(maxsize=64)
def load_img(rel):
    p = rel if os.path.isabs(rel) else os.path.join(WEBSITE, rel.replace('\\', '/'))
    return Image.open(p).convert('RGB')

def cover(im, zoom=1.0, cx=0.5, cy=0.5, w=W, h=H):
    iw, ih = im.size
    base = max(w / iw, h / ih)
    s = base * max(1.0, zoom)
    cw, ch = w / s, h / s
    if cw >= iw: x0 = (iw - cw) / 2
    else: x0 = clamp(cx * iw - cw / 2, 0, iw - cw)
    if ch >= ih: y0 = (ih - ch) / 2
    else: y0 = clamp(cy * ih - ch / 2, 0, ih - ch)
    return im.crop((int(x0), int(y0), int(x0 + cw), int(y0 + ch))).resize((w, h), Image.BILINEAR)

def zoom_bg(rel, t, t0, t1, z0=1.04, z1=1.16, cx0=.5, cx1=.5, cy0=.5, cy1=.5):
    p = ease_in_out(seg(t, t0, t1))
    im = load_img(rel)
    return cover(im, lerp(z0, z1, p), lerp(cx0, cx1, p), lerp(cy0, cy1, p))

@lru_cache(maxsize=32)
def make_panel(rel, w, h, radius=22, border=CYAN, pad=34, blur=22, border_a=150, shadow=True):
    im = load_img(rel)
    iw, ih = im.size
    s = max(w / iw, h / ih)
    cw, ch = int(w / s), int(h / s)
    x0 = (iw - cw) // 2; y0 = (ih - ch) // 2
    im = im.crop((x0, y0, x0 + cw, y0 + ch)).resize((w, h), Image.LANCZOS)
    sw, sh = w + pad * 2, h + pad * 2
    out = Image.new('RGBA', (sw, sh), (0, 0, 0, 0))
    if shadow:
        shmask = Image.new('L', (sw, sh), 0)
        ImageDraw.Draw(shmask).rounded_rectangle((pad, pad + 10, pad + w, pad + h + 10), radius=radius, fill=220)
        shmask = shmask.filter(ImageFilter.GaussianBlur(blur))
        shlay = Image.new('RGBA', (sw, sh), (0, 0, 0, 0)); shlay.putalpha(shmask)
        out.alpha_composite(shlay)
    mask = Image.new('L', (w, h), 0)
    ImageDraw.Draw(mask).rounded_rectangle((0, 0, w - 1, h - 1), radius=radius, fill=255)
    panel = Image.new('RGBA', (sw, sh), (0, 0, 0, 0))
    panel.paste(im, (pad, pad), mask)
    d = ImageDraw.Draw(panel)
    d.rounded_rectangle((pad, pad, pad + w - 1, pad + h - 1), radius=radius, outline=_hex(border) + (border_a,), width=2)
    # top inner highlight
    d.line((pad + radius, pad + 1, pad + w - radius, pad + 1), fill=(255, 255, 255, 55), width=1)
    out.alpha_composite(panel)
    return out

@lru_cache(maxsize=64)
def glass(w, h, radius=24, fill=(10, 15, 30, 198), border=(255, 255, 255, 36), accent=None, pad=24):
    sw, sh = w + pad * 2, h + pad * 2
    out = Image.new('RGBA', (sw, sh), (0, 0, 0, 0))
    shmask = Image.new('L', (sw, sh), 0)
    ImageDraw.Draw(shmask).rounded_rectangle((pad, pad + 8, pad + w, pad + h + 8), radius=radius, fill=180)
    shmask = shmask.filter(ImageFilter.GaussianBlur(20))
    shlay = Image.new('RGBA', (sw, sh), (0, 0, 0, 0)); shlay.putalpha(shmask); out.alpha_composite(shlay)
    panel = Image.new('RGBA', (sw, sh), (0, 0, 0, 0))
    d = ImageDraw.Draw(panel)
    d.rounded_rectangle((pad, pad, pad + w, pad + h), radius=radius, fill=fill)
    if accent:
        # subtle gradient top line
        for i in range(w - radius * 2):
            c = accent
            a = int(160 * (1 - abs((i / max(1, w - radius * 2)) - .5) * 2) ** .7)
            d.point((pad + radius + i, pad + 1), fill=c + (a,))
    d.rounded_rectangle((pad, pad, pad + w, pad + h), radius=radius, outline=border, width=2)
    out.alpha_composite(panel)
    return out

@lru_cache(maxsize=32)
def radial(color, radius, power=2.2, strength=1.0):
    r = int(radius)
    y, x = np.ogrid[-r:r, -r:r]
    dist = np.sqrt(x * x + y * y) / r
    a = np.clip(1 - dist, 0, 1) ** power * 255 * strength
    arr = np.zeros((2 * r, 2 * r, 4), dtype=np.uint8)
    arr[..., 0] = color[0]; arr[..., 1] = color[1]; arr[..., 2] = color[2]
    arr[..., 3] = a.astype(np.uint8)
    return Image.fromarray(arr, 'RGBA')

@lru_cache(maxsize=4)
def base_gradient():
    top = np.array([7, 10, 24], dtype=np.float32)
    bot = np.array([3, 4, 11], dtype=np.float32)
    y = np.linspace(0, 1, H, dtype=np.float32)[:, None]
    arr = top[None, None, :] * (1 - y[:, :, None]) + bot[None, None, :] * y[:, :, None]
    arr = np.repeat(arr, W, axis=1)
    return Image.fromarray(arr.astype(np.uint8), 'RGB')

@lru_cache(maxsize=1)
def vignette_mask():
    y, x = np.ogrid[0:H, 0:W]
    dx = (x - W / 2) / (W / 2); dy = (y - H / 2) / (H / 2)
    d = np.sqrt(dx * dx * .85 + dy * dy * .95)
    a = np.clip((d - .58) / 1.05, 0, 1) ** 1.8 * 135
    return Image.fromarray(a.astype(np.uint8), 'L')

@lru_cache(maxsize=1)
def top_shade_mask():
    y = np.arange(H, dtype=np.float32)[:, None]
    a = np.clip((360 - y) / 360, 0, 1) ** 1.3 * 205
    return Image.fromarray(np.repeat(a.astype(np.uint8), W, axis=1), 'L')

@lru_cache(maxsize=1)
def scanline_mask():
    arr = np.zeros((H, W), dtype=np.uint8)
    arr[::3, :] = 42
    return Image.fromarray(arr, 'L')

def apply_vignette(img):
    img.paste(Image.new('RGB', (W, H), (0, 0, 0)), (0, 0), vignette_mask())
    return img

# ---------- particles ----------
_rng = random.Random(20260404)
PARTICLES = []
for _ in range(70):
    PARTICLES.append(dict(x=_rng.uniform(0, W), y=_rng.uniform(0, H), r=_rng.choice([2, 2, 3, 4, 5]),
                          spd=_rng.uniform(8, 34), drift=_rng.uniform(-14, 14), ph=_rng.uniform(0, 6.283),
                          col=_rng.choice([CYAN, CYAN, VIOLET, GOLD, PINK]), a=_rng.uniform(.25, .85)))

@lru_cache(maxsize=64)
def dot_sprite(color, r):
    size = int(r * 2 + 1)
    arr = np.zeros((size, size, 4), dtype=np.uint8)
    yy, xx = np.mgrid[0:size, 0:size]
    d = np.sqrt((xx - r) ** 2 + (yy - r) ** 2) / max(1, r)
    arr[..., 0] = color[0]; arr[..., 1] = color[1]; arr[..., 2] = color[2]
    arr[..., 3] = (np.clip(1 - d, 0, 1) ** 1.7 * 255).astype(np.uint8)
    return Image.fromarray(arr, 'RGBA')

def dust(base, t, count=55, strength=1.0, y_speed=1.0):
    for p in PARTICLES[:count]:
        x = (p['x'] + math.sin(t * .35 + p['ph']) * 42 + p['drift'] * t * .4) % W
        y = (p['y'] - p['spd'] * y_speed * t) % H
        tw = .55 + .45 * math.sin(t * 1.3 + p['ph'])
        a = p['a'] * tw * strength
        spr = dot_sprite(p['col'], p['r'] * 2)
        paste_rgba(base, spr, x - p['r'] * 2, y - p['r'] * 2, a)

def light_blob(base, color, x, y, radius, alpha=.5, power=2.0):
    spr = radial(color, radius, power)
    paste_rgba(base, spr, x - radius, y - radius, alpha)

# ---------- backgrounds ----------
def fresh_bg():
    return base_gradient().copy()

def grid_lines(draw, t, color=(120, 150, 220), step=90, alpha=26, dx=0, dy=0, x0=0, y0=0, x1=W, y1=H):
    offx = int(dx) % step; offy = int(dy) % step
    for x in range(x0 - step + offx, x1 + step, step):
        if x0 <= x <= x1: draw.line((x, y0, x, y1), fill=color, width=1)
    for y in range(y0 - step + offy, y1 + step, step):
        if y0 <= y <= y1: draw.line((x0, y, x1, y), fill=color, width=1)

def corner_brackets(draw, box, color=CYAN, length=34, width=3):
    x0, y0, x1, y1 = box
    for (cx, cy, sx, sy) in [(x0, y0, 1, 1), (x1, y0, -1, 1), (x0, y1, 1, -1), (x1, y1, -1, -1)]:
        draw.line((cx, cy, cx + sx * length, cy), fill=color, width=width)
        draw.line((cx, cy, cx, cy + sy * length), fill=color, width=width)

# ============================================================
# SCENES
# ============================================================

def scene_awake(t):
    """0-8s: a crystal wakes in the dark."""
    img = fresh_bg()
    # faint central glow grows
    k = seg(t, 1.0, 8.0)
    light_blob(img, (36, 60, 120), W // 2, H // 2 + 40, 760, .28 * k, 2.0)
    light_blob(img, CYAN, W // 2, H // 2 + 10, 420, .32 * k, 2.4)
    dust(img, t, 55, .9)
    # tiny crystal diamond
    d = ImageDraw.Draw(img, 'RGBA')
    c = 30 + 70 * ease_out(seg(t, 2.0, 7.0))
    cx, cy = W // 2, H // 2 + 10
    pulse = 1 + .06 * math.sin(t * 3)
    pts = [(cx, cy - c * pulse), (cx + c * .62, cy), (cx, cy + c * pulse), (cx - c * .62, cy)]
    glow = radial(CYAN, 160, 1.6)
    paste_rgba(img, glow, cx - 160, cy - 160, .55 * k)
    d.polygon(pts, fill=(210, 255, 248, int(235 * k)))
    d.line(pts + [pts[0]], fill=(255, 255, 255, int(230 * k)), width=2)
    # small sparks around crystal
    for i in range(10):
        ang = i * 0.628 + t * .25
        rr = 90 + 30 * math.sin(t * .8 + i)
        sx, sy = cx + math.cos(ang) * rr, cy + math.sin(ang) * rr * .55
        paste_rgba(img, dot_sprite(CYAN, 4), sx - 4, sy - 4, .5 * k)
    a = fade_io(t, .8, 5.2, .8, 1.0)
    put_text(img, W // 2, H - 138, 'VEE STUDIO  ·  PRESENTS', F_EN, 22, SOFT, a * .9, align='center', spacing=4)
    a2 = fade_io(t, 3.8, 7.6, 1.0, .8)
    put_text(img, W // 2, 126, '2026 · 官方宣传片', F_REG, 24, (150, 166, 200), a2 * .8, align='center', spacing=3)
    return img

def scene_hero(t):
    """8-24s: hero image + title."""
    img = zoom_bg('assets/img/hero-core.jpg', t, 8, 24, 1.02, 1.13, .5, .52, .5, .48)
    # darken left for title legibility
    ov = Image.new('RGB', (W, H), (3, 5, 14)); mask = Image.new('L', (W, H), 0)
    md = ImageDraw.Draw(mask)
    for x in range(W):
        k = int(238 * clamp(1 - (x - 640) / 980) ** 1.1) if x < 1620 else 0
        md.line((x, 0, x, H), fill=min(238, k))
    img.paste(ov, (0, 0), mask)
    dust(img, t, 45, .8)
    # overline
    a0 = seg(t, 9.2, 10.4)
    put_text(img, 120, 255, 'VEE STUDIO  ·  GENGINE 4.0 正式发布', F_BOLD, 24, CYAN, a0, spacing=2, glow=CYAN, glow_r=10)
    # big title shimmer
    a1 = ease_out(seg(t, 9.8, 11.3))
    title_spr = text_sprite('GEngine 4.1', F_EN, 150, WHITE, glow=CYAN, glow_r=30, glow_a=180, grad=(CYAN, (170, 190, 255), VIOLET))
    off = int((1 - a1) * 26)
    paste_rgba(img, title_spr, 116, 300 + off, a1)
    # subtitle
    a2 = ease_out(seg(t, 10.8, 12.2))
    put_text(img, 124, 505 + int((1 - a2) * 18), '创作，自由发生。', F_BOLD, 72, WHITE, a2, spacing=3, shadow=True)
    # describe
    a3 = ease_out(seg(t, 11.6, 13.0))
    put_text(img, 128, 622, '轻量 · 开源 · 2D / 3D 一体化游戏引擎', F_REG, 34, (206, 218, 244), a3, spacing=1)
    put_text(img, 128, 680, '从像素肉鸽到第一人称 3D 射击，所有工具都在一个窗口里。', F_REG, 27, SOFT, a3 * .95)
    # badges
    badges = ['Windows x64', 'OpenGL / Vulkan', 'Lua 5.4', 'AI · MCP 原生', 'MIT 永久开源']
    bx = 126; by = 760
    d = ImageDraw.Draw(img, 'RGBA')
    for i, b in enumerate(badges):
        ab = ease_out(seg(t, 12.2 + i * .16, 13.1 + i * .16))
        if ab <= 0: continue
        tw = text_w(b, F_REG, 22) + 34
        x = bx + int((1 - ab) * -14); y = by + int((1 - ab) * 10)
        d.rounded_rectangle((x, y, x + tw, y + 42), radius=21, fill=(10, 18, 34, int(190 * ab)), outline=CYAN + (int(110 * ab),), width=1)
        put_text(img, x + 17, y + 9, b, F_REG, 22, (214, 230, 250), ab)
        bx += tw + 12
    # version pill top right
    d.rounded_rectangle((W - 300, 62, W - 110, 108), radius=23, fill=(10, 16, 32, 170), outline=VIOLET + (150,), width=1)
    put_text(img, W - 280, 72, 'v4.1.0  ·  2026', F_EN, 22, (210, 218, 255), 1)
    return apply_vignette(img)

def chapter_card(t, t0, dur, num, title, en, accent=CYAN, sub=None):
    lt = t - t0
    img = fresh_bg()
    # moving glow
    light_blob(img, accent, W * .74, H * .35, 620, .20, 2.2)
    light_blob(img, VIOLET, W * .2, H * .78, 540, .16, 2.2)
    d = ImageDraw.Draw(img, 'RGBA')
    grid_lines(d, t, color=(120, 150, 220), step=100, dx=t * 14, dy=0)
    dust(img, t, 32, .7)
    # giant ghost number
    a_num = ease_out(seg(lt, 0, .6))
    put_text(img, W - 590 - int((1 - a_num) * 40), 210, num, F_EN, 420, accent, .14 * a_num * (1 - seg(lt, dur - .4, dur)))
    # top label
    a0 = ease_out(seg(lt, .05, .55))
    put_text(img, 140, 318, 'CHAPTER ' + num, F_EN, 26, accent, a0, spacing=5, glow=accent, glow_r=8)
    # line grow
    lw = int(ease_out(seg(lt, .1, .8)) * 110)
    d = ImageDraw.Draw(img, 'RGBA')
    d.line((140, 372, 140 + lw, 372), fill=accent + (230,), width=3)
    # title slide
    a1 = ease_out(seg(lt, .15, .75))
    put_text(img, 132, 404 + int((1 - a1) * 34), title, F_BOLD, 112, WHITE, a1, spacing=4, glow=accent, glow_r=26, glow_a=120)
    a2 = ease_out(seg(lt, .35, .95))
    put_text(img, 140, 566, en, F_EN, 32, (170, 188, 228), a2, spacing=3)
    if sub:
        a3 = ease_out(seg(lt, .5, 1.1))
        put_text(img, 142, 634, sub, F_REG, 30, SOFT, a3, spacing=1)
    # sweep line bottom
    sw = seg(lt, .2, 1.4)
    sx = int(lerp(0, W + 400, ease_in_out(sw))) - 400
    d.polygon([(sx, H), (sx + 260, H), (sx + 520, 0), (sx + 260, 0)], fill=accent + (14,))
    return apply_vignette(img)

def chip(base, draw, x, y, text, accent=CYAN, size=23, alpha=1.0, filled=True, padding=18):
    tw = text_w(text, F_REG, size) + padding * 2
    if filled:
        draw.rounded_rectangle((x, y, x + tw, y + size + 20), radius=(size + 20) // 2,
                               fill=(10, 18, 34, int(205 * alpha)), outline=accent + (int(150 * alpha),), width=1)
        put_text(base, x + padding, y + 10, text, F_REG, size, (222, 234, 250), alpha, shadow=False)
    return tw, size + 20

def scene_studio(t):
    """27.5-52s: one window, everything."""
    img = zoom_bg('assets/img/studio-desk.jpg', t, 27.5, 52, 1.03, 1.12, .5, .56, .5, .48)
    # dark gradient left & bottom
    ov = Image.new('RGB', (W, H), (4, 6, 16)); mask = Image.new('L', (W, H), 0)
    md = ImageDraw.Draw(mask)
    for x in range(W):
        k = int(225 * clamp(1 - (x - 600) / 720) ** 1.05)
        md.line((x, 0, x, H), fill=min(225, k))
    img.paste(ov, (0, 0), mask)
    dust(img, t, 36, .7)
    # text block
    a0 = ease_out(seg(t, 28.0, 28.7))
    put_text(img, 110, 170, 'ONE WINDOW  ·  EVERYTHING', F_EN, 24, CYAN, a0, spacing=3, glow=CYAN, glow_r=10)
    a1 = ease_out(seg(t, 28.2, 29.2))
    put_text(img, 104, 218 + int((1 - a1) * 30), '把创作的每一环，', F_BOLD, 82, WHITE, a1, spacing=2)
    put_text(img, 104, 322 + int((1 - a1) * 30), '做成顺手的好工具。', F_BOLD, 82, WHITE, a1, spacing=2, glow=VIOLET, glow_r=22, glow_a=120)
    a2 = ease_out(seg(t, 29.1, 30.0))
    put_text(img, 110, 446, '从场景搭建到脚本编写，从像素绘制到 3D 视野——', F_REG, 30, SOFT, a2)
    put_text(img, 110, 492, '所有工具，都在同一个窗口里。', F_REG, 30, SOFT, a2)
    # chips
    d = ImageDraw.Draw(img, 'RGBA')
    chips = [('场景编辑器', CYAN), ('2D / 3D 视口', VIOLET), ('蓝图', PINK), ('Lua 5.4', GOLD), ('GE Sheet 事件表', CYAN), ('一键导出 .gepak', GREEN)]
    cx, cy = 110, 570
    for i, (c, col) in enumerate(chips):
        ac = ease_out(seg(t, 29.8 + i * .22, 30.6 + i * .22))
        if ac <= 0: continue
        tw, hh = chip(img, d, cx + int((1 - ac) * -16), cy, c, col, 24, ac)
        cx += tw + 12
        if cx > 780 and i != len(chips) - 1:
            cx = 110; cy += 64
    # small stat row bottom
    a4 = ease_out(seg(t, 32.0, 33.2))
    stats = [('175+', '自动化测试'), ('2', '完整示例游戏'), ('30+', '核心工具面板')]
    sx = 110
    for i, (n, lab) in enumerate(stats):
        put_text(img, sx, 800, n, F_EN, 48, WHITE, a4, grad=None, glow=CYAN, glow_r=12, glow_a=90)
        put_text(img, sx, 862, lab, F_REG, 23, SOFT, a4)
        sx += 220
    # floating panels on the right
    # panel 1: editor-main large
    p1 = make_panel('assets/shots/editor-main.jpg', 720, 480, 20, CYAN, 30, 22, 150)
    a = ease_out(seg(t, 30.2, 31.5)); fl = math.sin(t * .9) * 7
    paste_rgba(img, p1, 930 + int((1 - a) * 100), 220 + fl + int((1 - a) * 30), a)
    # panel 2: 2d small
    p2 = make_panel('assets/shots/editor-2d.jpg', 430, 286, 16, VIOLET, 22, 20, 160)
    a = ease_out(seg(t, 31.4, 32.7)); fl2 = math.cos(t * 1.1) * 8
    paste_rgba(img, p2, 1440 + int((1 - a) * 80), 610 + fl2 + int((1 - a) * 30), a)
    # panel 3: welcome small
    p3 = make_panel('assets/shots/welcome.jpg', 360, 240, 16, PINK, 20, 18, 150)
    a = ease_out(seg(t, 32.6, 33.9)); fl3 = math.sin(t * 1.2 + 1) * 6
    paste_rgba(img, p3, 900 + int((1 - a) * -70), 742 + fl3 + int((1 - a) * 30), a)
    # floating labels
    for (x, y, txt, col, st) in [(980, 214, '场景编辑器 · 实时视口', CYAN, 31.8), (1490, 604, '2D 工作区', VIOLET, 33.0), (950, 736, '开始页 · 模板中心', PINK, 34.0)]:
        aa = ease_out(seg(t, st, st + .7))
        if aa > 0:
            tw = text_w(txt, F_REG, 20) + 26
            d = ImageDraw.Draw(img, 'RGBA')
            d.rounded_rectangle((x, y, x + tw, y + 36), radius=18, fill=(7, 11, 23, int(220 * aa)), outline=col + (int(180 * aa),), width=1)
            put_text(img, x + 13, y + 7, txt, F_REG, 20, (225, 235, 250), aa)
    return apply_vignette(img)

# ============================================================
# 4.0 CREATION TOOLS
# ============================================================

def scene_title_block(img, overline, title, subtitle, accent=CYAN, t=None, t0=None, x=110, y=92):
    if t is not None and t0 is not None:
        a0 = ease_out(seg(t, t0, t0 + .6)); a1 = ease_out(seg(t, t0 + .1, t0 + .85)); a2 = ease_out(seg(t, t0 + .28, t0 + 1.0))
    else:
        a0 = a1 = a2 = 1.0
    put_text(img, x, y, overline, F_EN, 22, accent, a0, spacing=3, glow=accent, glow_r=8)
    put_text(img, x - 6, y + 38 + int((1 - a1) * 22), title, F_BOLD, 68, WHITE, a1, spacing=2, glow=accent, glow_r=20, glow_a=90)
    put_text(img, x, y + 132, subtitle, F_REG, 26, SOFT, a2)

def tagline(img, text, accent=CYAN, y=978):
    d = ImageDraw.Draw(img, 'RGBA')
    d.rounded_rectangle((W // 2 - 44, y + 20, W // 2 + 44, y + 23), radius=2, fill=accent + (190,))
    put_text(img, W // 2, y, text, F_REG, 28, (213, 224, 246), 1.0, spacing=1, align='center', shadow=True)

@lru_cache(maxsize=16)
def sim_bounce(seed):
    import random as _r
    rg = _r.Random(seed)
    x0 = rg.uniform(.14, .86); y0 = rg.uniform(.10, .42); size = rg.randint(52, 86)
    vx = rg.uniform(-.20, .20); vy = rg.uniform(-.6, -.1); g = 2.6; rest = .62
    xs, ys, rots = [], [], []
    dt = 1 / 60.0
    x = x0; y = y0; ang = rg.uniform(0, 6.28); va = rg.uniform(-2.4, 2.4)
    for i in range(60 * 5):
        vy += g * dt; y += vy * dt; x += vx * dt
        if y >= .86:
            y = .86; vy = -vy * rest; va *= .72; vx *= .9
            if abs(vy) < .05: vy = 0.05
        if x < .1: x = .1; vx = abs(vx)
        if x > .9: x = .9; vx = -abs(vx)
        xs.append(x); ys.append(y); rots.append(ang); ang += va * dt
    return xs, ys, rots, size

def scene_anim(t):
    """54.8-61.2 animation editor"""
    t0 = 54.8; lt = t - t0
    img = fresh_bg()
    light_blob(img, VIOLET, W * .82, H * .22, 640, .22, 2.1)
    light_blob(img, CYAN, W * .18, H * .78, 560, .16, 2.2)
    d = ImageDraw.Draw(img, 'RGBA')
    grid_lines(d, t, color=(125, 140, 210), step=96, alpha=20, dx=t * 11)
    dust(img, t, 32, .65)
    scene_title_block(img, 'MOTION  ·  KEYFRAMES  ·  EASING', '动画编辑器', '时间轴 · 关键帧 · 缓动曲线 · 精灵逐帧 · 实时预览', VIOLET, t, t0)
    # ---- preview panel ----
    px, py, pw, ph = 110, 330, 900, 560
    paste_rgba(img, glass(pw, ph, 24, (8, 12, 26, 224), accent=VIOLET), px - 24, py - 24, 1)
    d = ImageDraw.Draw(img, 'RGBA')
    d.rectangle((px + 18, py + 18, px + pw - 18, py + ph - 70), fill=(7, 10, 21, 255), outline=(90, 100, 150, 90))
    # stage grid floor
    cx0, cy0, cx1, cy1 = px + 18, py + 18, px + pw - 18, py + ph - 70
    horizon = cy0 + int((cy1 - cy0) * .62)
    for i in range(1, 8):
        y = horizon + int((cy1 - horizon) * (i / 8) ** 1.6)
        d.line((cx0, y, cx1, y), fill=(80, 95, 150, 60), width=1)
    for i in range(-8, 9):
        d.line((cx0 + (cx1 - cx0) / 2 + i * 38, horizon, cx0 + (cx1 - cx0) / 2 + i * 150, cy1), fill=(80, 95, 150, 45), width=1)
    # animated crystal
    cyc = (lt % 2.3) / 2.3
    if cyc < .38: p = ease_out(cyc / .38)
    elif cyc < .72: p = 1.0
    else: p = 1 - ease_in_out((cyc - .72) / .28)
    x = lerp(px + 190, px + pw - 190, p)
    bounce = abs(math.sin(cyc * math.pi * 3)) * 64 * (1 - .35 * p)
    base_y = cy1 - 120
    yy = base_y - bounce
    light_blob(img, CYAN, x, yy, 190, .38, 2.2)
    d = ImageDraw.Draw(img, 'RGBA')
    d.ellipse((x - 70, base_y + 12, x + 70, base_y + 44), fill=(0, 0, 0, int(150 - bounce)))
    sz = 62 + 8 * math.sin(lt * 3.2)
    rot = .35 * math.sin(cyc * math.pi * 2)
    pts = [(x, yy - sz), (x + sz * .64, yy), (x, yy + sz), (x - sz * .64, yy)]
    pts = [(x + (px_ - x) * math.cos(rot) - (py_ - yy) * math.sin(rot), yy + (px_ - x) * math.sin(rot) + (py_ - yy) * math.cos(rot)) for px_, py_ in pts]
    d.polygon(pts, fill=(180, 250, 242, 245))
    d.line(pts + [pts[0]], fill=(255, 255, 255, 240), width=3)
    d.line([pts[0], pts[2]], fill=(94, 234, 212, 180), width=1)
    for i in range(6):
        ang = lt * 1.8 + i * 1.047
        sx_, sy_ = x + math.cos(ang) * 108, yy + math.sin(ang) * 62
        paste_rgba(img, dot_sprite(GOLD if i % 2 else CYAN, 7), sx_ - 7, sy_ - 7, .75)
    # HUD labels
    d = ImageDraw.Draw(img, 'RGBA')
    d.rounded_rectangle((px + 36, py + 36, px + 260, py + 74), radius=19, fill=(8, 14, 28, 210), outline=CYAN + (130,), width=1)
    put_text(img, px + 50, py + 45, '实时预览 · 30 FPS', F_BOLD, 20, (198, 248, 238), 1)
    put_text(img, px + pw - 230, py + 44, 'Frame %03d / 120' % int((lt * 12) % 120), F_MONO, 20, SOFT, 1)
    d.line((cx0, py + ph - 52, cx1, py + ph - 52), fill=(80, 95, 150, 80), width=1)
    put_text(img, px + 24, py + ph - 44, '动画预览 · animation.ganim', F_REG, 19, DIM, 1)
    # ---- timeline panel ----
    tx, ty, tw_, th_ = 1060, 330, 750, 560
    paste_rgba(img, glass(tw_, th_, 24, (8, 12, 26, 224), accent=CYAN), tx - 24, ty - 24, 1)
    d = ImageDraw.Draw(img, 'RGBA')
    put_text(img, tx + 20, ty + 14, '时间轴 TIMELINE', F_BOLD, 22, WHITE, 1)
    put_text(img, tx + tw_ - 150, ty + 16, '60 FPS · Loop', F_MONO, 18, DIM, 1)
    # ruler
    rx0, rx1 = tx + 182, tx + tw_ - 26
    ry = ty + 66
    for i in range(0, 13):
        x_ = rx0 + (rx1 - rx0) * i / 12
        d.line((x_, ry, x_, ry + (12 if i % 3 == 0 else 6)), fill=(130, 146, 190, 150), width=1)
        if i % 3 == 0:
            put_text(img, x_ - 10, ry - 22, '%02d' % (i * 10), F_MONO, 16, DIM, 1)
    d.line((rx0, ry + 16, rx1, ry + 16), fill=(90, 105, 160, 110), width=1)
    # tracks
    tracks = [('Transform X', CYAN, .02, .48, 5), ('Transform Y', VIOLET, .12, .62, 4), ('Rotation', PINK, .34, .82, 3),
              ('Scale 缩放', GOLD, .18, .72, 4), ('Glow 发光', GREEN, .46, .94, 3)]
    p_play = (lt * .33) % 1.0
    for ti, (label, col, a, b, nk) in enumerate(tracks):
        y_ = ty + 112 + ti * 58
        d.rounded_rectangle((tx + 16, y_, tx + tw_ - 16, y_ + 46), radius=10, fill=(255, 255, 255, 10) if ti % 2 == 0 else (0, 0, 0, 0))
        put_text(img, tx + 24, y_ + 11, label, F_REG, 19, (206, 218, 242), 1, shadow=False)
        la = rx0 + (rx1 - rx0) * a; lb = rx0 + (rx1 - rx0) * b
        d.rounded_rectangle((la, y_ + 10, lb, y_ + 36), radius=13, fill=col + (54,), outline=col + (140,), width=1)
        for k in range(nk):
            kp = k / (nk - 1)
            kx = la + (lb - la) * kp
            near = math.exp(-((kp - p_play) ** 2) / .0035)
            rs = 5 + int(4 * near)
            d.polygon([(kx, y_ + 23 - rs), (kx + rs, y_ + 23), (kx, y_ + 23 + rs), (kx - rs, y_ + 23)], fill=(255, 255, 255, 250) if near > .3 else col + (230,))
    # curve editor
    cy_0 = ty + 420
    d.line((tx + 20, cy_0, tx + tw_ - 20, cy_0), fill=(90, 105, 160, 90), width=1)
    put_text(img, tx + 24, cy_0 + 10, '缓动曲线 EASE', F_BOLD, 18, SOFT, 1)
    gx0, gy0, gx1, gy1 = tx + 250, cy_0 + 84, tx + tw_ - 34, cy_0 + 12
    # grid
    for i in range(5):
        d.line((gx0, gy0 - (gy0 - gy1) * i / 4, gx1, gy0 - (gy0 - gy1) * i / 4), fill=(90, 105, 160, 45), width=1)
    curve_pts = []
    for i in range(61):
        u = i / 60
        e = ease_in_out(u)
        curve_pts.append((lerp(gx0, gx1, u), lerp(gy0, gy1, e)))
    d.line(curve_pts, fill=PINK + (235,), width=4, joint='curve')
    # control handles
    d.line((gx0, gy0, gx0 + (gx1 - gx0) * .25, gy0 - (gy0 - gy1) * .9), fill=CYAN + (160,), width=1)
    d.line((gx1, gy1, gx1 - (gx1 - gx0) * .25, gy1 + (gy0 - gy1) * .9), fill=CYAN + (160,), width=1)
    for hx, hy in [(gx0 + (gx1 - gx0) * .25, gy0 - (gy0 - gy1) * .9), (gx1 - (gx1 - gx0) * .25, gy1 + (gy0 - gy1) * .9)]:
        d.ellipse((hx - 6, hy - 6, hx + 6, hy + 6), fill=CYAN + (240,))
    e = ease_in_out(p_play)
    dotx, doty = lerp(gx0, gx1, p_play), lerp(gy0, gy1, e)
    d.ellipse((dotx - 8, doty - 8, dotx + 8, doty + 8), fill=(255, 255, 255, 255))
    # playhead
    phx = rx0 + (rx1 - rx0) * p_play
    d.line((phx, ry, phx, ty + 390), fill=PINK + (230,), width=2)
    d.polygon([(phx - 8, ry - 8), (phx + 8, ry - 8), (phx, ry + 4)], fill=PINK + (255,))
    tagline(img, '让每一帧，都有节奏。', VIOLET, 962)
    return img

def adsr_curve(u):
    # attack .15, decay .2, sustain .45 level .65, release .25
    if u < .18: return u / .18
    if u < .36: return 1 - (u - .18) / .18 * .35
    if u < .74: return .65
    return max(0, .65 * (1 - (u - .74) / .26))

def scene_audio(t):
    """61.2-67.0 audio editor"""
    t0 = 61.2; lt = t - t0
    img = fresh_bg()
    light_blob(img, CYAN, W * .2, H * .24, 620, .2, 2.1)
    light_blob(img, VIOLET, W * .84, H * .76, 620, .18, 2.1)
    d = ImageDraw.Draw(img, 'RGBA')
    grid_lines(d, t, color=(90, 140, 180), step=96, alpha=18, dx=-t * 12)
    dust(img, t, 30, .62)
    scene_title_block(img, 'SOUND DESIGN  ·  WAVEFORM  ·  SEQUENCER', '音效创作编辑器', '波形编辑 · ADSR 包络 · 音序器 · 一键导出 WAV', CYAN, t, t0)
    # waveform panel
    wx, wy, ww, wh = 110, 330, 900, 560
    paste_rgba(img, glass(ww, wh, 24, (7, 13, 24, 226), accent=CYAN), wx - 24, wy - 24, 1)
    d = ImageDraw.Draw(img, 'RGBA')
    put_text(img, wx + 22, wy + 16, 'SFX · Jump_Charge.wav', F_MONO, 22, WHITE, 1)
    put_text(img, wx + ww - 230, wy + 18, '44.1 kHz · Stereo', F_MONO, 18, DIM, 1)
    gx0, gx1, gy_mid = wx + 30, wx + ww - 30, wy + 270
    # center line
    d.line((gx0, gy_mid, gx1, gy_mid), fill=(110, 132, 180, 80), width=1)
    # grid vertical
    for i in range(1, 10):
        x_ = lerp(gx0, gx1, i / 10)
        d.line((x_, wy + 80, x_, wy + wh - 100), fill=(100, 120, 170, 35), width=1)
        put_text(img, x_ - 16, wy + wh - 86, '%.1fs' % (i * .12), F_MONO, 16, DIM, 1)
    nb = 118; bw = (gx1 - gx0) / nb
    p_play = (lt * .23) % 1.0
    for i in range(nb):
        u = i / (nb - 1)
        env = (.35 + .65 * math.sin(u * math.pi) ** .6) * (1 - .6 * max(0, u - .72) / .28)
        tone = abs(math.sin(u * 34 + lt * 2.4) * .55 + math.sin(u * 91 - lt * 3.2) * .3 + math.sin(u * 13 + 1.2) * .35)
        amp = max(.05, min(1, env * (.35 + tone))) * (0.85 + .15 * math.sin(lt * 7 + i * .4))
        hh = amp * 178
        x_ = gx0 + i * bw
        played = u <= p_play
        col = CYAN if played else (90, 116, 160)
        d.rounded_rectangle((x_, gy_mid - hh, x_ + max(2, bw - 2), gy_mid + hh), radius=2, fill=col + (235 if played else 150,))
    # playhead
    phx = lerp(gx0, gx1, p_play)
    d.line((phx, wy + 70, phx, wy + wh - 104), fill=(255, 255, 255, 220), width=2)
    d.ellipse((phx - 6, wy + 64, phx + 6, wy + 76), fill=PINK + (255,))
    # transport buttons
    bx = wx + 34; by = wy + wh - 58
    d.rounded_rectangle((bx, by, bx + 126, by + 40), radius=20, fill=CYAN + (40,), outline=CYAN + (190,), width=1)
    d.polygon([(bx + 22, by + 11), (bx + 22, by + 29), (bx + 36, by + 20)], fill=(206, 250, 240, 255))
    put_text(img, bx + 46, by + 8, '试听', F_BOLD, 20, (206, 250, 240), 1)
    d.rounded_rectangle((bx + 142, by, bx + 286, by + 40), radius=20, fill=(255, 255, 255, 14), outline=(170, 186, 220, 110), width=1)
    put_text(img, bx + 160, by + 8, '↓ 导出 WAV', F_REG, 20, SOFT, 1)
    # ADSR panel
    ax, ay, aw, ah = 1060, 330, 750, 240
    paste_rgba(img, glass(aw, ah, 24, (7, 13, 24, 226), accent=VIOLET), ax - 24, ay - 24, 1)
    d = ImageDraw.Draw(img, 'RGBA')
    put_text(img, ax + 22, ay + 14, 'ADSR 包络', F_BOLD, 22, WHITE, 1)
    put_text(img, ax + aw - 130, ay + 16, 'ENVELOPE', F_EN, 17, DIM, 1, spacing=2)
    gx0_, gx1_, gy0_, gy1_ = ax + 30, ax + 500, ay + 190, ay + 70
    for i in range(4):
        d.line((gx0_, gy0_ - (gy0_ - gy1_) * i / 3, gx1_, gy0_ - (gy0_ - gy1_) * i / 3), fill=(100, 120, 170, 40), width=1)
    pts = []
    for i in range(101):
        u = i / 100
        pts.append((lerp(gx0_, gx1_, u), lerp(gy0_, gy1_, adsr_curve(u))))
    d.polygon(pts + [(gx1_, gy0_), (gx0_, gy0_)], fill=VIOLET + (46,))
    d.line(pts, fill=VIOLET + (245,), width=4, joint='curve')
    u = (lt * .4) % 1.0
    dx_, dy_ = lerp(gx0_, gx1_, u), lerp(gy0_, gy1_, adsr_curve(u))
    d.ellipse((dx_ - 7, dy_ - 7, dx_ + 7, dy_ + 7), fill=(255, 255, 255, 255))
    # ADSR labels & values
    labels = [('A', '0.08s'), ('D', '0.22s'), ('S', '0.65'), ('R', '0.31s')]
    for i, (k, v) in enumerate(labels):
        lx = ax + 540; ly = ay + 68 + i * 38
        d.rounded_rectangle((lx, ly, lx + 34, ly + 30), radius=8, fill=CYAN + (42,), outline=CYAN + (140,), width=1)
        put_text(img, lx + 8, ly + 4, k, F_EN, 18, CYAN, 1)
        put_text(img, lx + 48, ly + 4, v, F_MONO, 18, (200, 214, 240), 1)
    # sequencer panel
    sx, sy, sw_, sh_ = 1060, 585, 750, 305
    paste_rgba(img, glass(sw_, sh_, 24, (7, 13, 24, 226), accent=PINK), sx - 24, sy - 24, 1)
    d = ImageDraw.Draw(img, 'RGBA')
    put_text(img, sx + 22, sy + 14, '音序器 SEQUENCER', F_BOLD, 22, WHITE, 1)
    put_text(img, sx + sw_ - 160, sy + 16, 'BPM 128 · 4/4', F_MONO, 17, DIM, 1)
    row_names = [('Kick', GOLD), ('Snare', PINK), ('HiHat', CYAN), ('Lead', VIOLET)]
    step = int((lt * 1.8)) % 8
    pattern = [[1,0,0,0,1,0,0,0], [0,0,1,0,0,0,1,0], [1,0,1,1,1,0,1,1], [1,1,0,1,0,1,1,0]]
    for r, (nm, col) in enumerate(row_names):
        y_ = sy + 62 + r * 52
        put_text(img, sx + 22, y_ + 8, nm, F_REG, 18, (200, 214, 240), 1)
        for c in range(8):
            x_ = sx + 120 + c * 72
            on = pattern[r][c]
            active = (c == step)
            fill = col + (int((215 if active else 95) if on else 16),)
            d.rounded_rectangle((x_, y_, x_ + 58, y_ + 38), radius=9, fill=fill, outline=(col if active else (120, 140, 180)) + (210 if active else 60,), width=2 if active else 1)
            if on and active:
                paste_rgba(img, radial(col, 46, 1.8), x_ + 29 - 46, y_ + 19 - 46, .35)
    # step playhead bar
    bx_ = sx + 120 + step * 72 - 4
    d.rounded_rectangle((bx_, sy + 48, bx_ + 66, sy + 50), radius=1, fill=PINK + (220,))
    tagline(img, '从一段波形，到一整个世界的声音。', CYAN, 962)
    return img

# --- tile map layout ---
MAP_ROWS = [
    'TTTTTTTTTTTTTTTT',
    'T..,..,....WWW.T',
    'T.=====.~~~WWW.T',
    'T.=..=..~~~....T',
    'T.=C.=..~~~.^^.T',
    'T.=====..~~..^^T',
    'T...^...~~~~...T',
    'TTTTTTTTTTTTTTTT',
]
TILE_COL = {'T': (34, 84, 62), '.': (56, 112, 68), ',': (204, 168, 96), '=': (168, 144, 110),
            '~': (36, 112, 170), 'W': (122, 78, 62), 'C': (214, 158, 46), '^': (48, 140, 110)}

def draw_tile(d, img, x, y, s, ch, u, alpha=255):
    if alpha <= 0: return
    if ch == 'T':
        d.rounded_rectangle((x + 2, y + 2, x + s - 2, y + s - 2), radius=8, fill=(24, 58, 44, alpha))
        d.ellipse((x + s * .16, y + s * .1, x + s * .84, y + s * .72), fill=(38, 104, 70, alpha))
        d.ellipse((x + s * .26, y + s * .16, x + s * .66, y + s * .52), fill=(52, 134, 86, alpha))
        d.rectangle((x + s * .44, y + s * .68, x + s * .56, y + s * .9), fill=(72, 54, 40, alpha))
    elif ch == '.':
        d.rounded_rectangle((x, y, x + s - 1, y + s - 1), radius=6, fill=(50, 104, 64, alpha))
        for k in range(3):
            d.line((x + 12 + k * 17, y + s - 18, x + 16 + k * 17, y + s - 26), fill=(78, 146, 88, alpha), width=2)
    elif ch == ',':
        d.rounded_rectangle((x, y, x + s - 1, y + s - 1), radius=6, fill=(176, 142, 92, alpha))
        for (ox, oy) in [(16, 20), (44, 46), (28, 58)]:
            d.ellipse((x + ox - 3, y + oy - 2, x + ox + 3, y + oy + 2), fill=(140, 108, 70, alpha))
    elif ch == '=':
        d.rounded_rectangle((x + 1, y + 1, x + s - 2, y + s - 2), radius=4, fill=(126, 118, 112, alpha))
        d.rectangle((x + 4, y + 4, x + s - 5, y + 10), fill=(160, 150, 140, alpha))
    elif ch == '~':
        phase = math.sin(u * 8 + x * .03 + y * .04)
        d.rounded_rectangle((x, y, x + s - 1, y + s - 1), radius=4, fill=(26, 86, 146, alpha))
        d.arc((x + 8, y + 16 + int(phase * 4), x + s - 12, y + s - 18 + int(phase * 4)), 200, 340, fill=(98, 180, 226, alpha), width=3)
        d.arc((x + 14, y + 34 - int(phase * 4), x + s - 8, y + s - 8 - int(phase * 4)), 200, 340, fill=(70, 150, 206, alpha), width=2)
    elif ch == 'W':
        d.rounded_rectangle((x + 1, y + 1, x + s - 2, y + s - 2), radius=5, fill=(104, 64, 54, alpha))
        for ry in range(3):
            for rx in range(2):
                d.rectangle((x + 7 + rx * (s // 2 - 2), y + 8 + ry * (s // 3), x + 7 + rx * (s // 2 - 2) + s // 2 - 12, y + 8 + ry * (s // 3) + s // 5), fill=(142, 86, 70, alpha))
        d.rectangle((x + s * .38, y + s - 28, x + s * .62, y + s - 4), fill=(52, 34, 32, alpha))
    elif ch == 'C':
        d.rounded_rectangle((x, y, x + s - 1, y + s - 1), radius=6, fill=(64, 112, 72, alpha))
        glow = .6 + .4 * math.sin(u * 5)
        d.rounded_rectangle((x + 16, y + 22, x + s - 16, y + s - 14), radius=6, fill=(236, 184, 62, alpha), outline=(255, 238, 160, alpha), width=2)
        d.rectangle((x + 16, y + 34, x + s - 16, y + 40), fill=(150, 96, 30, alpha))
        d.ellipse((x + s // 2 - 4, y + 32, x + s // 2 + 4, y + 42), fill=(120, 246, 220, int(alpha * glow)))
    elif ch == '^':
        d.rounded_rectangle((x, y, x + s - 1, y + s - 1), radius=6, fill=(44, 104, 74, alpha))
        d.polygon([(x + s // 2, y + 12), (x + s // 2 + 16, y + s - 18), (x + s // 2, y + s - 28), (x + s // 2 - 16, y + s - 18)], fill=(74, 168, 126, alpha))
        d.ellipse((x + s // 2 - 5, y + s // 2 - 4, x + s // 2 + 5, y + s // 2 + 6), fill=(230, 140, 190, alpha))

def scene_tilemap(t):
    """67.0-73.0 tilemap creator"""
    t0 = 67.0; lt = t - t0
    img = fresh_bg()
    light_blob(img, GREEN, W * .78, H * .24, 640, .18, 2.2)
    light_blob(img, GOLD, W * .2, H * .8, 540, .12, 2.2)
    d = ImageDraw.Draw(img, 'RGBA')
    grid_lines(d, t, color=(100, 160, 130), step=96, alpha=16, dx=t * 8)
    dust(img, t, 28, .55)
    scene_title_block(img, 'TILEMAP  ·  BRUSH  ·  AUTO TILE  ·  COLLISION', '瓦片地图创作器', '笔刷绘制 · 自动图块 · 多层地图 · 碰撞编辑 · 地图工程查看', GREEN, t, t0)
    # palette panel left
    px, py, pw, ph = 110, 330, 290, 580
    paste_rgba(img, glass(pw, ph, 24, (7, 13, 22, 226), accent=GREEN), px - 24, py - 24, 1)
    d = ImageDraw.Draw(img, 'RGBA')
    put_text(img, px + 18, py + 14, '图块集 TILESET', F_BOLD, 21, WHITE, 1)
    put_text(img, px + 18, py + 48, 'forest_tiles.png · 64px', F_MONO, 15, DIM, 1)
    pal = ['T', '.', ',', '=', '~', 'W', 'C', '^', 'T']
    sel = int(lt * .8) % 6
    for i, ch in enumerate(pal):
        col = i % 3; row = i // 3
        x_ = px + 22 + col * 82; y_ = py + 88 + row * 82
        draw_tile(d, img, x_, y_, 70, ch, lt, 255)
        d.rounded_rectangle((x_, y_, x_ + 70, y_ + 70), radius=8, outline=((255, 255, 255, 240) if i == sel else (110, 140, 130, 100)), width=3 if i == sel else 1)
    put_text(img, px + 20, py + 360, '图层 LAYERS', F_BOLD, 19, SOFT, 1)
    layers = [('角色与事件', GOLD, '●'), ('前景物件', GREEN, '●'), ('地面 Ground', CYAN, '●'), ('碰撞 Collision', PINK, '○')]
    for i, (nm, col, dot) in enumerate(layers):
        y_ = py + 400 + i * 42
        if i == 2:
            d.rounded_rectangle((px + 12, y_ - 6, px + pw - 12, y_ + 30), radius=9, fill=CYAN + (28,), outline=CYAN + (90,), width=1)
        put_text(img, px + 26, y_ + 1, dot, F_BOLD, 18, col if i == 2 else DIM, 1, shadow=False)
        put_text(img, px + 50, y_ + 1, nm, F_REG, 19, col if i == 2 else SOFT, 1, shadow=False)
    # map panel
    mx, my, mw, mh = 430, 330, 1380, 580
    paste_rgba(img, glass(mw, mh, 24, (7, 13, 22, 226), accent=CYAN), mx - 24, my - 24, 1)
    d = ImageDraw.Draw(img, 'RGBA')
    cols, rows = len(MAP_ROWS[0]), len(MAP_ROWS)
    ts = 64
    map_w, map_h = cols * ts, rows * ts
    ox = mx + (mw - map_w) // 2; oy = my + 34
    # background of map
    d.rectangle((ox - 4, oy - 4, ox + map_w + 4, oy + map_h + 4), fill=(4, 8, 16, 255), outline=(100, 130, 160, 100))
    draw_p = ease_out(seg(lt, .3, 2.6))
    collision_on = lt > 4.3
    for r in range(rows):
        for c in range(cols):
            ch = MAP_ROWS[r][c]
            u = (c + r * 0.55) / (cols + rows * 0.55 - 1)
            if u > draw_p * 1.12: continue
            draw_tile(d, img, ox + c * ts, oy + r * ts, ts, ch, lt, 255)
            if collision_on and ch in 'T~W':
                d.rectangle((ox + c * ts + 1, oy + r * ts + 1, ox + c * ts + ts - 2, oy + r * ts + ts - 2), fill=(255, 90, 120, 46))
                for k in range(0, ts, 14):
                    d.line((ox + c * ts + k, oy + r * ts + ts - 2, ox + c * ts + min(ts - 2, k + 20), oy + r * ts + 1), fill=(255, 110, 140, 90), width=1)
    # brush cursor 2x2 moving along path/cells
    bc = int(2 + (lt * 1.6) % 11); br = int(3 + (lt * .9) % 3)
    bx_, by_ = ox + bc * ts, oy + br * ts
    d.rounded_rectangle((bx_ - 4, by_ - 4, bx_ + ts * 2 + 4, by_ + ts * 2 + 4), radius=8, outline=(255, 255, 255, 235), width=3)
    corner_brackets(d, (bx_ - 8, by_ - 8, bx_ + ts * 2 + 8, by_ + ts * 2 + 8), GOLD + (255,), 20, 3)
    # status bar
    put_text(img, mx + 26, my + mh - 30, '地图工程：forest_shrine.gemap  ·  16 × 8  ·  64 px  ·  Zoom 100%', F_REG, 18, SOFT, 1)
    put_text(img, mx + mw - 240, my + 14, 'LIVE CANVAS', F_EN, 16, DIM, 1, spacing=2)
    if collision_on:
        ca = seg(lt, 4.3, 4.8)
        d.rounded_rectangle((mx + mw - 190, my + mh - 42, mx + mw - 28, my + mh - 8), radius=17, fill=PINK + (int(48 * ca),), outline=PINK + (int(220 * ca),), width=1)
        put_text(img, mx + mw - 174, my + mh - 36, '碰撞视图 ON', F_BOLD, 18, (255, 200, 220), ca)
    tagline(img, '像搭积木一样，搭出你的世界。', GREEN, 962)
    return img

def scene_lighting(t):
    """73.0-79.0 realtime lighting"""
    t0 = 73.0; lt = t - t0
    img = zoom_bg('assets/shots/aether-boss.jpg', t, 73, 79, 1.03, 1.12, .5, .54, .5, .5)
    # dim overall
    img.paste(Image.new('RGB', (W, H), (3, 5, 14)), (0, 0), Image.new('L', (W, H), 126))
    # moving lights
    l1x = 380 + math.sin(lt * .9) * 190; l1y = 300 + math.cos(lt * .7) * 90
    l2x = 1420 + math.cos(lt * .8) * 200; l2y = 520 + math.sin(lt * 1.1) * 120
    l3x = 980 + math.sin(lt * 1.3 + 1) * 260; l3y = 760 + math.cos(lt * .9) * 70
    light_blob(img, CYAN, l1x, l1y, 580, .58, 2.0)
    light_blob(img, PINK, l2x, l2y, 540, .52, 2.0)
    light_blob(img, GOLD, l3x, l3y, 380, .42, 2.1)
    img.paste(Image.new('RGB', (W, H), (3, 5, 12)), (0, 0), top_shade_mask())
    dust(img, t, 34, .7)
    scene_title_block(img, 'REALTIME LIGHTING  ·  SHADOWS  ·  EXPOSURE', '实时光照系统', '多点光源 · 实时阴影 · 环境光 · 曝光 · 夜景预设', GOLD, t, t0)
    # lighting control panel
    px, py, pw, ph = 110, 590, 560, 350
    paste_rgba(img, glass(pw, ph, 24, (7, 12, 24, 224), accent=GOLD), px - 24, py - 24, 1)
    d = ImageDraw.Draw(img, 'RGBA')
    put_text(img, px + 20, py + 14, '光照环境 LIGHT ENVIRONMENT', F_BOLD, 20, WHITE, 1)
    sliders = [('环境光 Ambient', .34 + .06 * math.sin(lt * .9), CYAN), ('曝光 Exposure', 1.18 + .12 * math.sin(lt * .6 + 1), GOLD),
               ('主光强度 Key', .72 + .1 * math.sin(lt * 1.1 + 2), PINK), ('阴影质量 Shadow', .86, VIOLET)]
    for i, (nm, v, col) in enumerate(sliders):
        y_ = py + 68 + i * 56
        put_text(img, px + 22, y_, nm, F_REG, 20, (212, 224, 248), 1, shadow=False)
        put_text(img, px + pw - 92, y_, '%.2f' % v if i < 3 else '高', F_MONO, 19, col, 1, shadow=False)
        tx0, tx1 = px + 210, px + pw - 40
        d.rounded_rectangle((tx0, y_ + 16, tx1, y_ + 24), radius=4, fill=(255, 255, 255, 30))
        vv = clamp(v if i < 3 else .86, .04, 1.0)
        kx = lerp(tx0, tx1, vv)
        d.rounded_rectangle((tx0, y_ + 16, kx, y_ + 24), radius=4, fill=col + (230,))
        d.ellipse((kx - 9, y_ + 11, kx + 9, y_ + 29), fill=(255, 255, 255, 255), outline=col + (255,), width=2)
    # toggles
    toggles = [('实时阴影 ON', True), ('HDR 辉光 ON', True), ('体积光', False)]
    tx_ = px + 22
    for nm, on in toggles:
        tw_ = text_w(nm, F_REG, 18) + 44
        d.rounded_rectangle((tx_, py + ph - 58, tx_ + tw_, py + ph - 22), radius=18,
                            fill=(CYAN + (44,)) if on else (255, 255, 255, 14), outline=(CYAN if on else (150, 166, 200)) + (150,), width=1)
        put_text(img, tx_ + 14, py + ph - 52, nm, F_REG, 18, (206, 248, 240) if on else SOFT, 1, shadow=False)
        tx_ += tw_ + 12
    # preset pills on right
    presets = ['黄昏', '霓虹', '地牢']
    for i, nm in enumerate(presets):
        active = int(lt * .7) % 3 == i
        bx = 1470 + i * 122; by = 600
        a = ease_out(seg(t, 74.2 + i * .18, 74.9 + i * .18))
        if a <= 0: continue
        d.rounded_rectangle((bx, by, bx + 104, by + 44), radius=22, fill=(GOLD + (54,)) if active else (10, 16, 30, 200), outline=(GOLD if active else (150, 166, 200)) + (200,), width=2 if active else 1)
        put_text(img, bx + 26, by + 9, nm, F_BOLD, 20, (255, 236, 190) if active else SOFT, a)
    put_text(img, 1470, 560, 'PRESETS · 预设', F_BOLD, 18, GOLD, 1, spacing=1)
    tagline(img, '让光，成为氛围的一部分。', GOLD, 962)
    return img

def scene_physics(t):
    """79.0-85.5 3D physics + import"""
    t0 = 79.0; lt = t - t0
    img = fresh_bg()
    light_blob(img, BLUE, W * .25, H * .3, 620, .2, 2.1)
    light_blob(img, VIOLET, W * .82, H * .72, 640, .2, 2.1)
    d = ImageDraw.Draw(img, 'RGBA')
    grid_lines(d, t, color=(100, 130, 210), step=96, alpha=18, dx=t * 9)
    dust(img, t, 30, .6)
    scene_title_block(img, 'PHYSICS 3D  ·  RIGID BODIES  ·  UNIVERSAL IMPORT', '3D 物理引擎与全能导入', '刚体 · 碰撞体 · 重力 · 冲量 · 射线检测 — 更多格式，导入即可用', BLUE, t, t0)
    # physics panel
    px, py, pw, ph = 110, 330, 860, 580
    paste_rgba(img, glass(pw, ph, 24, (7, 12, 24, 226), accent=BLUE), px - 24, py - 24, 1)
    d = ImageDraw.Draw(img, 'RGBA')
    put_text(img, px + 20, py + 14, '3D 物理世界 · physics.gescn', F_BOLD, 20, WHITE, 1)
    put_text(img, px + pw - 210, py + 16, 'SIMULATING · 60 Hz', F_MONO, 16, GREEN, 1)
    floor_y = py + ph - 110
    # perspective floor
    for i in range(1, 7):
        yy_ = floor_y - (ph - 100) * (i / 7) ** 1.8 * .55
        d.line((px + 20, yy_, px + pw - 20, yy_), fill=(90, 120, 180, 42), width=1)
    d.line((px + 20, floor_y, px + pw - 20, floor_y), fill=(120, 160, 230, 160), width=2)
    # bodies
    colors = [CYAN, VIOLET, PINK, GOLD, GREEN, BLUE, (255, 140, 110)]
    fi_all = int(lt * 60)
    for i in range(7):
        xs, ys, rots, sz = sim_bounce(100 + i)
        fi = min(len(xs) - 1, int(((lt + i * .23) % 4.8) * 60))
        ux = xs[fi]; uy = ys[fi]; ang = rots[fi]; s = sz * .78
        x_ = px + 40 + ux * (pw - 80); y_ = py + 70 + (uy - .05) * 450
        # shadow on floor
        sh = max(0, 1 - (floor_y - y_) / 430)
        d.ellipse((x_ - s * .55 - 10 * sh, floor_y - 12, x_ + s * .55 + 10 * sh, floor_y + 8), fill=(0, 0, 0, int(70 + 110 * sh)))
        col = colors[i]
        glow = radial(col, int(s * 1.05), 2.0)
        paste_rgba(img, glow, x_ - int(s * 1.05), y_ - int(s * 1.05), .22)
        d = ImageDraw.Draw(img, 'RGBA')
        if i % 2 == 0:
            # 3D wire-ish cube: front square + offset top/side
            dx_, dy_ = int(math.sin(ang) * 16), int(-abs(math.sin(ang)) * 10 - 8)
            d.polygon([(x_ - s / 2 + dx_, y_ - s / 2 + dy_), (x_ + s / 2 + dx_, y_ - s / 2 + dy_), (x_ + s / 2, y_ - s / 2), (x_ - s / 2, y_ - s / 2)], fill=tuple(min(255, c + 50) for c in col) + (210,))
            d.rounded_rectangle((x_ - s / 2, y_ - s / 2, x_ + s / 2, y_ + s / 2), radius=8, fill=col + (210,), outline=(255, 255, 255, 200), width=2)
            d.line((x_ - s / 2, y_ - s / 2, x_ - s / 2 + dx_, y_ - s / 2 + dy_), fill=(255, 255, 255, 180), width=2)
            d.line((x_ + s / 2, y_ - s / 2, x_ + s / 2 + dx_, y_ - s / 2 + dy_), fill=(255, 255, 255, 180), width=2)
            put_text(img, x_ - 18, y_ - 13, '%d' % (i + 1), F_MONO, 20, (10, 16, 30), 1, shadow=False)
        else:
            d.ellipse((x_ - s / 2, y_ - s / 2, x_ + s / 2, y_ + s / 2), fill=col + (215,), outline=(255, 255, 255, 210), width=2)
            d.ellipse((x_ - s * .28, y_ - s * .32, x_ - s * .06, y_ - s * .1), fill=(255, 255, 255, 130))
            put_text(img, x_ - 10, y_ - 13, '%d' % (i + 1), F_MONO, 20, (10, 16, 30), 1, shadow=False)
    # raycast beam
    ray_t = (lt * .8) % 1.0
    rx0, ry0 = px + 50, py + 64; rx1, ry1 = px + pw - 60, py + 250 + int(math.sin(lt * 2) * 80)
    d.line((rx0, ry0, lerp(rx0, rx1, ray_t), lerp(ry0, ry1, ray_t)), fill=CYAN + (120,), width=2)
    hit_x, hit_y = lerp(rx0, rx1, ray_t), lerp(ry0, ry1, ray_t)
    d.ellipse((hit_x - 6, hit_y - 6, hit_x + 6, hit_y + 6), fill=(255, 255, 255, 230), outline=CYAN + (255,), width=2)
    put_text(img, px + 20, py + ph - 46, '7 刚体 · 12 碰撞体 · 重力 -9.8 m/s² · 弹性 0.62', F_REG, 19, SOFT, 1)
    # import panel
    ix, iy, iw, ih = 1010, 330, 800, 580
    paste_rgba(img, glass(iw, ih, 24, (7, 12, 24, 226), accent=VIOLET), ix - 24, iy - 24, 1)
    d = ImageDraw.Draw(img, 'RGBA')
    put_text(img, ix + 20, iy + 14, '格式导入 ASSET IMPORT', F_BOLD, 20, WHITE, 1)
    put_text(img, ix + iw - 210, iy + 16, 'IMPORT → READY', F_MONO, 16, VIOLET, 1)
    # hub
    hubx, huby = ix + 130, iy + 160
    light_blob(img, VIOLET, hubx, huby, 120, .35, 2.0)
    d.ellipse((hubx - 74, huby - 74, hubx + 74, huby + 74), fill=(18, 22, 48, 235), outline=VIOLET + (230,), width=3)
    put_text(img, hubx, huby - 30, 'GEngine', F_BOLD, 22, WHITE, 1, align='center')
    put_text(img, hubx, huby + 2, '导入中心', F_REG, 20, (200, 214, 246), 1, align='center')
    # formats
    formats = [('PNG / JPG / WebP', '贴图与精灵', CYAN), ('WAV / OGG / MP3', '音效与音乐', GREEN), ('OBJ 模型', '网格与材质', GOLD),
               ('glTF / GLB', '完整 3D 场景', VIOLET), ('Tiled TMX / TSX', '瓦片地图', GREEN), ('TTF / OTF', '字体与 UI', PINK),
               ('GLSL', '着色器', BLUE), ('GEPAK', '资源包', GOLD)]
    fx0, fy0 = ix + 242, iy + 92
    for i, (fmt, desc, col) in enumerate(formats):
        a = ease_out(seg(lt, .5 + i * .22, 1.1 + i * .22))
        if a <= 0: continue
        col_i = i % 2; row_i = i // 2
        x_ = fx0 + col_i * 262; y_ = fy0 + row_i * 102 + int((1 - a) * 24)
        d.rounded_rectangle((x_, y_, x_ + 242, y_ + 80), radius=16, fill=(12, 18, 38, int(220 * a)), outline=col + (int(175 * a),), width=1)
        d.rounded_rectangle((x_ + 14, y_ + 22, x_ + 50, y_ + 58), radius=10, fill=col + (int(46 * a),), outline=col + (int(170 * a),), width=1)
        # abstract glyph inside icon: diamond + dot
        d.polygon([(x_ + 32, y_ + 31), (x_ + 42, y_ + 40), (x_ + 32, y_ + 49), (x_ + 22, y_ + 40)], fill=col + (int(220 * a),))
        put_text(img, x_ + 62, y_ + 13, fmt, F_BOLD, 18, (228, 236, 252), a, shadow=False)
        put_text(img, x_ + 62, y_ + 44, desc, F_REG, 17, SOFT, a, shadow=False)
        # little arrow pulse from hub toward chips for first 4
        if i < 2:
            d.line((hubx + 74, huby, x_ - 8, y_ + 40), fill=col + (int(80 * a),), width=2)
    # pipeline bar
    a = ease_out(seg(lt, 2.8, 3.6))
    d.rounded_rectangle((ix + 24, iy + ih - 78, ix + iw - 24, iy + ih - 26), radius=16, fill=(10, 16, 34, int(200 * a)), outline=(120, 140, 190, int(110 * a)), width=1)
    put_text(img, ix + 44, iy + ih - 64, '拖入文件  →  复制 / 转码进 assets  →  自动生成 .geimport  →  场景中立即可用', F_REG, 20, (210, 222, 246), a)
    tagline(img, '真实的重力，顺畅的导入。', BLUE, 962)
    return img

def scene_recap(t):
    """85.5-88.0 quick recap"""
    t0 = 85.5; lt = t - t0
    img = fresh_bg()
    light_blob(img, VIOLET, W * .5, H * .25, 760, .22, 2.0)
    light_blob(img, CYAN, W * .25, H * .8, 560, .16, 2.1)
    dust(img, t, 34, .7)
    a0 = ease_out(seg(lt, .05, .6))
    put_text(img, W // 2, 150, 'EVERYTHING A CREATOR NEEDS', F_EN, 24, CYAN, a0, align='center', spacing=4)
    put_text(img, W // 2, 206, '五项全新创作力，一次到位。', F_BOLD, 76, WHITE, a0, align='center', spacing=3, glow=VIOLET, glow_r=20, glow_a=100)
    items = [('动画编辑器', '时间轴 · 关键帧', VIOLET), ('音效创作编辑器', '波形 · ADSR · WAV', CYAN), ('瓦片地图创作器', '笔刷 · 碰撞 · 工程', GREEN), ('实时光照系统', '多点光 · 阴影 · 曝光', GOLD), ('3D 物理引擎', '刚体 · 重力 · 射线', BLUE), ('全能格式导入', '图像 / 音频 / 3D / Tiled', PINK)]
    cw_, ch_ = 520, 174
    for i, (nm, desc, col) in enumerate(items):
        a = ease_out(seg(lt, .12 + i * .07, .55 + i * .07))
        if a <= 0: continue
        col_i = i % 3; row_i = i // 3
        x_ = 150 + col_i * 554; y_ = 400 + row_i * 226 + int((1 - a) * 22)
        paste_rgba(img, glass(cw_, ch_, 22, (9, 14, 30, 214), accent=col), x_ - 24, y_ - 24, a)
        d = ImageDraw.Draw(img, 'RGBA')
        d.rounded_rectangle((x_ + 26, y_ + 44, x_ + 78, y_ + 96), radius=16, fill=col + (46,), outline=col + (170,), width=1)
        put_text(img, x_ + 40, y_ + 58, '%02d' % (i + 1), F_EN, 22, col, a)
        put_text(img, x_ + 104, y_ + 40, nm, F_BOLD, 36, WHITE, a, shadow=False)
        put_text(img, x_ + 104, y_ + 98, desc, F_REG, 24, SOFT, a, shadow=False)
    tagline(img, '创造，从未如此顺手。', CYAN, 962)
    return img

# ============================================================
# GAMES SHOWCASE
# ============================================================
@lru_cache(maxsize=1)
def slides_mask():
    y = np.arange(H, dtype=np.float32)[:, None]
    x = np.arange(W, dtype=np.float32)[None, :]
    kb = np.clip((y - 430) / 430, 0, 1) ** 1.18 * 250
    kt = np.clip((280 - y) / 280, 0, 1) ** 1.1 * 246
    kl = np.clip(1 - x / 760, 0, 1) ** 1.4 * 110
    a = np.clip(np.maximum(np.maximum(kb, kl), kt), 0, 255).astype(np.uint8)
    return Image.fromarray(np.repeat(a, 1, axis=1), 'L')

@lru_cache(maxsize=1)
def slides_mask_placeholder():
    return None

def _slides_scene(t, title_block, overline, slides, accent_main, accent2, chips, tag, t0, t1, scan=False, hud=False):
    # slides: list of (start, image, label, chip_index)
    # current + crossfade
    idx = 0
    for i, s in enumerate(slides):
        if t >= s[0]: idx = i
    cur = slides[idx]
    z = lerp(1.03, 1.15, clamp((t - t0) / (t1 - t0)))
    cur_img = zoom_bg(cur[1], t, t0, t1, 1.03, 1.15, .48, .54, .48, .52)
    if idx > 0 and t < cur[0] + .65:
        prev = slides[idx - 1]
        prev_img = zoom_bg(prev[1], t, t0, t1, 1.03, 1.15, .48, .54, .48, .52)
        cur_img = Image.blend(prev_img, cur_img, smooth((t - cur[0]) / .65))
    img = cur_img
    if scan:
        img.paste(Image.new('RGB', (W, H), (0, 0, 0)), (0, 0), scanline_mask())
    # dark bottom + left gradient (cached mask)
    img.paste(Image.new('RGB', (W, H), (3, 5, 12)), (0, 0), slides_mask())
    # extra top scrim so in-game HUD never fights the overline / badge
    top_scrim = Image.new('RGBA', (W, 220), (0, 0, 0, 0))
    tsd = ImageDraw.Draw(top_scrim)
    for yy in range(220):
        if yy < 150: aa = 238
        else: aa = int(238 * max(0.0, 1 - (yy - 150) / 70) ** 1.2)
        tsd.line((0, yy, W, yy), fill=(3, 5, 12, aa))
    img.paste(Image.new('RGB', (W, 220), (3, 5, 12)), (0, 0), top_scrim.split()[3])
    d = ImageDraw.Draw(img, 'RGBA')
    if hud:
        corner_brackets(d, (42, 42, W - 42, H - 42), accent_main + (120,), 46, 3)
    dust(img, t, 28, .6)
    # top-left overline pill
    put_text(img, 110, 82, overline, F_EN, 22, accent_main, 1, spacing=3, glow=accent_main, glow_r=8)
    d.rounded_rectangle((W - 330, 76, W - 96, 118), radius=21, fill=(8, 12, 26, 190), outline=accent_main + (150,), width=1)
    put_text(img, W - 310, 86, 'GEngine 4.1 · 实机', F_BOLD, 20, (214, 228, 248), 1, shadow=False)
    # title block bottom-left
    a = ease_out(seg(t, t0 + .1, t0 + .8))
    ybase = 760
    put_text(img, 110, ybase + int((1 - a) * 22), title_block[0], F_BOLD, 72, WHITE, a, spacing=2, glow=accent_main, glow_r=24, glow_a=150)
    put_text(img, 113, ybase + 92, title_block[1], F_REG, 28, (214, 226, 246), ease_out(seg(t, t0 + .3, t0 + 1.0)))
    # current slide label
    la = ease_out(seg(t, cur[0] + .05, cur[0] + .45))
    d = ImageDraw.Draw(img, 'RGBA')
    d.rounded_rectangle((110, 706, 110 + text_w(cur[2], F_BOLD, 23) + 62, 748), radius=21, fill=accent_main + (44,), outline=accent_main + (210,), width=1)
    d.ellipse((126, 720, 138, 732), fill=accent_main + (255,))
    put_text(img, 150, 713, cur[2], F_BOLD, 23, (238, 244, 255), la, shadow=False)
    # chips row bottom
    cx = 112; cy = 914
    for i, (c, col) in enumerate(chips):
        ac = ease_out(seg(t, t0 + 1.0 + i * .18, t0 + 1.7 + i * .18))
        if ac <= 0: continue
        tw_, hh = chip(img, d, cx, cy, c, col, 21, ac, padding=16)
        cx += tw_ + 10
        if cx > W - 240:
            break
    put_text(img, W - 110, H - 48, tag, F_REG, 18, DIM, 1, align='right')
    return apply_vignette(img)

def scene_pixel(t):
    t0, t1 = 91.0, 104.5
    slides = [
        (91.0, 'assets/shots/pixelrogue-title.jpg', '主菜单 · 三职业选择', 0),
        (94.3, 'assets/shots/pixelrogue-combat.jpg', '地牢房间 · 像素动作战斗', 1),
        (97.8, 'assets/shots/pixelrogue-levelup.jpg', '秘宝三选一 · 构筑成长', 2),
        (101.1, 'assets/shots/pixelrogue-victory.jpg', '通关结算 · 完整流程', 3),
    ]
    return _slides_scene(t, ('《晶石地牢》PixelRogue', '一款用 GEngine 完整制作的 2D 像素肉鸽'), '2D PIXEL ROGUE  ·  MADE WITH GENGINE',
                          slides, GOLD, PINK, [('主菜单', GOLD), ('三职业', CYAN), ('房间战斗', PINK), ('秘宝三选一', VIOLET), ('暂停 / 结算', GREEN), ('手动操作 · 无自动演示', GOLD)],
                          'PixelRogue · 1440×810 实机画面', t0, t1, scan=True)

def scene_aether(t):
    t0, t1 = 104.5, 120.5
    slides = [
        (104.5, 'assets/shots/aether-playing.jpg', '竞技场 · 波次生存战斗', 0),
        (110.4, 'assets/shots/aether-boss.jpg', '棱镜巨像 · BOSS 战', 1),
        (116.1, 'assets/shots/aether-upgrade.jpg', '波次补给 · 四选一强化', 2),
    ]
    return _slides_scene(t, ('《晶核突围》AetherBreach', '3D 第一人称生存射击 · 一键导出即可玩'), '3D SURVIVAL SHOOTER  ·  OPENGL RUNTIME',
                          slides, CYAN, VIOLET, [('波次生存', CYAN), ('棱镜巨像 BOSS', PINK), ('战场补给', GOLD), ('全 3D 场景', VIOLET), ('OpenGL 导出', GREEN), ('独立可执行', CYAN)],
                          'AetherBreach · 1440×810 实机画面', t0, t1, hud=True)

# ============================================================
# AI / MCP / CLI
# ============================================================
CODE_LINES = [
    ('-- player_controller.lua', 'comment'),
    ('local player = Scene.find("Player")', 'code'),
    ('local speed = 280', 'code'),
    ('', 'code'),
    ('function update(dt)', 'code'),
    ('    local move = Input.axis("WASD")', 'code'),
    ('    player.position = player.position + move * speed * dt', 'code'),
    ('    if Input.pressed("Space") then', 'code'),
    ('        player:jump()', 'code'),
    ('    end', 'code'),
    ('end', 'code'),
]

def draw_code_line(base, d, x, y, line, fpath, size):
    # simplistic syntax highlight token by token
    import re
    keywords = {'local', 'function', 'if', 'then', 'end', 'return', 'and', 'or', 'not', 'true', 'false'}
    tokens = re.split(r'("(?:[^"\\]|\\.)*"|\b\w+\b|\s+|--.*|[^\s\w])', line)
    cx = x
    for tok in tokens:
        if not tok: continue
        if tok.startswith('--'):
            col = (104, 124, 156)
        elif tok.startswith('"'):
            col = (255, 209, 102)
        elif tok in keywords:
            col = (192, 158, 255)
        elif tok.isdigit():
            col = (255, 150, 120)
        elif tok.startswith('Input') or tok.startswith('Scene') or tok.startswith('player'):
            col = (120, 226, 238)
        else:
            col = (216, 226, 246)
        d.text((cx, y), tok, font=font(fpath, size), fill=col)
        cx += d.textlength(tok, font=font(fpath, size))

def scene_ai(t):
    t0 = 125.0; lt = t - t0
    img = fresh_bg()
    light_blob(img, VIOLET, W * .82, H * .28, 660, .22, 2.1)
    light_blob(img, CYAN, W * .16, H * .76, 560, .16, 2.2)
    d = ImageDraw.Draw(img, 'RGBA')
    grid_lines(d, t, color=(112, 130, 205), step=96, alpha=18, dx=t * 10)
    dust(img, t, 30, .65)
    scene_title_block(img, 'INLINE AI  ·  MCP NATIVE  ·  CTRL + K', '把 AI 放在离代码最近的地方', '行内代码助手 Ctrl+K · MCP 实时对话与状态 · 通用 STDIO / HTTP 客户端', VIOLET, t, t0)
    # --- code editor ---
    ex, ey, ew, eh = 110, 300, 1040, 650
    paste_rgba(img, glass(ew, eh, 24, (8, 11, 24, 236), accent=VIOLET), ex - 24, ey - 24, 1)
    d = ImageDraw.Draw(img, 'RGBA')
    d.rounded_rectangle((ex, ey, ex + ew, ey + 50), radius=16, fill=(12, 16, 32, 255))
    for i, c in enumerate([(255, 96, 108), (255, 190, 70), (90, 220, 150)]):
        d.ellipse((ex + 20 + i * 24, ey + 18, ex + 34 + i * 24, ey + 32), fill=c + (255,))
    put_text(img, ex + 108, ey + 12, 'player_controller.lua  —  GEngine Code', F_MONO, 20, (200, 214, 240), 1, shadow=False)
    put_text(img, ex + ew - 120, ey + 12, 'Lua 5.4', F_MONO, 18, CYAN, 1, shadow=False)
    # line numbers + code
    d = ImageDraw.Draw(img, 'RGBA')
    code_x = ex + 84; code_y = ey + 80
    line_h = 42
    fx = font(F_MONO, 25)
    for i, (line, _) in enumerate(CODE_LINES):
        y_ = code_y + i * line_h
        a = ease_out(seg(lt, .35 + i * .26, .8 + i * .26))
        put_text(img, ex + 24, y_ + 1, '%2d' % (i + 1), F_MONO, 20, (80, 96, 132), a, shadow=False)
        if i == 6:
            d.rounded_rectangle((ex + 60, y_ - 8, ex + ew - 20, y_ + 34), radius=8, fill=CYAN + (int(30 * a),), outline=CYAN + (int(80 * a),), width=1)
        draw_code_line(img, d, code_x, y_, line, F_MONO, 25)
    # cursor at line 7 end
    if lt > 4.6:
        blink = .5 + .5 * math.sin(lt * 8)
        d.rectangle((code_x + 548, code_y + 6 * line_h - 4, code_x + 552, code_y + 6 * line_h + 28), fill=CYAN + (int(240 * blink),))
    # Ctrl+K inline input
    ia = ease_out(seg(lt, 4.9, 5.5))
    if ia > 0:
        ix, iy, iw, ih = ex + 170, code_y + 6 * line_h - 86 + int((1 - ia) * 18), 760, 112
        d.rounded_rectangle((ix - 2, iy - 2, ix + iw + 2, iy + ih + 2), radius=20, fill=(255, 255, 255, 5), outline=VIOLET + (int(220 * ia),), width=2)
        d.rounded_rectangle((ix, iy, ix + iw, iy + ih), radius=18, fill=(16, 20, 44, int(246 * ia)), outline=CYAN + (int(140 * ia),), width=1)
        put_text(img, ix + 22, iy + 14, 'AI 助手  ·  Ctrl+K', F_BOLD, 19, VIOLET, ia, shadow=False)
        query = '把这段移动逻辑改成冲刺，冷却 1.5 秒'
        typed = query[:min(len(query), max(0, int((lt - 5.05) * 6.6)))]
        if typed:
            put_text(img, ix + 24, iy + 54, typed, F_BOLD, 27, (235, 242, 255), ia, shadow=False)
        if lt > 7.3:
            d.rounded_rectangle((ix + iw - 140, iy + 52, ix + iw - 20, iy + 88), radius=18, fill=VIOLET + (210,), outline=(255, 255, 255, 120), width=1)
            put_text(img, ix + iw - 124, iy + 58, '生成', F_BOLD, 19, WHITE, seg(lt, 7.3, 7.5))
    # result proposal card
    ra = ease_out(seg(lt, 8.0, 8.6))
    if ra > 0:
        rx, ry, rw, rh = ex + 110, code_y + 7 * line_h + 30 + int((1 - ra) * 20), 890, 164
        d.rounded_rectangle((rx, ry, rx + rw, ry + rh), radius=18, fill=(9, 26, 24, int(240 * ra)), outline=GREEN + (int(210 * ra),), width=2)
        d.rounded_rectangle((rx + 16, ry + 14, rx + 150, ry + 44), radius=15, fill=GREEN + (int(50 * ra),), outline=GREEN + (int(180 * ra),), width=1)
        put_text(img, rx + 28, ry + 19, 'AI 提案', F_BOLD, 18, GREEN, ra, shadow=False)
        put_text(img, rx + rw - 246, ry + 19, '已应用 · Ctrl+Z 可撤销', F_REG, 18, (190, 232, 214), ra, shadow=False)
        put_text(img, rx + 22, ry + 58, '+ local dash, dash_cd = false, 0', F_MONO, 22, (150, 245, 208), ra, shadow=False)
        put_text(img, rx + 22, ry + 90, '+ if Input.pressed("Shift") and dash_cd <= 0 then', F_MONO, 22, (150, 245, 208), ra, shadow=False)
        put_text(img, rx + 22, ry + 122, '+     dash, dash_cd = true, 1.5  -- dash cooldown 1.5s', F_MONO, 22, (150, 245, 208), ra, shadow=False)
    # --- MCP panel ---
    mx, my, mw, mh = 1190, 300, 620, 650
    paste_rgba(img, glass(mw, mh, 24, (8, 11, 24, 236), accent=GREEN), mx - 24, my - 24, 1)
    d = ImageDraw.Draw(img, 'RGBA')
    put_text(img, mx + 22, my + 14, 'MCP 连接状态', F_BOLD, 23, WHITE, 1)
    d.ellipse((mx + mw - 142, my + 25, mx + mw - 128, my + 39), fill=GREEN + (255,))
    put_text(img, mx + mw - 120, my + 18, '已连接', F_BOLD, 19, GREEN, 1, shadow=False)
    # status rows
    rows = [('传输模式', 'STDIO  ·  通用'), ('已注册工具', '21 个'), ('活跃工程', 'PixelRogue'), ('客户端', '豆包工作 / Claude / Cursor'), ('进程 PID', '4821')]
    for i, (k, v) in enumerate(rows):
        y_ = my + 64 + i * 34
        put_text(img, mx + 24, y_, k, F_REG, 19, DIM, 1, shadow=False)
        put_text(img, mx + 154, y_, v, F_REG, 19, (214, 228, 248), 1, shadow=False)
        d.line((mx + 22, y_ + 29, mx + mw - 22, y_ + 29), fill=(255, 255, 255, 14), width=1)
    d.line((mx + 22, my + 246, mx + mw - 22, my + 246), fill=(255, 255, 255, 30), width=1)
    put_text(img, mx + 22, my + 258, '实时对话 REALTIME', F_BOLD, 18, SOFT, 1, shadow=False)
    chats = [
        (1.8, 'ai', '读取 scene.json，检查玩家节点'),
        (3.6, 'ok', 'scene.read → 完成 · 12 ms'),
        (5.2, 'ai', '生成升级三选一界面'),
        (7.1, 'ok', '写入 ui/levelup.lua · 42 行'),
        (8.8, 'ai', '运行测试并导出 PixelRogue'),
        (10.2, 'ok', '测试通过 · 导出成功'),
    ]
    cy = my + 296
    for tc, kind, txt in chats:
        a = ease_out(seg(lt, tc, tc + .45))
        if a <= 0: continue
        bh = 46
        if kind == 'ai':
            d.rounded_rectangle((mx + 22, cy, mx + mw - 76, cy + bh), radius=14, fill=(38, 34, 84, int(225 * a)), outline=VIOLET + (int(140 * a),), width=1)
            d.ellipse((mx + 38, cy + 18, mx + 48, cy + 28), fill=(194, 172, 255, int(255 * a)))
            put_text(img, mx + 56, cy + 11, 'AI', F_BOLD, 17, (194, 172, 255), a, shadow=False)
            put_text(img, mx + 96, cy + 10, txt, F_REG, 19, (232, 238, 252), a, shadow=False)
        else:
            d.rounded_rectangle((mx + 86, cy, mx + mw - 22, cy + bh), radius=14, fill=(12, 48, 40, int(220 * a)), outline=GREEN + (int(135 * a),), width=1)
            d.ellipse((mx + 100, cy + 19, mx + 108, cy + 27), fill=GREEN + (int(255 * a),))
            put_text(img, mx + 118, cy + 11, '工具', F_BOLD, 17, GREEN, a, shadow=False)
            put_text(img, mx + 176, cy + 10, txt, F_REG, 19, (206, 240, 226), a, shadow=False)
        cy += bh + 8
    put_text(img, mx + 22, my + mh - 34, '通用接入：Claude · Cursor · Trae · Qoder · 豆包', F_REG, 18, DIM, 1, shadow=False)
    tagline(img, 'AI 不只是聊天窗口，而是编辑器里随时可用的创作伙伴。', VIOLET, 978)
    return img

def scene_cli(t):
    t0 = 137.0; lt = t - t0
    img = fresh_bg()
    light_blob(img, CYAN, W * .18, H * .28, 620, .18, 2.2)
    light_blob(img, VIOLET, W * .84, H * .74, 640, .2, 2.1)
    d = ImageDraw.Draw(img, 'RGBA')
    grid_lines(d, t, color=(100, 135, 190), step=96, alpha=18, dx=t * 10)
    dust(img, t, 28, .6)
    scene_title_block(img, 'GENGINE-CLI  ·  THREAD TRACE  ·  AUTOMATION', 'GEngine-CLI 与线程追踪', '命令行创建 · 运行 · 测试 · 导出 · 追踪 — 自动化与 AI 的统一入口', CYAN, t, t0)
    # terminal
    ex, ey, ew, eh = 110, 300, 1000, 650
    paste_rgba(img, glass(ew, eh, 24, (4, 7, 15, 244), accent=CYAN), ex - 24, ey - 24, 1)
    d = ImageDraw.Draw(img, 'RGBA')
    d.rounded_rectangle((ex, ey, ex + ew, ey + 48), radius=16, fill=(10, 14, 28, 255))
    for i, c in enumerate([(255, 96, 108), (255, 190, 70), (90, 220, 150)]):
        d.ellipse((ex + 20 + i * 24, ey + 17, ex + 34 + i * 24, ey + 31), fill=c + (255,))
    put_text(img, ex + 104, ey + 11, 'GEngine-CLI  —  v4.1.0', F_MONO, 20, (200, 214, 240), 1, shadow=False)
    put_text(img, ex + ew - 150, ey + 11, 'PowerShell', F_MONO, 18, DIM, 1, shadow=False)
    events = [
        (0.35, 'cmd', '> GEngine-CLI doctor'),
        (1.55, 'ok', 'GEEditor / GERuntime / GEngine-CLI  v4.1.0'),
        (1.95, 'ok', 'OpenGL 3.3 + Vulkan 1.0 回退链可用'),
        (2.35, 'ok', 'Lua 5.4 · Python embedded · MCP stdio/http'),
        (3.05, 'cmd', '> GEngine-CLI mcp install --client all --stdio'),
        (4.35, 'ok', 'Claude / Cursor / Windsurf / Trae / Qoder / 豆包'),
        (5.05, 'cmd', '> GEngine-CLI trace --frames 600 --out logs/trace.json'),
        (6.45, 'ok', '6 threads · 2,431 events · 37 source lines mapped'),
        (7.1, 'cmd', '> GEngine-CLI export PixelRogue --verify'),
        (8.55, 'ok', 'exported: dist/PixelRogue/PixelRogue.exe'),
        (9.0, 'ok', 'runtime smoke test passed · 0 errors'),
    ]
    y_ = ey + 72; line_h = 41
    for i, (tc, kind, txt) in enumerate(events):
        if lt < tc: break
        if kind == 'cmd':
            typed = txt[:max(0, int((lt - tc) * 46) + 1)]
            col = (238, 244, 255) if lt - tc < .3 else CYAN
            put_text(img, ex + 28, y_, typed, F_MONOB, 23, col, 1, shadow=False)
        else:
            a = seg(lt, tc, tc + .25)
            d = ImageDraw.Draw(img, 'RGBA')
            d.ellipse((ex + 34, y_ + 12, ex + 46, y_ + 24), fill=GREEN + (int(255 * a),))
            put_text(img, ex + 58, y_ - 1, txt, F_REG, 21, (140, 232, 200), a, shadow=False)
        y_ += line_h
    if lt > 9.8:
        blink = .5 + .5 * math.sin(lt * 8)
        put_text(img, ex + 28, y_, '> ', F_MONOB, 23, CYAN, blink, shadow=False)
        d.rectangle((ex + 50, y_ + 2, ex + 63, y_ + 27), fill=CYAN + (int(230 * blink),))
    # profiler panel
    px, py, pw, ph = 1150, 300, 660, 650
    paste_rgba(img, glass(pw, ph, 24, (8, 11, 24, 236), accent=PINK), px - 24, py - 24, 1)
    d = ImageDraw.Draw(img, 'RGBA')
    put_text(img, px + 22, py + 14, '线程追踪 TRACE · Frame 0428', F_BOLD, 22, WHITE, 1)
    put_text(img, px + pw - 150, py + 16, '16.6 ms budget', F_MONO, 16, DIM, 1)
    lanes = [('Main', CYAN), ('Render', VIOLET), ('Worker', GREEN), ('Physics', GOLD), ('Audio', PINK), ('Async', BLUE)]
    lx0, lx1 = px + 110, px + pw - 26
    sweep = (lt * .18) % 1.0
    for li, (nm, col) in enumerate(lanes):
        y_ = py + 70 + li * 50
        put_text(img, px + 20, y_ + 8, nm, F_MONO, 18, (200, 214, 240), 1, shadow=False)
        d.rounded_rectangle((lx0, y_, lx1, y_ + 32), radius=7, fill=(255, 255, 255, 10))
        # bars deterministic
        import random as _r
        rg = _r.Random(500 + li)
        x_ = lx0 + 4
        for bi in range(7):
            w_ = rg.randint(26, 84)
            if x_ + w_ > lx1 - 4: break
            hot = abs((x_ + w_ / 2 - lx0) / (lx1 - lx0) - sweep) < .12
            d.rounded_rectangle((x_, y_ + 5, x_ + w_, y_ + 27), radius=5, fill=col + (225 if hot else 150,))
            x_ += w_ + rg.randint(4, 16)
    # sweep line
    swx = lerp(lx0, lx1, sweep)
    d.line((swx, py + 62, swx, py + 370), fill=(255, 255, 255, 200), width=2)
    # flame graph rows
    d.line((px + 20, py + 392, px + pw - 20, py + 392), fill=(255, 255, 255, 26), width=1)
    put_text(img, px + 22, py + 404, '热点调用栈 HOT CALL STACK', F_BOLD, 18, SOFT, 1, shadow=False)
    flames = [(0, 0, 1.0, 'Frame::run 16.2 ms', VIOLET), (1, .04, .52, 'Renderer::submit 8.6 ms', CYAN),
              (1, .58, .34, 'Physics::step 5.5 ms', GOLD), (2, .06, .26, 'glDrawElements', GREEN),
              (2, .34, .18, 'cull / sort', BLUE), (2, .60, .14, 'broadphase', PINK)]
    fy = py + 432
    for (depth, xfrac, wfrac, label, col) in flames:
        x_ = px + 22 + xfrac * (pw - 44)
        w_ = max(60, wfrac * (pw - 44))
        y_ = fy + depth * 47
        d.rounded_rectangle((x_, y_, x_ + w_, y_ + 36), radius=8, fill=col + (58 if depth else 78,), outline=col + (180,), width=1)
        put_text(img, x_ + 10, y_ + 6, label, F_MONO, 17, (232, 240, 255), 1, shadow=False)
    # source mapping
    d.line((px + 20, py + 570, px + pw - 20, py + 570), fill=(255, 255, 255, 26), width=1)
    put_text(img, px + 22, py + 578, '源码行映射 SOURCE MAP', F_BOLD, 17, SOFT, 1, shadow=False)
    put_text(img, px + 22, py + 604, 'game.lua:142 updatePlayer()   0.34 ms', F_MONO, 16, (150, 240, 214), 1, shadow=False)
    put_text(img, px + 22, py + 626, 'Renderer.cpp:1182 flush()   1.20 ms', F_MONO, 16, (170, 196, 255), 1, shadow=False)
    put_text(img, px + pw - 158, py + 604, 'Chrome Trace', F_MONO, 16, GOLD, 1, shadow=False)
    # top command summary badge?
    tagline(img, '每一毫秒，都清清楚楚。', PINK, 978)
    return img

# ============================================================
# FINALE
# ============================================================
@lru_cache(maxsize=4)
def blurred_hero():
    im = load_img('assets/img/hero-core.jpg').resize((W, H), Image.LANCZOS)
    return im.filter(ImageFilter.GaussianBlur(5))

def scene_finale_two(t):
    t0 = 153.2; lt = t - t0
    img = zoom_bg('assets/img/two-worlds.jpg', t, 153.2, 167.0, 1.13, 1.03, .5, .5, .5, .5)
    img.paste(Image.new('RGB', (W, H), (3, 5, 14)), (0, 0), Image.new('L', (W, H), 112))
    dust(img, t, 40, .8)
    a0 = ease_out(seg(lt, .1, .8))
    put_text(img, W // 2, 168, 'VEE STUDIO  ·  GENGINE 4.0', F_BOLD, 24, CYAN, a0, align='center', spacing=4, glow=CYAN, glow_r=10)
    put_text(img, W // 2, 224 + int((1 - a0) * 20), '一个引擎，两个世界。', F_BOLD, 82, WHITE, ease_out(seg(lt, .2, 1.0)), align='center', spacing=3, glow=VIOLET, glow_r=26, glow_a=130)
    put_text(img, W // 2, 344, '从像素到三维，从第一行代码到第一个世界。', F_REG, 31, (212, 224, 246), ease_out(seg(lt, .5, 1.3)), align='center', spacing=1)
    # floating game panels
    p1 = make_panel('assets/shots/pixelrogue-combat.jpg', 480, 270, 18, GOLD, 24, 20, 180)
    a1 = ease_out(seg(lt, .8, 1.7))
    paste_rgba(img, p1, 90 + int((1 - a1) * -90), 470 + math.sin(t * .8) * 8, a1)
    p2 = make_panel('assets/shots/aether-boss.jpg', 480, 270, 18, CYAN, 24, 20, 180)
    a2 = ease_out(seg(lt, 1.0, 1.9))
    paste_rgba(img, p2, 1350 + int((1 - a2) * 90), 470 + math.cos(t * .9) * 8, a2)
    d = ImageDraw.Draw(img, 'RGBA')
    put_text(img, 114, 764, '2D · 《晶石地牢》', F_BOLD, 26, GOLD, a1, shadow=True)
    put_text(img, 1374, 764, '3D · 《晶核突围》', F_BOLD, 26, CYAN, a2, shadow=True)
    # stats row
    a3 = ease_out(seg(lt, 1.8, 2.6))
    stats = [('175+', '自动化测试'), ('6', '线程追踪'), ('2', '完整示例游戏'), ('1', '轻量引擎')]
    total_w = 920; sx0 = (W - total_w) // 2
    for i, (n, lab) in enumerate(stats):
        sx = sx0 + i * (total_w // 4) + 115
        put_text(img, sx, 896, n, F_EN, 44, WHITE, a3, align='center', grad=None, glow=CYAN, glow_r=12, glow_a=90)
        put_text(img, sx, 952, lab, F_REG, 22, SOFT, a3, align='center')
    return apply_vignette(img)

def scene_finale_logo(t):
    t0 = 167.0; lt = t - t0
    img = cover(blurred_hero(), 1.04 + .07 * clamp(lt / 13), .5, .5)
    # dark overlay + center light
    img.paste(Image.new('RGB', (W, H), (3, 5, 13)), (0, 0), Image.new('L', (W, H), 128))
    light_blob(img, CYAN, W // 2, H * .42, 720, .22 + .04 * math.sin(lt * 1.4), 2.0)
    dust(img, t, 46, .7)
    # overline
    a0 = ease_out(seg(lt, .15, .9))
    put_text(img, W // 2, 226, 'VEE STUDIO  ·  2026  ·  OFFICIAL RELEASE', F_EN, 24, CYAN, a0, align='center', spacing=4, glow=CYAN, glow_r=10)
    # giant logo
    a1 = ease_out(seg(lt, .3, 1.2))
    title_spr = text_sprite('GEngine 4.1', F_EN, 184, WHITE, glow=CYAN, glow_r=36, glow_a=190, grad=(CYAN, (190, 208, 255), VIOLET), align='center')
    tw_ = title_spr.width - title_spr.info['pad'] * 2
    paste_rgba(img, title_spr, (W - tw_) // 2, 300 + int((1 - a1) * 28), a1)
    # divider
    la = ease_out(seg(lt, .9, 1.7))
    d = ImageDraw.Draw(img, 'RGBA')
    lw = int(460 * la)
    d.rounded_rectangle((W // 2 - lw, 560, W // 2 + lw, 564), radius=2, fill=CYAN + (220,))
    fade_l = radial(CYAN, 80, 1.6); paste_rgba(img, fade_l, W // 2 - 80, 562 - 80, .35 * la)
    a2 = ease_out(seg(lt, 1.1, 1.9))
    put_text(img, W // 2, 606 + int((1 - a2) * 18), '创作，自由发生。', F_BOLD, 66, WHITE, a2, align='center', spacing=6, glow=CYAN, glow_r=20, glow_a=100)
    a3 = ease_out(seg(lt, 2.2, 3.0))
    put_text(img, W // 2, 704, '把想象，做成世界。', F_REG, 34, (210, 224, 246), a3, align='center', spacing=4)
    # bottom info
    a4 = ease_out(seg(lt, 3.0, 3.9))
    d = ImageDraw.Draw(img, 'RGBA')
    d.line((W // 2 - 310, 806, W // 2 + 310, 806), fill=(255, 255, 255, int(36 * a4)), width=1)
    put_text(img, W // 2, 836, 'Windows x64   ·   OpenGL / Vulkan   ·   Lua 5.4   ·   AI · MCP · CLI   ·   MIT Open Source', F_EN, 24, (196, 210, 238), a4, align='center', spacing=1)
    put_text(img, W // 2, 894, 'VeeStudio   ·   qiudidia@qq.com   ·   github.com/qiudidia0327/GEngine', F_MONO, 22, (140, 158, 196), a4, align='center')
    # closing caption
    a5 = ease_out(seg(lt, 4.3, 5.2))
    put_text(img, W // 2, 972, 'GEngine 4.1  ·  现已开放下载', F_BOLD, 24, CYAN, a5, align='center', spacing=3, glow=CYAN, glow_r=10)
    return apply_vignette(img)

SCENES = []

# boundaries for smooth crossfades
CUTS = [8.0, 24.0, 27.5, 52.0, 54.8, 61.2, 67.0, 73.0, 79.0, 85.5, 88.0, 91.0, 104.5, 122.0, 125.0, 137.0, 150.0, 153.2, 167.0]

def _dispatch_raw(t):
    if t < 8.0: return scene_awake(t)
    if t < 24.0: return scene_hero(t)
    if t < 27.5: return chapter_card(t, 24.0, 3.5, '01', '自由创作', 'C R E A T E   F R E E L Y', CYAN, '一个窗口，装下你的全部想象。')
    if t < 52.0: return scene_studio(t)
    if t < 54.8: return chapter_card(t, 52.0, 2.8, '02', '完整创作工具链', 'T H E   C O M P L E T E   S T U D I O', VIOLET, '动画 · 音效 · 瓦片 · 光照 · 物理 · 导入。')
    if t < 61.2: return scene_anim(t)
    if t < 67.0: return scene_audio(t)
    if t < 73.0: return scene_tilemap(t)
    if t < 79.0: return scene_lighting(t)
    if t < 85.5: return scene_physics(t)
    if t < 88.0: return scene_recap(t)
    if t < 91.0: return chapter_card(t, 88.0, 3.0, '03', '从像素到 3D', 'F R O M   P I X E L S   T O   W O R L D S', GOLD, '一个引擎，两个世界。')
    if t < 104.5: return scene_pixel(t)
    if t < 122.0: return scene_aether(t)
    if t < 125.0: return chapter_card(t, 122.0, 3.0, '04', 'AI × MCP × CLI', 'C R E A T E   A T   T H O U G H T   S P E E D', CYAN, '把 AI 放在离代码最近的地方。')
    if t < 137.0: return scene_ai(t)
    if t < 150.0: return scene_cli(t)
    if t < 153.2: return chapter_card(t, 150.0, 3.2, '05', '世界，由你开始', 'Y O U R   W O R L D   S T A R T S   N O W', GOLD, '一个引擎，两个世界。')
    if t < 167.0: return scene_finale_two(t)
    return scene_finale_logo(t)

def dispatch(t):
    # smooth crossfades at scene boundaries
    half = 0.32
    for c in CUTS:
        if abs(t - c) < half:
            k = smooth((t - (c - half)) / (2 * half))
            a = apply_vignette(_dispatch_raw(c - half - 0.001))
            b = apply_vignette(_dispatch_raw(c + half + 0.001))
            return Image.blend(a, b, k)
    return apply_vignette(_dispatch_raw(t))

def final_frame(t):
    img = dispatch(t)
    # global fade in/out
    k = 1.0
    if t < 1.4: k = smooth(t / 1.4)
    if t > 178.4: k = 1 - smooth((t - 178.4) / 1.6)
    if k < 0.999:
        img = Image.blend(BLACK, img, clamp(k))
    return img

def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--preview', default='')
    ap.add_argument('--render', action='store_true')
    ap.add_argument('--start', type=float, default=0.0)
    ap.add_argument('--end', type=float, default=180.0)
    ap.add_argument('--out', default=os.path.join(PROMO, 'GEngine-4.0-trailer-raw.mp4'))
    args = ap.parse_args()
    os.makedirs(os.path.join(PROMO, 'previews'), exist_ok=True)
    if args.preview:
        for s in args.preview.split(','):
            t = float(s)
            t0 = time.time()
            img = final_frame(t)
            p = os.path.join(PROMO, 'previews', f'frame_{int(t*100):05d}.png')
            img.save(p)
            print(f'preview t={t:.2f}s -> {p} ({time.time()-t0:.2f}s)')
        return
    if args.render:
        import imageio_ffmpeg
        ff = imageio_ffmpeg.get_ffmpeg_exe()
        cmd = [ff, '-y', '-f', 'rawvideo', '-vcodec', 'rawvideo', '-s', f'{W}x{H}', '-pix_fmt', 'rgb24', '-r', str(FPS), '-i', '-',
               '-c:v', 'libx264', '-preset', 'medium', '-crf', '18', '-threads', '2', '-pix_fmt', 'yuv420p', '-movflags', '+faststart', args.out]
        proc = subprocess.Popen(cmd, stdin=subprocess.PIPE, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        start_f = int(args.start * FPS); end_f = int(args.end * FPS)
        t_begin = time.time()
        for fi in range(start_f, end_f):
            t = fi / FPS
            img = final_frame(t)
            proc.stdin.write(img.tobytes())
            if fi % 150 == 0:
                el = time.time() - t_begin
                print(f'frame {fi}/{end_f} t={t:.1f}s elapsed={el:.0f}s speed={(fi-start_f)/max(1,el):.1f}fps', flush=True)
        proc.stdin.close(); proc.wait()
        print('done', args.out, os.path.getsize(args.out) if os.path.exists(args.out) else 'MISSING')
    return

if __name__ == '__main__':
    main()