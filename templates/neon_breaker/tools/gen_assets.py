#!/usr/bin/env python3
"""Procedural asset generator for NEON BREAKER (GEngine sample game).

Generates every non-code asset the game needs without external libraries:
  assets/textures/floor_grid.png   neon arena floor (tiled)
  assets/textures/brick_glow.png   white-hot rounded brick face (tinted per row)
  assets/sounds/*.wav              short synthesized arcade SFX

Usage:  python tools/gen_assets.py
"""
import math
import os
import struct
import wave
import zlib

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
TEX_DIR = os.path.join(ROOT, "assets", "textures")
SND_DIR = os.path.join(ROOT, "assets", "sounds")


# --------------------------------------------------------------------------- PNG
def write_png(path, width, height, pixel_fn):
    """pixel_fn(x, y) -> (r, g, b, a) with 0..255 components."""
    rows = bytearray()
    for y in range(height):
        rows.append(0)  # filter type 0 (None)
        for x in range(width):
            r, g, b, a = pixel_fn(x, y)
            rows += bytes((
                max(0, min(255, int(r))),
                max(0, min(255, int(g))),
                max(0, min(255, int(b))),
                max(0, min(255, int(a))),
            ))

    def chunk(tag, data):
        c = struct.pack(">I", len(data)) + tag + data
        return c + struct.pack(">I", zlib.crc32(tag + data) & 0xFFFFFFFF)

    ihdr = struct.pack(">IIBBBBB", width, height, 8, 6, 0, 0, 0)  # 8-bit RGBA
    png = b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", ihdr)
    png += chunk(b"IDAT", zlib.compress(bytes(rows), 9))
    png += chunk(b"IEND", b"")
    with open(path, "wb") as f:
        f.write(png)


def clamp01(v):
    return 0.0 if v < 0.0 else (1.0 if v > 1.0 else v)


def floor_grid_pixel(x, y):
    # ---- base: deep navy with subtle animated-feeling diagonal sheen + hash noise ----
    n = ((x * 73856093) ^ (y * 19349663) ^ (x * y * 83492791)) & 0xFF
    sheen = 0.5 + 0.5 * math.sin((x + y) * 0.036)
    r = 7.0 + n * 0.012 + sheen * 5.0
    g = 12.0 + (n & 3) * 0.9 + sheen * 9.0
    b = 25.0 + (n & 7) * 0.8 + sheen * 16.0

    # ---- glowing grid lines along the tile's left & top edges (wrap seamlessly) ----
    dx = float(x)          # line at x = 0..1
    dy = float(y)          # line at y = 0..1
    core = 0.0
    glow = 0.0
    if dx < 2.0:
        core = max(core, 1.0 - dx * 0.25)
    if dy < 2.0:
        core = max(core, 1.0 - dy * 0.25)
    glow += math.exp(-dx / 6.5) * 0.9 + math.exp(-dy / 6.5) * 0.9
    # the corner node where the two lines meet is extra bright
    if dx < 10 and dy < 10:
        glow += (1.0 - max(dx, dy) / 10.0) * 1.4

    # ---- centre target marker: small plus sign + faint orbit ring ----
    cx = x - 127.5
    cy = y - 127.5
    adx, ady = abs(cx), abs(cy)
    if (adx < 1.2 and ady < 11.0) or (ady < 1.2 and adx < 11.0):
        core = max(core, 0.78)
    elif adx < 28 and ady < 28:
        glow += math.exp(-(max(adx, ady) - 2.0) / 5.0) * 0.35 * (
            1.0 if (adx < 1.2 or ady < 1.2 or adx > 25 or ady > 25) else 0.0)
    ring = abs(math.hypot(cx, cy) - 52.0)
    if ring < 1.3:
        r += 12.0 * (1.3 - ring)
        g += 44.0 * (1.3 - ring)
        b += 64.0 * (1.3 - ring)

    # ---- small circuit "L" accents in the lower-right quadrant ----
    lx = x - 196
    ly = y - 196
    if (0 <= lx <= 28 and abs(ly) <= 1.2) or (abs(lx) <= 1.2 and 0 <= ly <= 28):
        r += 16
        g += 58
        b += 84

    r = r + core * 120.0 + clamp01(glow) * 42.0
    g = g + core * 205.0 + clamp01(glow) * 118.0
    b = b + core * 250.0 + clamp01(glow) * 165.0
    return (r, g, b, 255)


def brick_glow_pixel(x, y):
    # rounded-box signed distance (positive inside the brick face)
    half = 62.0
    rx = ry = 16.0
    px = abs(x - 63.5)
    py = abs(y - 63.5)
    qx = px - (half - rx)
    qy = py - (half - ry)
    if qx > 0.0 and qy > 0.0:
        edge = rx - math.hypot(qx, qy)
    else:
        edge = half - max(px, py)

    if edge < 0.0:
        return (14, 16, 26, 255)  # outside the rounded corners

    # inner face: cool grey vertical gradient with CRT scanlines
    v = 58.0 + 34.0 * (1.0 - y / 127.0)
    if (y // 3) % 2 == 0:
        v *= 0.82
    # soft inner vignette so the centre looks like a glass panel
    vign = 1.0 - 0.28 * clamp01((edge - 18.0) / 30.0) * -1.0 if False else 1.0
    centre = 1.0 - clamp01((edge - 16.0) / 34.0) * 0.18
    val = v * centre

    # hot border: 3 px core + inward exponential glow
    if edge < 3.2:
        val = 255.0
    else:
        glow = math.exp(-(edge - 3.2) / 5.6)
        val = max(val, 0.35 * 255.0 * glow + val * 0.35 * glow)
        # second, wider halo
        val += 40.0 * math.exp(-(edge - 3.2) / 18.0)

    return (val, val, val, 255)


# --------------------------------------------------------------------------- WAV
SAMPLE_RATE = 22050


def write_wav(name, samples):
    path = os.path.join(SND_DIR, name)
    with wave.open(path, "wb") as w:
        w.setnchannels(1)
        w.setsampwidth(2)
        w.setframerate(SAMPLE_RATE)
        frames = bytearray()
        for s in samples:
            s = max(-1.0, min(1.0, s))
            frames += struct.pack("<h", int(s * 32767))
        w.writeframes(bytes(frames))


def synth(duration, fn):
    n = int(duration * SAMPLE_RATE)
    return [fn(i / SAMPLE_RATE, i, n) for i in range(n)]


def env(t, dur, decay):
    return math.exp(-t * decay) * min(1.0, t / 0.004) * (1.0 if t < dur else max(0.0, 1.0 - (t - dur) / 0.01))


def make_sounds():
    # ball bouncing off a wall
    write_wav("bounce.wav", synth(0.09, lambda t, i, n: 0.42 * env(t, 0.085, 34) * math.sin(2 * math.pi * 620 * t)))
    # paddle hit (warmer, rising chirp)
    write_wav("paddle.wav", synth(0.12, lambda t, i, n: 0.46 * env(t, 0.11, 26) * (
        math.sin(2 * math.pi * (300 + 500 * t) * t) + 0.35 * math.sin(2 * math.pi * 900 * t))))
    # brick smashed (bright bell-ish clank)
    def brick(t, i, n):
        e = env(t, 0.1, 28)
        noise = (((i * 1103515245 + 12345) >> 16) & 0xFF) / 255.0 - 0.5
        return 0.4 * e * (0.55 * math.sin(2 * math.pi * 1046 * t) + 0.35 * math.sin(2 * math.pi * 1568 * t)
                          + 0.25 * noise * math.exp(-t * 70))
    write_wav("brick.wav", synth(0.13, brick))
    # level clear fanfare
    def fanfare(t, i, n):
        notes = [(0.0, 659.25), (0.09, 830.6), (0.18, 987.77), (0.27, 1318.5)]
        v = 0.0
        for st, f in notes:
            if t >= st:
                tt = t - st
                v += 0.3 * math.exp(-tt * 9.0) * min(1.0, tt / 0.004) * (
                    math.sin(2 * math.pi * f * tt) + 0.3 * math.sin(2 * math.pi * f * 2 * tt))
        return v
    write_wav("level.wav", synth(0.62, fanfare))
    # ball lost / game over (descending)
    write_wav("lose.wav", synth(0.42, lambda t, i, n: 0.42 * env(t, 0.4, 7) * math.sin(
        2 * math.pi * (330 - 190 * t) * t)))
    # launch
    write_wav("launch.wav", synth(0.14, lambda t, i, n: 0.4 * env(t, 0.13, 20) * math.sin(
        2 * math.pi * (220 + 1400 * t) * t)))


def main():
    os.makedirs(TEX_DIR, exist_ok=True)
    os.makedirs(SND_DIR, exist_ok=True)
    write_png(os.path.join(TEX_DIR, "floor_grid.png"), 256, 256, floor_grid_pixel)
    write_png(os.path.join(TEX_DIR, "brick_glow.png"), 128, 128, brick_glow_pixel)
    make_sounds()
    print("textures ->", TEX_DIR)
    print("sounds   ->", SND_DIR)


if __name__ == "__main__":
    main()