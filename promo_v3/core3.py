# -*- coding: utf-8 -*-
"""GEngine promo v2 - 'paper & ink' comic/zine style core helpers."""
import math
import random
from PIL import Image, ImageDraw, ImageFont, ImageFilter, ImageChops

W, H, FPS = 1920, 1080, 30

# ---------------- palette ----------------
PAPER = (246, 238, 222)
PAPER2 = (233, 222, 200)
INK = (26, 24, 30)
INK2 = (60, 56, 66)
WHITE = (255, 253, 248)
RED = (248, 72, 46)
ORANGE = (255, 138, 42)
YEL = (255, 198, 54)
BLUE = (46, 84, 240)
SKY = (96, 176, 255)
TEAL = (18, 176, 168)
GREEN = (52, 184, 104)
LIME = (150, 214, 60)
PINK = (252, 96, 158)
PURPLE = (124, 92, 236)
GREY = (150, 144, 132)

FONT_FILES = {
    'zh_b': ('C:/Windows/Fonts/msyhbd.ttc', 0),
    'zh': ('C:/Windows/Fonts/msyh.ttc', 0),
    'en_b': ('C:/Windows/Fonts/segoeuib.ttf', 0),
    'en': ('C:/Windows/Fonts/segoeui.ttf', 0),
    'imp': ('C:/Windows/Fonts/impact.ttf', 0),
    'mono': ('C:/Windows/Fonts/consola.ttf', 0),
    'mono_b': ('C:/Windows/Fonts/consolab.ttf', 0),
    'num': ('C:/Windows/Fonts/bahnschrift.ttf', 0),
    'round': ('C:/Windows/Fonts/SIMYOU.TTF', 0),      # 幼圆 - cute rounded
    'brush': ('C:/Windows/Fonts/STXINGKA.TTF', 0),    # 行楷 - brush script
    'kai': ('C:/Windows/Fonts/STKAITI.TTF', 0),       # 楷体
    'script': ('C:/Windows/Fonts/segoesc.ttf', 0),
}
_fc = {}


def F(key, size):
    k = (key, int(size))
    f = _fc.get(k)
    if f is None:
        path, idx = FONT_FILES[key]
        f = ImageFont.truetype(path, int(size), index=idx)
        _fc[k] = f
    return f


# ---------------- easing ----------------
def clamp(x, a=0.0, b=1.0):
    return a if x < a else b if x > b else x


def phase(t, t0, d):
    if d <= 0:
        return 1.0 if t >= t0 else 0.0
    return clamp((t - t0) / d)


def lerp(a, b, t):
    return a + (b - a) * t


def smooth(t):
    t = clamp(t)
    return t * t * (3 - 2 * t)


def ease_out(t):
    t = clamp(t)
    return 1 - (1 - t) ** 3


def ease_out_quint(t):
    return 1 - (1 - clamp(t)) ** 5


def ease_in(t):
    return clamp(t) ** 2.2


def ease_io(t):
    t = clamp(t)
    return 4 * t * t * t if t < 0.5 else 1 - (-2 * t + 2) ** 3 / 2


def ease_back(t, s=1.9):
    t = clamp(t) - 1.0
    return 1 + (s + 1) * t ** 3 + s * t ** 2


def ease_elastic(t):
    t = clamp(t)
    if t <= 0:
        return 0.0
    if t >= 1:
        return 1.0
    return 1 - 2 ** (-9 * t) * math.cos(t * 22)


def bell(t, t0, w, g=1.6):
    """0..1..0 bump centered t0 with width w"""
    u = abs(t - t0) / w
    if u >= 1:
        return 0.0
    return (1 - u * u) ** g


def pulse(t, per, ph=0.5):
    return 0.5 + 0.5 * math.sin((t / per) * math.tau + ph)


def mixc(c1, c2, t):
    t = clamp(t)
    return (int(c1[0] + (c2[0] - c1[0]) * t), int(c1[1] + (c2[1] - c1[1]) * t), int(c1[2] + (c2[2] - c1[2]) * t))


def with_a(c, a):
    return (c[0], c[1], c[2], int(clamp(a) * 255))


# ---------------- canvas ----------------
class Frame:
    __slots__ = ('img', 'd')

    def __init__(self, img=None):
        self.img = img if img is not None else Image.new('RGB', (W, H), PAPER)
        self.d = ImageDraw.Draw(self.img, 'RGBA')


def poly_rot(cx, cy, pts, ang):
    ca, sa = math.cos(ang), math.sin(ang)
    return [(cx + x * ca - y * sa, cy + x * sa + y * ca) for x, y in pts]


def rrect(fr, box, r, fill=None, outline=None, w=0):
    fr.d.rounded_rectangle(box, radius=r, fill=fill, outline=outline, width=w)


def line(fr, pts, col, w, alpha=1.0):
    fr.d.line(pts, fill=with_a(col, alpha), width=int(w), joint='curve')


def circle(fr, cx, cy, r, fill=None, outline=None, w=0):
    fr.d.ellipse([cx - r, cy - r, cx + r, cy + r], fill=fill, outline=outline, width=int(w))


def ring(fr, cx, cy, r, col, w, alpha=1.0):
    fr.d.ellipse([cx - r, cy - r, cx + r, cy + r], outline=with_a(col, alpha), width=int(w))


# ---------------- paper background ----------------
_bgs = {}


def paper_bg(tint=0, grid=True):
    key = (tint, grid)
    im = _bgs.get(key)
    if im is not None:
        return im
    r, g, b = PAPER
    im = Image.new('RGB', (W, H), (r - tint, g - tint, b - tint))
    d = ImageDraw.Draw(im, 'RGBA')
    if grid:
        for y in range(60, H, 60):
            for x in range(60, W, 60):
                d.ellipse([x - 2, y - 2, x + 2, y + 2], fill=(26, 24, 30, 26))
    # subtle paper fibre vignette: lighter center, darker corners via 2 rects
    d.rectangle([0, 0, W, 16], fill=(0, 0, 0, 10))
    d.rectangle([0, H - 16, W, H], fill=(0, 0, 0, 10))
    _bgs[key] = im
    return im


def halftone_patch(w, h, col, spacing=14, r_max=5.0, grad='right', alpha=255):
    """cached RGBA halftone dot block. grad: 'right' dots grow to right, 'down', 'radial-in'"""
    key = ('ht', w, h, col, spacing, r_max, grad)
    im = _hts.get(key)
    if im is not None:
        return im
    im = Image.new('RGBA', (w, h), (0, 0, 0, 0))
    d = ImageDraw.Draw(im)
    rows = range(0, h + spacing, spacing)
    cols = range(0, w + spacing, spacing)
    for j, y in enumerate(rows):
        for i, x in enumerate(cols):
            xx = x + (spacing // 2 if j % 2 else 0)
            if grad == 'right':
                u = xx / max(1, w - 1)
            elif grad == 'down':
                u = y / max(1, h - 1)
            elif grad == 'radial-in':
                u = 1 - min(1.0, math.hypot(xx - w / 2, y - h / 2) / (min(w, h) * 0.62))
            else:
                u = 1.0
            r = r_max * u
            if r > 0.4:
                d.ellipse([xx - r, y - r, xx + r, y + r], fill=(col[0], col[1], col[2], alpha))
    _hts[key] = im
    return im


_hts = {}


def halftone(fr, box, col, spacing=14, r_max=5.0, grad='right', alpha=255):
    x0, y0, x1, y1 = [int(v) for v in box]
    w, h = x1 - x0, y1 - y0
    if w <= 0 or h <= 0:
        return
    im = halftone_patch(w, h, col, spacing, r_max, grad, alpha)
    if alpha < 255:
        a = im.split()[3].point(lambda v: int(v * alpha / 255))
        im = im.copy()
        im.putalpha(a)
    fr.img.paste(im, (x0, y0), im)


# ---------------- comic primitives ----------------
def rot_corners(cx, cy, w, h, ang):
    ca, sa = math.cos(ang), math.sin(ang)
    pts = []
    for dx, dy in ((-w / 2, -h / 2), (w / 2, -h / 2), (w / 2, h / 2), (-w / 2, h / 2)):
        pts.append((cx + dx * ca - dy * sa, cy + dx * sa + dy * ca))
    return pts


def quads(d, A, B, col, alpha=255, mode='quad'):
    """draw mapped sprite from quad A (dest) to quad B (src) via 2 triangles -> use PIL MESH or simple 4-quad transform"""
    # mesh transform for affine-ish quad mapping
    c = ((col[0], col[1], col[2], 255),) * 4 if len(col) == 3 else (col,) * 4
    d.polygon(B, fill=col)
    # PIL ImageDraw supports quad via polygon; real warp is done with Image.transform(MESH)


def mesh_draw(img, sprite, dst_quad, alpha=None):
    """Perspective-ish warp sprite (RGBA) onto img with destination quad [(x,y)*4] tl,tr,br,bl."""
    sw, sh = sprite.size
    # PIL MESH: QUAD transform maps destination rect of size (w,h) 'quad' onto a quadrilateral formed by src quad.
    # We want destination quad shape -> easier: use transform on full-size canvas coordinates.
    xs = [p[0] for p in dst_quad]
    ys = [p[1] for p in dst_quad]
    x0, y0, x1, y1 = int(min(xs)), int(min(ys)), int(math.ceil(max(xs))), int(math.ceil(max(ys)))
    w, h = x1 - x0, y1 - y0
    if w <= 0 or h <= 0:
        return
    # building MESH: each tile in OUTPUT space maps to (quad, rect) in SOURCE space.
    # We'll instead render with PERSPECTIVE by building a MESH over output rect with source quad approximation:
    # output (0,0)->quad[0], (w,0)->quad[1], (w,h)->quad[2], (0,h)->quad[3]  (approximation via 4x4 grid)
    n = 4
    mesh = []
    def q_pt(u, v):
        # bilinear interpolation of dst quad
        top = (lerp(dst_quad[0][0], dst_quad[1][0], u) - x0, lerp(dst_quad[0][1], dst_quad[1][1], u) - y0)
        bot = (lerp(dst_quad[3][0], dst_quad[2][0], u) - x0, lerp(dst_quad[3][1], dst_quad[2][1], u) - y0)
        return (lerp(top[0], bot[0], v), lerp(top[1], bot[1], v))
    for j in range(n):
        for i in range(n):
            u0, u1 = i / n, (i + 1) / n
            v0, v1 = j / n, (j + 1) / n
            # destination bbox cell
            pts = [q_pt(u0, v0), q_pt(u1, v0), q_pt(u1, v1), q_pt(u0, v1)]
            bx0 = min(p[0] for p in pts)
            by0 = min(p[1] for p in pts)
            bx1 = max(p[0] for p in pts)
            by1 = max(p[1] for p in pts)
            bbox = (bx0, by0, bx1, by1)
            src = (u0 * sw, v0 * sh, u1 * sw, v1 * sh)
            mesh.append((bbox, src))
    warped = sprite.transform((w, h), Image.Transform.MESH, [(bbox, src) for bbox, src in mesh], Image.Resampling.BILINEAR)
    img.paste(warped, (x0, y0), warped)


def stamp(fr, cx, cy, w, h, ang=0.0, fill=YEL, r=None, sh=8, scale=1.0, alpha=1.0, content=None,
          pad=26, sh_col=INK, outline=INK, ow=5, sh_a=1.0, content_fn=None):
    """A rotated, outlined card with hard offset shadow. content_fn(pd, pw, ph, ox, oy) draws inside patch coords."""
    if scale <= 0.02 or alpha <= 0.01:
        return
    r = r if r is not None else min(w, h) * 0.16
    pw, ph = int(w + pad * 2 + sh), int(h + pad * 2 + sh)
    patch = Image.new('RGBA', (pw, ph), (0, 0, 0, 0))
    pd = ImageDraw.Draw(patch, 'RGBA')
    ox, oy = pad, pad
    if sh:
        pd.rounded_rectangle([ox + sh, oy + sh, ox + w + sh, oy + h + sh], radius=r, fill=with_a(sh_col, 0.9 * sh_a))
    pd.rounded_rectangle([ox, oy, ox + w, oy + h], radius=r, fill=with_a(fill, 0.97), outline=with_a(outline, 1.0), width=int(ow))
    if content_fn is not None:
        content_fn(pd, ox, oy, w, h)
    elif content is not None:
        # (text, font, color) or list of lines [(text, font, color, dy)]
        items = content if isinstance(content, list) else [content]
        n = len(items)
        for i, it in enumerate(items):
            txt, f, col = it[0], it[1], it[2]
            cyy = oy + h / 2 + (i - (n - 1) / 2) * (f.size * 1.25)
            pd.text((ox + w / 2, cyy), txt, font=f, fill=with_a(col, 1.0), anchor='mm')
    if abs(scale - 1.0) > 0.01:
        nw, nh = max(2, int(pw * scale)), max(2, int(ph * scale))
        patch = patch.resize((nw, nh), Image.Resampling.BILINEAR)
    if alpha < 0.995:
        a = patch.split()[3].point(lambda v: int(v * alpha))
        patch.putalpha(a)
    if abs(ang) > 0.002:
        patch = patch.rotate(math.degrees(ang), resample=Image.Resampling.BICUBIC, expand=True)
    fr.img.paste(patch, (int(cx - patch.width / 2), int(cy - patch.height / 2)), patch)


def starburst_pts(cx, cy, r1, r2, n=14, rot=0.0, jitter=0.0, seed=0):
    rnd = random.Random(seed)
    pts = []
    for i in range(n * 2):
        a = rot + i * math.pi / n
        r = (r1 if i % 2 == 0 else r2)
        if jitter:
            r *= 1 + rnd.uniform(-jitter, jitter)
        pts.append((cx + math.cos(a) * r, cy + math.sin(a) * r))
    return pts


def starburst(fr, cx, cy, r1, r2, col, rot=0.0, n=14, outline=INK, ow=6, shadow=8, alpha=1.0, jitter=0.08, seed=1):
    if alpha <= 0.01 or r1 <= 0:
        return
    pts = starburst_pts(cx, cy, r1, r2, n, rot, jitter, seed)
    if shadow:
        fr.d.polygon([(x + shadow, y + shadow) for x, y in pts], fill=with_a(INK, 0.85 * alpha))
    fr.d.polygon(pts, fill=with_a(col, alpha))
    if outline is not None:
        fr.d.line(pts + [pts[0]], fill=with_a(outline, alpha), width=int(ow), joint='curve')


def stroke_text(fr, xy, s, font, fill=WHITE, stroke=INK, sw=6, anchor='mm', alpha=1.0, shadow=None, sh=(5, 6)):
    x, y = xy
    if shadow is not None:
        fr.d.text((x + sh[0], y + sh[1]), s, font=font, fill=with_a(shadow, alpha), anchor=anchor,
                  stroke_width=sw, stroke_fill=with_a(shadow, alpha))
    fr.d.text((x, y), s, font=font, fill=with_a(fill, alpha), anchor=anchor, stroke_width=sw, stroke_fill=with_a(stroke, alpha))


def text(fr, xy, s, font, fill=INK, anchor='mm', alpha=1.0):
    if alpha <= 0.01:
        return
    fr.d.text(xy, s, font=font, fill=with_a(fill, alpha), anchor=anchor)


def text_w(font, s, tracking=0.0):
    return sum(font.getlength(c) for c in s) + tracking * max(0, len(s) - 1)


def glyph_patch(ch, font, fill, sw=0, stroke=INK, shadow=None, sh=(4, 5)):
    bb = font.getbbox(ch, stroke_width=sw)
    gw, gh = bb[2] - bb[0], bb[3] - bb[1]
    pad = 14
    pw, ph = max(2, gw + pad * 2 + (sh[0] if shadow else 0)), max(2, gh + pad * 2 + (sh[1] if shadow else 0))
    im = Image.new('RGBA', (pw, ph), (0, 0, 0, 0))
    d = ImageDraw.Draw(im)
    ox, oy = pad - bb[0], pad - bb[1]
    if shadow is not None:
        d.text((ox + sh[0], oy + sh[1]), ch, font=font, fill=with_a(shadow, 1), stroke_width=sw, stroke_fill=with_a(shadow, 1))
    d.text((ox, oy), ch, font=font, fill=with_a(fill, 1), stroke_width=sw, stroke_fill=with_a(stroke, 1) if sw else None)
    return im


def pop_text(fr, xy, s, font, fill=INK, tl=0.0, t0=0.0, per=0.045, dur=0.34, anchor='mm', sw=0, stroke=INK,
             shadow=None, sh=(4, 5), bounce=None, bounce_amp=5.0, rot=0.0, seed=0, alpha=1.0, track=0.0, wave_from=0.0):
    """per-char pop-in with overshoot; optional continuous wave bounce (px)."""
    if not s:
        return
    ws = [font.getlength(c) for c in s]
    tot = sum(ws) + track * (len(s) - 1)
    if anchor[0] == 'm':
        x = xy[0] - tot / 2
    elif anchor[0] == 'r':
        x = xy[0] - tot
    else:
        x = xy[0]
    rnd = random.Random(seed + 7)
    for i, c in enumerate(s):
        p = phase(tl, t0 + i * per, dur)
        jit = rnd.uniform(-0.05, 0.05)
        if p > 0 and c != ' ':
            e = ease_back(p, 2.1)
            a = smooth(p * 2.4) * alpha
            b = 0.0
            if bounce:
                b = math.sin((tl - wave_from) * bounce * math.tau - i * 0.55) * bounce_amp * smooth(p * 2.0)
            gp = glyph_patch(c, font, fill, sw, stroke, shadow, sh)
            sc = 0.55 + 0.45 * e
            if abs(sc - 1.0) > 0.02:
                gp = gp.resize((max(2, int(gp.width * sc)), max(2, int(gp.height * sc))), Image.Resampling.BILINEAR)
            ang = rot + jit * (1 - smooth(p)) + math.sin(i * 1.7 + seed) * 0.012
            if abs(ang) > 0.004:
                gp = gp.rotate(math.degrees(ang), resample=Image.Resampling.BICUBIC, expand=True)
            if a < 0.995:
                gp.putalpha(gp.split()[3].point(lambda v: int(v * a)))
            fr.img.paste(gp, (int(x + ws[i] / 2 - gp.width / 2), int(xy[1] + (1 - e) * 30 + b - gp.height / 2)), gp)
        x += ws[i] + track


def typing(fr, s, cx, y, font, tl, t0, cps=12.0, fill=INK, anchor='m', cursor_col=RED, cursor=True, sw=0, stroke=INK, alpha=1.0):
    """typewriter. returns number of visible chars. cursor blinks after finish."""
    n = int(clamp((tl - t0) * cps, 0, len(s)))
    if n <= 0 and not cursor:
        return 0
    vis = s[:n]
    tw = font.getlength(vis) if vis else 0
    if anchor == 'm':
        x = cx - font.getlength(s) / 2 if n > 0 else cx
        # keep start fixed at centered full-text left edge for stable typing
        x = cx - font.getlength(s) / 2
    else:
        x = cx
    if vis:
        fr.d.text((x, y), vis, font=font, fill=with_a(fill, alpha), anchor='lm', stroke_width=sw, stroke_fill=with_a(stroke, alpha))
    if cursor:
        done = n >= len(s)
        blink = (int((tl - t0) * 2.6) % 2 == 0)
        if not done or blink:
            cxx = x + tw + font.size * 0.12
            fr.d.rectangle([cxx, y - font.size * 0.5, cxx + font.size * 0.10, y + font.size * 0.5], fill=with_a(cursor_col, alpha))
    return n


# ---------------- doodles ----------------
def bez(p0, p1, p2, p3, n=28):
    pts = []
    for i in range(n + 1):
        t = i / n
        u = 1 - t
        pts.append((u * u * u * p0[0] + 3 * u * u * t * p1[0] + 3 * u * t * t * p2[0] + t * t * t * p3[0],
                    u * u * u * p0[1] + 3 * u * u * t * p1[1] + 3 * u * t * t * p2[1] + t * t * t * p3[1]))
    return pts


def bez_partial(pts, p):
    if p <= 0:
        return []
    if p >= 1:
        return pts
    f = p * (len(pts) - 1)
    i = int(f)
    r = f - i
    out = pts[:i + 1]
    if i + 1 < len(pts):
        out.append((lerp(pts[i][0], pts[i + 1][0], r), lerp(pts[i][1], pts[i + 1][1], r)))
    return out


def arrowhead(fr, tip, ang, size, col, alpha=1.0):
    """ang: direction of travel (radians)."""
    a1, a2 = ang + math.pi - 0.45, ang + math.pi + 0.45
    p1 = (tip[0] + math.cos(a1) * size, tip[1] + math.sin(a1) * size)
    p2 = (tip[0] + math.cos(a2) * size, tip[1] + math.sin(a2) * size)
    fr.d.polygon([tip, p1, p2], fill=with_a(col, alpha))


def doodle_arrow(fr, pts, col, w=7, p=1.0, head=22, outline=None, alpha=1.0, dash=None):
    """hand-drawn wobbly polyline arrow with round caps + arrowhead at progress end."""
    if p <= 0 or len(pts) < 2:
        return
    pp = bez_partial(pts, p)
    if len(pp) < 2:
        return
    if outline is not None:
        fr.d.line(pp, fill=with_a(outline, alpha), width=int(w + 6), joint='curve')
        for i in range(0, len(pp), 1):
            cx, cy = pp[i]
            fr.d.ellipse([cx - (w + 6) / 2, cy - (w + 6) / 2, cx + (w + 6) / 2, cy + (w + 6) / 2], fill=with_a(outline, alpha))
    fr.d.line(pp, fill=with_a(col, alpha), width=int(w), joint='curve')
    for q in (pp[0], pp[-1]):
        fr.d.ellipse([q[0] - w / 2, q[1] - w / 2, q[0] + w / 2, q[1] + w / 2], fill=with_a(col, alpha))
    if p > 0.8 and head:
        a = math.atan2(pp[-1][1] - pp[-4][1], pp[-1][0] - pp[-4][0])
        arrowhead(fr, pp[-1], a, head, col if outline is None else outline, alpha)
        if outline is not None:
            arrowhead(fr, pp[-1], a, head - 5, col, alpha)


def highlighter(fr, x0, x1, y, h, col=YEL, p=1.0, alpha=0.9, skew=14):
    """chunky marker swipe"""
    if p <= 0:
        return
    xe = lerp(x0, x1, ease_out(p))
    fr.d.polygon([(x0 + skew, y - h / 2), (xe + skew, y - h / 2), (xe, y + h / 2), (x0, y + h / 2)], fill=with_a(col, alpha))


def scribble_ring(fr, cx, cy, rx, ry, col, w=6, p=1.0, loops=1.6, seed=3, alpha=1.0, rot=0.0):
    """hand drawn ellipse scribble growing with p"""
    if p <= 0:
        return
    rnd = random.Random(seed)
    n = 64
    pts = []
    m = int(n * clamp(p))
    for i in range(m + 1):
        a = i / n * math.tau * loops + rot
        k = 1 + 0.05 * math.sin(a * 3 + seed) + rnd.uniform(-0.012, 0.012)
        pts.append((cx + math.cos(a) * rx * k, cy + math.sin(a) * ry * k))
    if len(pts) >= 2:
        fr.d.line(pts, fill=with_a(col, alpha), width=int(w), joint='curve')


def sparkle(fr, cx, cy, r, col=YEL, rot=0.0, alpha=1.0, outline=None):
    if r <= 0.5 or alpha <= 0.01:
        return
    pts = []
    for i in range(8):
        a = rot + i * math.pi / 4
        rr = r if i % 2 == 0 else r * 0.32
        pts.append((cx + math.cos(a) * rr, cy + math.sin(a) * rr))
    fr.d.polygon(pts, fill=with_a(col, alpha), outline=with_a(outline, alpha) if outline else None)


def speed_lines(fr, cx, cy, r0, r1, n=22, col=INK, seed=5, alpha=0.85, width=6, spread=0.9, rot=0.0):
    """radial action lines, thick at outer"""
    rnd = random.Random(seed)
    for i in range(n):
        a = rot + i * math.tau / n + rnd.uniform(-0.07, 0.07)
        ra = r0 * rnd.uniform(0.8, 1.25)
        rb = r1 * rnd.uniform(0.85, 1.05)
        w = rnd.uniform(0.45, 1.0) * width
        ca, sa = math.cos(a), math.sin(a)
        nx, ny = -sa * w, ca * w
        fr.d.polygon([(cx + ca * ra, cy + sa * ra), (cx + ca * rb + nx, cy + sa * rb + ny),
                      (cx + ca * rb - nx, cy + sa * rb - ny)], fill=with_a(col, alpha))


def tape(fr, cx, cy, w, h, col=YEL, ang=0.0, text_=None, font=None, alpha=1.0, stripe=True):
    """washi tape strip (semi-transparent with torn edges)"""
    if alpha <= 0.01:
        return
    patch = Image.new('RGBA', (int(w + 20), int(h + 20)), (0, 0, 0, 0))
    pd = ImageDraw.Draw(patch)
    x0, y0, x1, y1 = 10, 10, 10 + w, 10 + h
    pd.polygon([(x0, y0), (x1, y0), (x1 - 4, y0 + h / 2), (x1, y1), (x0, y1), (x0 + 4, y0 + h / 2)], fill=with_a(col, 0.82 * alpha))
    if stripe:
        for sx in range(int(x0) + 8, int(x1), 22):
            pd.line([(sx, y0 + 3), (sx - 10, y1 - 3)], fill=with_a(WHITE, 0.35 * alpha), width=4)
    if text_ and font:
        pd.text(((x0 + x1) / 2, (y0 + y1) / 2), text_, font=font, fill=with_a(INK, alpha), anchor='mm')
    if abs(ang) > 0.002:
        patch = patch.rotate(math.degrees(ang), resample=Image.Resampling.BICUBIC, expand=True)
    fr.img.paste(patch, (int(cx - patch.width / 2), int(cy - patch.height / 2)), patch)


def ticker(fr, y, s, font, fg=INK, bg=YEL, tl=0.0, speed=160.0, h=54, alpha=1.0, tilt=0.0, dot=True):
    """scrolling bottom/top tape with repeated text."""
    if alpha <= 0.01:
        return
    unit = s + ('   ★   ' if dot else '   ')
    uw = font.getlength(unit)
    if uw <= 0:
        return
    bar = Image.new('RGBA', (W, h + 16), (0, 0, 0, 0))
    bd = ImageDraw.Draw(bar)
    bd.rectangle([-10, 6, W + 10, h + 4], fill=with_a(bg, 0.96 * alpha), outline=with_a(INK, alpha), width=4)
    x = -(tl * speed) % uw - uw
    while x < W + uw:
        bd.text((x, h / 2 + 3), unit, font=font, fill=with_a(fg, alpha), anchor='lm')
        x += uw
    if tilt:
        bar = bar.rotate(math.degrees(tilt), resample=Image.Resampling.BICUBIC, expand=True)
    fr.img.paste(bar, (int((W - bar.width) / 2), int(y - bar.height / 2)), bar)


def confetti_draw(fr, parts, dt_sim, tl, seed=0):
    """stateless falling confetti: parts = list of (x0, delay, speed, col, size, kind)"""
    for i, (x0, delay, spd, col, size, kind) in enumerate(parts):
        t = tl - delay
        if t <= 0:
            continue
        y = -40 + (t * spd + 0.5 * 380 * t * t) % (H + 160) - 60
        x = x0 + math.sin(t * 2.2 + i) * 46
        rot = t * 3.4 + i
        if kind == 0:
            starburst(fr, x, y, size, size * 0.45, col, rot=rot, n=4, outline=INK, ow=2, shadow=3, jitter=0.0)
        elif kind == 1:
            pts = poly_rot(x, y, [(-size, -size * 0.55), (size, -size * 0.55), (size, size * 0.55), (-size, size * 0.55)], rot)
            fr.d.polygon(pts, fill=col, outline=INK)
        else:
            fr.d.line([(x - size, y), (x + size, y)], fill=col, width=5)
            fr.d.arc([x - size * 0.8, y - size, x + size * 0.8, y + size], 30, 300, fill=INK, width=4)


# ---------------- mascot ----------------
def mascot(fr, cx, cy, size, t, pose='idle', look=(0.0, 0.0), flip=1, alpha=1.0, rot=0.0, mouth=None, shadow=True):
    """GEngine mascot: blue rounded square with face + stick limbs. size ~ body side length."""
    if size < 6 or alpha <= 0.01:
        return
    S = size
    bob = 0.0
    if pose == 'idle':
        bob = math.sin(t * 3.2) * S * 0.02
    elif pose == 'run':
        bob = abs(math.sin(t * 12.0)) * -S * 0.05
    body_y = -S * 0.10 + bob
    # shadow
    if shadow:
        sw = S * (0.52 if pose in ('jump',) else 0.44) * (1 - (0.25 if pose == 'jump' else 0))
        fr.d.ellipse([cx - sw, cy + S * 0.52 - S * 0.05, cx + sw, cy + S * 0.52 + S * 0.07], fill=with_a(INK, 0.18 * alpha))
    lw = max(3, int(S * 0.075))
    lx = S * 0.30
    by = cy + S * 0.5
    # legs
    if pose == 'run':
        p1 = math.sin(t * 13.0); p2 = -p1
        for sgn, ph in ((-1, p1), (1, p2)):
            hip = (cx + sgn * lx * 0.55, by - S * 0.12)
            knee = (hip[0] + ph * S * 0.16 * 1, hip[1] + S * 0.16)
            foot = (knee[0] + ph * S * 0.20, by + S * 0.02 - max(0, ph) * S * 0.12)
            fr.d.line([hip, knee, foot], fill=with_a(INK, alpha), width=lw, joint='curve')
    elif pose == 'jump':
        for sgn in (-1, 1):
            hip = (cx + sgn * lx * 0.5, by - S * 0.12)
            foot = (hip[0] + sgn * S * 0.14, hip[1] + S * 0.12)
            fr.d.line([hip, foot], fill=with_a(INK, alpha), width=lw)
    else:
        for sgn in (-1, 1):
            fr.d.line([(cx + sgn * lx * 0.52, by - S * 0.10), (cx + sgn * lx * 0.60, by + S * 0.06)], fill=with_a(INK, alpha), width=lw)
            fr.d.ellipse([cx + sgn * lx * 0.60 - S * 0.07, by + S * 0.02, cx + sgn * lx * 0.60 + S * 0.07, by + S * 0.13], fill=with_a(INK, alpha))
    # arms (drawn behind body)
    if pose == 'shrug':
        for sgn in (-1, 1):
            sh0 = (cx + sgn * S * 0.40, cy + body_y + S * 0.08)
            el = (sh0[0] + sgn * S * 0.20, sh0[1] + S * 0.10)
            ha = (el[0] + sgn * S * 0.05, el[1] - S * 0.18)
            fr.d.line([sh0, el, ha], fill=with_a(INK, alpha), width=lw, joint='curve')
            circle(fr, ha[0], ha[1], S * 0.085, fill=with_a(WHITE, alpha), outline=with_a(INK, alpha), w=lw * 0.7)
    elif pose == 'wave':
        ay = cy + body_y
        sh0 = (cx + S * 0.40, ay + S * 0.05)
        wa = math.sin(t * 11.0) * 0.5
        el = (sh0[0] + S * 0.16, sh0[1] - S * 0.14)
        ha = (el[0] + S * 0.10 + wa * S * 0.14, el[1] - S * 0.22 + abs(wa) * S * -0.04)
        fr.d.line([sh0, el, ha], fill=with_a(INK, alpha), width=lw, joint='curve')
        circle(fr, ha[0], ha[1], S * 0.075, fill=with_a(WHITE, alpha), outline=with_a(INK, alpha), w=lw * 0.7)
        fr.d.line([(cx - S * 0.40, ay + S * 0.06), (cx - S * 0.52, ay + S * 0.26)], fill=with_a(INK, alpha), width=lw)
    elif pose == 'point':
        ay = cy + body_y
        sg = 1 if look[0] >= 0 else -1
        sh0 = (cx + sg * S * 0.38, ay + S * 0.02)
        ha = (sh0[0] + sg * S * 0.42, sh0[1] - S * 0.10)
        fr.d.line([sh0, ha], fill=with_a(INK, alpha), width=lw)
        circle(fr, ha[0], ha[1], S * 0.07, fill=with_a(WHITE, alpha), outline=with_a(INK, alpha), w=lw * 0.7)
        fr.d.line([(cx - sg * S * 0.40, ay + S * 0.06), (cx - sg * S * 0.52, ay + S * 0.26)], fill=with_a(INK, alpha), width=lw)
    elif pose == 'run':
        ay = cy + body_y
        p1 = math.sin(t * 13.0)
        for sgn, ph in ((-1, -p1), (1, p1)):
            sh0 = (cx + sgn * S * 0.36, ay + S * 0.04)
            el = (sh0[0] + sgn * S * 0.14, sh0[1] + S * 0.12)
            ha = (el[0] + ph * S * 0.16, el[1] + S * 0.14 - abs(ph) * S * 0.10)
            fr.d.line([sh0, el, ha], fill=with_a(INK, alpha), width=lw, joint='curve')
    else:
        ay = cy + body_y
        for sgn in (-1, 1):
            sh0 = (cx + sgn * S * 0.38, ay + S * 0.05)
            sw = math.sin(t * 3.2 + sgn) * S * 0.03
            fr.d.line([sh0, (sh0[0] + sgn * S * 0.14 + sw, sh0[1] + S * 0.22)], fill=with_a(INK, alpha), width=lw)
    # body (rotated slightly)
    bw, bh = S * 0.80, S * 0.80
    body = Image.new('RGBA', (int(bw + 20), int(bh + 20)), (0, 0, 0, 0))
    bd = ImageDraw.Draw(body)
    bx0, by0 = 10, 10
    ow = max(3, int(S * 0.055))
    bd.rounded_rectangle([bx0, by0, bx0 + bw, by0 + bh], radius=S * 0.24, fill=with_a(BLUE, 0.97 * alpha), outline=with_a(INK, alpha), width=ow)
    # highlight band
    hl = Image.new('RGBA', body.size, (0, 0, 0, 0))
    hd = ImageDraw.Draw(hl)
    hd.rounded_rectangle([bx0 + bw * 0.10, by0 + bh * 0.07, bx0 + bw * 0.90, by0 + bh * 0.30], radius=S * 0.10, fill=(255, 255, 255, 44))
    body.alpha_composite(hl)
    bd = ImageDraw.Draw(body, 'RGBA')
    # chest play mark
    px, py = bx0 + bw * 0.5, by0 + bh * 0.74
    ps = S * 0.085
    bd.polygon([(px - ps * 0.7, py - ps), (px - ps * 0.7, py + ps), (px + ps, py)], fill=(255, 255, 255, 235))
    # eyes
    ey = by0 + bh * 0.40
    ex = S * 0.155
    ew, eh = S * 0.150, S * 0.185
    blink = (pose != 'jump') and ((t % 2.9) < 0.10)
    for sgn in (-1, 1):
        ecx = bx0 + bw / 2 + sgn * ex
        if blink or pose == 'shrug':
            if pose == 'shrug':
                bd.arc([ecx - ew, ey - eh * 0.4, ecx + ew, ey + eh * 0.8], 200, 340, fill=with_a(WHITE, alpha), width=max(3, int(S * 0.045)))
            else:
                bd.line([(ecx - ew * 0.8, ey), (ecx + ew * 0.8, ey)], fill=with_a(INK, alpha), width=ow)
        else:
            bd.ellipse([ecx - ew, ey - eh, ecx + ew, ey + eh], fill=with_a(WHITE, alpha), outline=with_a(INK, alpha), width=max(2, int(S * 0.028)))
            ppx = ecx + look[0] * S * 0.05
            ppy = ey + look[1] * S * 0.06
            pr = S * 0.058
            bd.ellipse([ppx - pr, ppy - pr, ppx + pr, ppy + pr], fill=with_a(INK, alpha))
            bd.ellipse([ppx - pr * 0.4 - pr * 0.3, ppy - pr * 0.4 - pr * 0.3, ppx - pr * 0.4 + pr * 0.3, ppy - pr * 0.4 + pr * 0.3], fill=with_a(WHITE, alpha))
    # mouth
    my = by0 + bh * 0.60
    if mouth == 'o' or pose == 'shrug':
        bd.ellipse([bx0 + bw / 2 - S * 0.05, my - S * 0.05, bx0 + bw / 2 + S * 0.05, my + S * 0.06], fill=with_a(INK, alpha))
    elif mouth == 'open' or pose == 'jump':
        bd.chord([bx0 + bw / 2 - S * 0.11, my - S * 0.09, bx0 + bw / 2 + S * 0.11, my + S * 0.11], 0, 180, fill=with_a(INK, alpha))
        bd.chord([bx0 + bw / 2 - S * 0.06, my + S * 0.01, bx0 + bw / 2 + S * 0.06, my + S * 0.10], 0, 180, fill=with_a(RED, alpha))
    else:
        bd.arc([bx0 + bw / 2 - S * 0.11, my - S * 0.09, bx0 + bw / 2 + S * 0.11, my + S * 0.09], 20, 160, fill=with_a(INK, alpha), width=ow)
    # blush
    for sgn in (-1, 1):
        bd.ellipse([bx0 + bw / 2 + sgn * S * 0.26 - S * 0.055, my - S * 0.05, bx0 + bw / 2 + sgn * S * 0.26 + S * 0.055, my + S * 0.03], fill=with_a(RED, 0.35 * alpha))
    if flip < 0:
        body = body.transpose(Image.Transpose.FLIP_LEFT_RIGHT)
    if abs(rot) > 0.004:
        body = body.rotate(math.degrees(rot), resample=Image.Resampling.BICUBIC, expand=True)
    fr.img.paste(body, (int(cx - body.width / 2), int(cy + body_y - body.height / 2)), body)


def icon_badge(fr, cx, cy, size, ang=0.0, shadow=8, alpha=1.0):
    """plain GEngine logo badge"""
    if size <= 2:
        return
    s = int(size + 20 + shadow)
    im = Image.new('RGBA', (s, s), (0, 0, 0, 0))
    d = ImageDraw.Draw(im)
    x0, y0 = 10, 10
    d.rounded_rectangle([x0 + shadow, y0 + shadow, x0 + size + shadow, y0 + size + shadow], radius=size * 0.24, fill=with_a(BLUE, 0.45 * alpha))
    d.rounded_rectangle([x0, y0, x0 + size, y0 + size], radius=size * 0.24, fill=with_a(BLUE, 0.97 * alpha), outline=with_a(INK, alpha), width=max(3, int(size * 0.05)))
    # node-play mark
    mx, my = x0 + size * 0.5, y0 + size * 0.5
    u = size * 0.24
    d.line([(mx - u * 0.9, my - u * 0.55), (mx - u * 0.35, my - u * 0.45)], fill=with_a(WHITE, alpha), width=max(2, int(size * 0.045)))
    d.line([(mx - u * 0.9, my + u * 0.55), (mx - u * 0.35, my + u * 0.45)], fill=with_a(WHITE, alpha), width=max(2, int(size * 0.045)))
    for sgn in (-1, 1):
        rr = size * 0.055
        d.ellipse([mx - u * 0.95 - rr, my + sgn * u * 0.55 - rr, mx - u * 0.95 + rr, my + sgn * u * 0.55 + rr], fill=with_a(WHITE, alpha))
    d.polygon([(mx - u * 0.30, my - u * 0.60), (mx - u * 0.30, my + u * 0.60), (mx + u * 0.80, my)], fill=with_a(WHITE, alpha))
    if abs(ang) > 0.004:
        im = im.rotate(math.degrees(ang), resample=Image.Resampling.BICUBIC, expand=True)
    fr.img.paste(im, (int(cx - im.width / 2), int(cy - im.height / 2)), im)


class SceneBase:
    def __init__(self, dur, seed=0):
        self.dur = dur
        self.rng = random.Random(seed)