# -*- coding: utf-8 -*-
"""GEngine promo v3 'paper & ink, one more time' - timeline / transitions / render CLI.
66.0 s, 1920x1080 @ 30 fps, 120 BPM.
"""
import os
import sys
import math
import time
from PIL import Image, ImageChops
from core3 import *
from scenes3_a import OpenScene, SparkScene, WallScene, LogoScene, BlueprintScene, DuoScene
from scenes3_b import ZombieScene, FpsScene, FeaturesScene, FinaleScene
from scenes3_c import FusionScene, GuiScene, ToolboxScene

HERE = os.path.dirname(os.path.abspath(__file__))
PREV = os.path.join(HERE, 'preview')
os.makedirs(PREV, exist_ok=True)


def scene_defs():
    return [
        ('open', 0.0, 2.2, OpenScene),
        ('spark', 2.2, 7.0, SparkScene),
        ('wall', 7.0, 11.4, WallScene),
        ('logo', 11.4, 15.4, LogoScene),
        ('blueprint', 15.4, 22.4, BlueprintScene),
        ('duo', 22.4, 29.0, DuoScene),
        ('fusion', 29.0, 33.2, FusionScene),
        ('gui', 33.2, 37.6, GuiScene),
        ('zombie', 37.6, 42.2, ZombieScene),
        ('fps', 42.2, 45.8, FpsScene),
        ('toolbox', 45.8, 50.2, ToolboxScene),
        ('features', 50.2, 56.6, FeaturesScene),
        ('finale', 56.6, 66.0, FinaleScene),
    ]


DEFS = scene_defs()
TOTAL = 66.0

BOUNDARIES = [2.2, 7.0, 11.4, 15.4, 22.4, 29.0, 33.2, 37.6, 42.2, 45.8, 50.2, 56.6]
FLASHES = [(2.18, 0.35), (7.0, 0.35), (11.4, 0.42), (15.4, 0.28), (22.4, 0.30), (29.0, 0.32), (33.2, 0.32),
           (37.6, 0.35), (41.0, 0.45), (42.2, 0.30), (45.8, 0.28), (50.2, 0.34), (53.2, 0.32), (57.25, 0.28)]
SHAKES = [(7.0, 10), (11.4, 8), (37.6, 8), (40.7, 12), (41.0, 22), (42.2, 8), (45.8, 6), (50.2, 10),
          (53.2, 8), (56.6, 12), (57.25, 10)]


def flash_at(t):
    a = 0.0
    for tc, s in FLASHES:
        if s <= 0:
            continue
        dt = t - tc
        if -0.01 <= dt < 0.5:
            a = max(a, s * math.exp(-max(0.0, dt) / 0.075))
    return clamp(a, 0, 0.85)


def shake_at(t):
    dx = dy = 0.0
    for tc, amp in SHAKES:
        if amp <= 0:
            continue
        dt = t - tc
        if 0 <= dt < 1.1:
            e = math.exp(-dt / 0.14)
            dx += amp * e * math.sin(dt * 92 + 1.3)
            dy += amp * e * math.cos(dt * 77)
    # windup before zombie nova at 41.0
    if 39.95 <= t < 41.0:
        u = (t - 39.95) / (41.0 - 39.95)
        dx += math.sin(t * 95) * 5 * u
        dy += math.cos(t * 83) * 4 * u
    return (dx, dy)


def fade_at(t):
    if t < 0.25:
        return smooth(t / 0.25)
    if t > TOTAL - 1.2:
        return 1 - smooth((t - (TOTAL - 1.2)) / 1.1)
    return 1.0


def draw_transition(fr, t):
    """comic 3-bar diagonal wipe centered on scene boundaries."""
    for tb in BOUNDARIES:
        p = phase(t, tb - 0.20, 0.40)
        if 0 < p < 1:
            u = ease_io(p)
            x = lerp(-950, W + 1500, u)
            for i, col in enumerate((RED, YEL, INK)):
                xx = x - i * 190
                pts = [(xx - 240, -10), (xx + 240, -10), (xx + 240 - 340, H + 10), (xx - 240 - 340, H + 10)]
                fr.d.polygon(pts, fill=col)


def render_frame(scene, name, tl, t):
    fr = Frame(Image.new('RGB', (W, H), PAPER))
    scene.draw(fr, tl)
    draw_transition(fr, t)
    fl = flash_at(t)
    if fl > 0.01:
        fr.img = Image.blend(fr.img, Image.new('RGB', (W, H), WHITE), fl)
    fa = fade_at(t)
    if fa < 0.995:
        fr.img = Image.blend(Image.new('RGB', (W, H), PAPER), fr.img, fa)
    dx, dy = shake_at(t)
    if abs(dx) > 0.4 or abs(dy) > 0.4:
        fr.img = ImageChops.offset(fr.img, int(dx), int(dy))
    return fr.img


def scene_at(T):
    for (name, s, e, cls) in DEFS:
        if s - 1e-6 <= T < e - 1e-6 or (T >= e - 1e-6 and name == 'finale'):
            return name, s, cls
    return DEFS[-1][0], DEFS[-1][1], DEFS[-1][3]


def preview(times):
    for T in times:
        t0 = time.time()
        name, s, cls = scene_at(T)
        sc = cls()
        img = render_frame(sc, name, T - s, T)
        p = os.path.join(PREV, 'v3_%06.2f_%s.png' % (T, name))
        img.save(p)
        print('saved %s (%.0f ms)' % (p, (time.time() - t0) * 1000), flush=True)


def render_video(out_path, start=0.0, end=None, fps=FPS):
    import imageio_ffmpeg
    if not os.path.isabs(out_path):
        out_path = os.path.join(HERE, out_path)
    if end is None:
        end = TOTAL
    n_frames = int(round((end - start) * fps))
    writer = imageio_ffmpeg.write_frames(
        out_path, size=(W, H), fps=fps, codec='libx264', pix_fmt_in='rgb24', pix_fmt_out='yuv420p',
        quality=None, bitrate=None, macro_block_size=1, ffmpeg_log_level='error',
        output_params=['-crf', '17', '-preset', 'medium', '-profile:v', 'high', '-g', '60', '-movflags', '+faststart'])
    writer.send(None)
    t0 = time.time()
    try:
        for i in range(n_frames):
            T = start + i / fps
            name, s, cls = scene_at(T)
            sc = cls()
            img = render_frame(sc, name, T - s, T)
            writer.send(img.tobytes())
            if i % 30 == 0:
                el = time.time() - t0
                eta = el / (i + 1) * (n_frames - i - 1)
                print('frame %4d/%d  t=%6.2fs  elapsed %5.1fs  eta %5.1fs' % (i, n_frames, T, el, eta), flush=True)
    finally:
        writer.close()
    print('video written:', out_path, round(os.path.getsize(out_path) / 1048576, 1), 'MB', flush=True)


if __name__ == '__main__':
    args = sys.argv[1:]
    if not args:
        print('usage: --still t1 t2 | --render out.mp4 [start end]')
    elif args[0] == '--still':
        preview([float(x) for x in args[1:]])
    elif args[0] == '--render':
        out = args[1]
        s = float(args[2]) if len(args) > 2 else 0.0
        e = float(args[3]) if len(args) > 3 else None
        render_video(out, s, e)