# -*- coding: utf-8 -*-
"""GEngine promo v3 soundtrack - pure numpy synthesis (120 BPM, 66.0 s, 48 kHz stereo)."""
import math
import os
import wave
import numpy as np

SR = 48000
T = 66.0
N = int(T * SR)
rng = np.random.default_rng(2026)
HERE = os.path.dirname(os.path.abspath(__file__))


def midi(m):
    return 440.0 * (2.0 ** ((m - 69) / 12.0))


def gate(t, pts):
    return np.interp(t, [p[0] for p in pts], [p[1] for p in pts])


def pan_st(p):
    a = (p + 1.0) * math.pi / 4.0
    return math.cos(a), math.sin(a)


def add(buf, sig, start, gain=1.0, pan=0.0):
    i0 = int(start * SR)
    if i0 >= N:
        return
    if i0 < 0:
        sig = sig[-i0:]
        i0 = 0
    n = min(len(sig), N - i0)
    if n <= 0:
        return
    l, r = pan_st(pan)
    buf[i0:i0 + n, 0] += sig[:n] * gain * l
    buf[i0:i0 + n, 1] += sig[:n] * gain * r


mix = np.zeros((N, 2), dtype=np.float64)
tt = np.arange(N) / SR

# =====================================================================
# 1) PAD - warm detuned chords, 2 s per bar: Am - F - C - G
# =====================================================================
pad = np.zeros((N, 2))
prog = [
    (45, [45, 52, 57, 60, 64]),   # Am
    (41, [41, 53, 57, 60, 65]),   # F
    (36, [48, 55, 60, 64, 67]),   # C
    (43, [43, 50, 55, 59, 62]),   # G
]
BAR = 2.0
for b in range(int(T / BAR) + 1):
    st = b * BAR
    root, tones = prog[b % 4]
    dur = BAR + 0.6
    t = np.arange(int(dur * SR)) / SR
    env = np.minimum(t / 0.35, 1.0) * np.minimum(np.maximum((dur - t) / 0.55, 0.0), 1.0)
    sig = np.zeros_like(t)
    for m in tones:
        f = midi(m)
        for det in (-0.36, 0.0, 0.38):
            fd = f * (2.0 ** (det / 100.0))
            sig += np.sin(2 * np.pi * fd * t + 0.3 * m) * (1.0 + 0.12 * np.sin(2 * np.pi * 0.21 * t + m))
    sig += 0.4 * np.sin(2 * np.pi * midi(root) * t)
    sig = sig * env * 0.042
    add(pad, sig, st, gain=1.0, pan=0.0)
    add(pad, sig, st + 0.011, gain=0.85, pan=0.75)
    add(pad, sig, st + 0.023, gain=0.75, pan=-0.75)
pad_env = gate(tt, [(0, 0), (0.5, 0.35), (2.0, 0.55), (2.2, 0.45), (6.8, 0.5), (9.8, 0.45), (11.4, 0.3),
                    (11.5, 0.75), (15.4, 0.7), (22.4, 0.62), (29.0, 0.72), (33.2, 0.75), (37.6, 0.8),
                    (42.2, 0.74), (45.8, 0.76), (50.2, 0.72), (53.2, 0.86), (56.6, 0.92), (57.3, 1.0),
                    (64.8, 0.9), (66.0, 0.0)])
mix += pad * pad_env[:, None]

# =====================================================================
# 2) BASS - pulsing sub
# =====================================================================
bass = np.zeros((N, 2))


def bass_pulse(f, dur, dec=4.2):
    t = np.arange(int(dur * SR)) / SR
    s = np.sin(2 * np.pi * f * t) + 0.35 * np.sin(4 * np.pi * f * t) + 0.12 * np.sin(6 * np.pi * f * t)
    s *= (1 - np.exp(-t * 260)) * np.exp(-t * dec)
    return s


def bar_root(tsec):
    return prog[int(tsec // BAR) % 4][0]


pulses = []
# quarter pulses 2.25 -> 29.0
tcur = 2.25
while tcur < 29.0 - 1e-6:
    pulses.append((tcur, 0.50, 1.0))
    tcur += 0.5
# eighth pulses 29.0 -> 37.6 (Fusion + GUI)
while tcur < 37.6 - 1e-6:
    pulses.append((tcur, 0.25, 1.0))
    tcur += 0.25
# sixteenth driving 37.6 -> 45.8 (Zombie + FPS)
k = 0
while tcur < 45.8 - 1e-6:
    pulses.append((tcur, 0.50 if k % 4 != 2 else 0.72, 1.0))
    tcur += 0.125
    k += 1
# eighth 45.8 -> 50.2 (Toolbox)
while tcur < 50.2 - 1e-6:
    pulses.append((tcur, 0.25, 1.0))
    tcur += 0.25
# eighth 50.2 -> 56.6 (Features)
while tcur < 56.6 - 1e-6:
    pulses.append((tcur, 0.25, 1.0))
    tcur += 0.25
# quarter finale
while tcur < 64.8:
    pulses.append((tcur, 0.50, 1.0))
    tcur += 0.5

for (pt, dur, g) in pulses:
    m = bar_root(pt)
    sig = bass_pulse(midi(m + 12) * g, dur, dec=3.6 if dur < 0.2 else 4.2)
    add(bass, sig, pt, gain=0.34, pan=0.0)
bass_env = gate(tt, [(0, 0), (2.2, 0), (2.25, 0.42), (6.9, 0.5), (7.0, 0.34), (9.8, 0.34), (11.4, 0.42),
                     (11.45, 0.55), (15.4, 0.58), (22.4, 0.52), (29.0, 0.62), (29.05, 0.86), (37.6, 0.95),
                     (42.2, 0.9), (45.8, 0.82), (50.2, 0.82), (53.2, 0.94), (56.6, 0.88), (64.8, 0.85), (66.0, 0.0)])
mix += bass * bass_env[:, None]

# =====================================================================
# 3) ARP - plucked pentatonic pattern
# =====================================================================
PENTA = [69, 72, 74, 76, 79, 81, 84, 86, 88]
PAT = [0, 2, 3, 2, 4, 3, 2, 3, 5, 4, 3, 2, 4, 2, 3, 1]


def pluck(f, dur=0.34, h=4, dec=8.5):
    t = np.arange(int(dur * SR)) / SR
    s = np.zeros_like(t)
    for k in range(1, h + 1):
        s += np.sin(2 * np.pi * f * k * t) * (1.0 / k) * np.exp(-t * dec * (0.55 + 0.3 * k))
    s *= (1 - np.exp(-t * 1400))
    return s


arp = np.zeros((N, 2))


def arp_section(t0, t1, step, g0, g1, octv=0, offset=0, swing=0.0, dec=8.5):
    n = int((t1 - t0) / step + 0.5)
    for i in range(n):
        t = t0 + i * step
        if swing and (i % 2 == 1):
            t += step * swing
        u = i / max(1, n - 1)
        g = g0 + (g1 - g0) * u
        idx = PAT[(i + offset) % len(PAT)]
        f = midi(PENTA[idx] + octv)
        s = pluck(f, dur=min(0.42, step * 2.2), dec=dec)
        add(arp, s, t, gain=g, pan=-0.45 if i % 2 == 0 else 0.45)


arp_section(2.30, 7.00, 0.25, 0.05, 0.24, octv=0, offset=0)
arp_section(11.50, 15.35, 0.25, 0.30, 0.24, octv=0, offset=3)
arp_section(15.45, 22.40, 0.25, 0.24, 0.22, octv=0, offset=5)
arp_section(22.45, 28.95, 0.50, 0.22, 0.18, octv=0, offset=2)
arp_section(29.05, 33.15, 0.125, 0.16, 0.22, offset=0, dec=11.0)
arp_section(33.25, 37.55, 0.125, 0.20, 0.27, offset=4, dec=11.0)
arp_section(37.62, 42.15, 0.125, 0.26, 0.26, offset=4, dec=12.0)
arp_section(42.25, 45.75, 0.125, 0.26, 0.26, offset=2, dec=12.0)
arp_section(45.85, 50.15, 0.125, 0.23, 0.23, offset=6, dec=11.0)
arp_section(50.25, 53.15, 0.125, 0.22, 0.22, offset=0, dec=12.0)
arp_section(53.25, 56.55, 0.25, 0.24, 0.21, offset=3, dec=8.5)
arp_section(56.65, 64.85, 0.25, 0.22, 0.11, offset=0, dec=7.5)
mix += arp

# =====================================================================
# 4) DRUMS - kick, hi-hat, clap
# =====================================================================
drums = np.zeros((N, 2))


def mk_kick():
    t = np.arange(int(0.34 * SR)) / SR
    f = 46 + 110 * np.exp(-t * 30)
    ph = 2 * np.pi * np.cumsum(f) / SR
    s = np.sin(ph) * np.exp(-t * 9.5) * (1 - np.exp(-t * 2500))
    s += 0.25 * rng.standard_normal(len(t)) * np.exp(-t * 160)
    return s


def mk_hat():
    t = np.arange(int(0.07 * SR)) / SR
    n = rng.standard_normal(len(t))
    n = np.diff(n, prepend=0.0)
    return n * np.exp(-t * 95)


def mk_clap():
    t = np.arange(int(0.22 * SR)) / SR
    n = rng.standard_normal(len(t))
    lp = np.convolve(n, np.ones(8) / 8.0, mode='same')
    s = (n - lp) * (np.exp(-t * 26) + 0.5 * np.exp(-((t - 0.028) / 0.012) ** 2))
    s *= np.sin(2 * np.pi * 190 * t) * 0.4 + 0.75
    return s


KICK = mk_kick()
HAT = mk_hat()
CLAP = mk_clap()

KICK_GATE = [(0, 0), (15.3, 0), (15.45, 0.30), (22.3, 0.30), (22.45, 0.20), (28.9, 0.22), (29.05, 0.62),
             (37.5, 0.70), (37.75, 0.82), (42.15, 0.78), (45.85, 0.70), (50.15, 0.68), (52.75, 0.66),
             (52.85, 0.25), (53.25, 0.84), (56.55, 0.78), (56.7, 0.82), (64.7, 0.74), (66.0, 0.0)]
HAT_GATE = [(0, 0), (28.9, 0), (29.05, 0.62), (33.2, 0.85), (37.6, 1.0), (45.8, 0.9), (50.2, 0.85),
            (52.75, 0.8), (52.85, 0.2), (53.25, 0.95), (56.55, 0.72), (56.7, 0.8), (64.5, 0.5), (66.0, 0.0)]
CLAP_GATE = [(0, 0), (37.5, 0), (37.75, 0.8), (42.1, 0.85), (45.85, 0.62), (50.15, 0.62), (53.2, 0.72),
             (56.55, 0.55), (56.75, 0.42), (64.4, 0.3), (66.0, 0.0)]

k = 0
while True:
    t0 = k * 0.5
    if t0 >= 64.8:
        break
    g = float(gate(t0, KICK_GATE))
    if g > 0.01:
        on = True
        if 22.45 <= t0 < 28.95 and (k % 4) not in (0, 2):
            on = False
        if 52.85 <= t0 < 53.2:
            on = False
        if on:
            add(drums, KICK, t0, gain=g * 0.62, pan=0.0)
    k += 1

# hats: 16th from 29.0 -> 56.6, 8th in finale tail
tcur = 29.03
hi = 0
while tcur < 64.85:
    g = float(gate(tcur, HAT_GATE))
    if g > 0.02:
        if 52.85 <= tcur < 53.2:
            pass
        else:
            add(drums, HAT, tcur, gain=g * (0.09 if hi % 2 == 0 else 0.14), pan=0.3 if hi % 2 == 0 else -0.3)
    tcur += 0.125 if 28.98 <= tcur < 56.6 else 0.25
    hi += 1

# claps on 2 & 4
k = 0
while True:
    t0 = k * 0.5
    if t0 >= 64.8:
        break
    if k % 2 == 1:
        g = float(gate(t0, CLAP_GATE))
        if g > 0.02:
            add(drums, CLAP, t0, gain=g * 0.30, pan=0.05)
    k += 1

mix += drums

# =====================================================================
# 5) FX - risers, impacts, whooshes, nova, clicks, sparkles
# =====================================================================
fx = np.zeros((N, 2))


def make_riser(dur):
    n = int(dur * SR)
    t = np.arange(n) / SR
    e = t / dur
    noise = rng.standard_normal(n)
    lp = np.convolve(noise, np.ones(28) / 28.0, mode='same')
    sig_n = (lp * (1 - e * 0.3) + noise * (e ** 2) * 0.75)
    sig_n *= (e ** 2.4) * 0.34
    f = 150 * (2 ** (e * 2.6))
    ph = 2 * np.pi * np.cumsum(f) / SR
    sig_s = np.sin(ph) * (e ** 3.0) * 0.11 + 0.4 * np.sin(2 * ph) * (e ** 3.2) * 0.08
    sig = sig_n + sig_s
    fade = int(0.02 * SR)
    sig[-fade:] *= np.linspace(1, 0, fade) ** 2
    return sig


def make_impact(strength=1.0):
    dur = 1.1
    t = np.arange(int(dur * SR)) / SR
    f = 36 + 95 * np.exp(-t * 16)
    ph = 2 * np.pi * np.cumsum(f) / SR
    boom = np.sin(ph) * np.exp(-t * 4.4) * (1 - np.exp(-t * 3000))
    noise = rng.standard_normal(len(t))
    lp = np.convolve(noise, np.ones(10) / 10.0, mode='same')
    crack = (noise - lp * 0.8) * np.exp(-t * 16) * 0.45
    hiss = lp * np.exp(-t * 6) * 0.35
    return (boom * 0.95 + crack + hiss) * strength


def make_whoosh(dur=0.55, peak=0.25):
    n = int(dur * SR)
    t = np.arange(n) / SR
    noise = rng.standard_normal(n)
    lp = np.convolve(noise, np.ones(18) / 18.0, mode='same')
    e = np.exp(-((t - peak) / 0.09) ** 2) * 0.85 + np.exp(-np.maximum(t - peak, 0) * 9) * 0.4 * (t > peak)
    f = 500 + 2600 * np.exp(-((t - peak) / 0.12) ** 2)
    ph = 2 * np.pi * np.cumsum(f) / SR
    s = (noise - lp) * 0.55 + lp * 0.9
    s = s * e + np.sin(ph) * e * 0.10
    return s


def make_click(freq=1100.0):
    t = np.arange(int(0.12 * SR)) / SR
    f = freq * (1 + 0.35 * np.exp(-t * 70))
    ph = 2 * np.pi * np.cumsum(f) / SR
    s = np.sin(ph) * np.exp(-t * 42) * (1 - np.exp(-t * 5000))
    return s


RISERS = [(5.85, 1.15, 0.95), (10.25, 1.15, 1.0), (14.25, 1.15, 0.9), (21.4, 1.0, 0.85), (28.0, 1.0, 0.9),
          (32.2, 1.0, 0.75), (36.55, 1.05, 1.0), (41.15, 1.05, 0.9), (44.75, 1.05, 0.9), (49.15, 1.05, 0.92),
          (52.25, 0.95, 0.9), (55.55, 1.05, 0.95)]
for (rt, rd, rg) in RISERS:
    add(fx, make_riser(rd), rt, gain=rg, pan=0.0)

IMPACTS = [(2.18, 0.85), (7.0, 0.8), (9.86, 0.95), (11.4, 1.0), (15.4, 0.75), (22.4, 0.8), (29.0, 0.85),
           (33.2, 0.55), (37.6, 0.95), (41.0, 1.0), (42.2, 0.9), (45.8, 0.8), (47.3, 0.55), (50.2, 0.8),
           (53.2, 1.0), (56.6, 1.05), (57.25, 0.9)]
for (it, ig) in IMPACTS:
    add(fx, make_impact(ig), it, gain=0.78, pan=0.0)
    add(fx, make_impact(ig * 0.5), it + 0.03, gain=0.45, pan=0.6)
    add(fx, make_impact(ig * 0.4), it + 0.05, gain=0.40, pan=-0.6)

add(fx, make_whoosh(0.6, 0.28), 9.42, gain=0.75, pan=-0.5)
add(fx, make_whoosh(0.6, 0.28), 9.44, gain=0.65, pan=0.5)

# zombie nova shimmer (37.6 + 3.40 = 41.0)
t = np.arange(int(1.3 * SR)) / SR
f = 420 * (2 ** (np.minimum(t / 0.7, 1.0) * 1.75))
ph = 2 * np.pi * np.cumsum(f) / SR
shim = (np.sin(ph) + 0.5 * np.sin(2.01 * ph) + 0.25 * np.sin(3.03 * ph)) * np.exp(-t * 3.2) * (1 - np.exp(-t * 800))
add(fx, shim, 41.0, gain=0.20, pan=0.0)
t2 = np.arange(int(1.6 * SR)) / SR
shim2 = (np.sin(2 * np.pi * midi(88) * t2) + np.sin(2 * np.pi * midi(93) * t2) * 0.6) * np.exp(-t2 * 4.5) * (1 - np.exp(-t2 * 600))
add(fx, shim2, 41.04, gain=0.07, pan=0.2)

# UI click blips: Fusion tab clicks 29.88 / 30.66 / 31.50, GUI button click 35.25
for i, (ct, cf, cg) in enumerate([(29.88, 1050, 0.12), (30.66, 1180, 0.11), (31.50, 1320, 0.14), (35.25, 960, 0.15)]):
    add(fx, make_click(cf), ct, gain=cg, pan=-0.2 + i * 0.12)

# toolbox card pops (soft high ticks)
for i in range(8):
    s = pluck(midi(84 + (i % 4) * 2), dur=0.18, h=2, dec=14.0)
    add(fx, s, 45.94 + i * 0.105, gain=0.07, pan=-0.5 + i * 0.14)

# finale sparkle arpeggio at 57.25
spark_notes = [81, 84, 86, 88, 93, 96, 98, 100]
for i, m in enumerate(spark_notes):
    s = pluck(midi(m), dur=1.2, h=3, dec=4.0)
    add(fx, s, 57.25 + i * 0.045, gain=0.11 * (1 - i * 0.06), pan=-0.5 + i * 0.14)

# soft sparkle at 11.4 (logo reveal)
for i, m in enumerate([76, 81, 84, 88, 93]):
    s = pluck(midi(m), dur=1.0, h=3, dec=5.0)
    add(fx, s, 11.42 + i * 0.05, gain=0.10, pan=-0.4 + i * 0.2)

mix += fx

# =====================================================================
# 6) FINALE MELODY - simple heroic motif
# =====================================================================
mel = np.zeros((N, 2))
MOTIF = [(57.35, 76, 0.36), (57.70, 79, 0.36), (58.05, 81, 0.36), (58.40, 79, 0.70),
         (59.10, 76, 0.36), (59.45, 79, 0.36), (59.80, 84, 0.45), (60.25, 81, 0.36), (60.60, 79, 0.36),
         (60.95, 76, 0.90), (61.85, 72, 1.25), (63.00, 76, 1.45), (63.00, 84, 1.45)]
for (mt, mm, md) in MOTIF:
    s = pluck(midi(mm), dur=md + 0.5, h=5, dec=3.0)
    add(mel, s, mt, gain=0.26, pan=0.1)
    s2 = pluck(midi(mm - 12), dur=md + 0.5, h=4, dec=3.2)
    add(mel, s2, mt, gain=0.20, pan=-0.15)
mix += mel

# =====================================================================
# master
# =====================================================================
mix -= mix.mean(axis=0, keepdims=True)
mix = np.tanh(mix * 1.25) / 1.25
peak = float(np.max(np.abs(mix)))
mix *= 0.88 / peak
fi = int(0.12 * SR)
mix[:fi] *= np.linspace(0, 1, fi)[:, None] ** 1.5
f0 = int(64.8 * SR)
f1 = N
mix[f0:f1] *= (np.linspace(1, 0, f1 - f0) ** 1.8)[:, None]

pcm = np.int16(np.clip(mix, -1, 1) * 32767)
out = os.path.join(HERE, 'audio_v3.wav')
with wave.open(out, 'wb') as w:
    w.setnchannels(2)
    w.setsampwidth(2)
    w.setframerate(SR)
    w.writeframes(pcm.tobytes())
print('wrote', out, 'peak', round(float(np.max(np.abs(mix))), 3), 'dur', T)