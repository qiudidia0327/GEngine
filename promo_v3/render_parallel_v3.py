# -*- coding: utf-8 -*-
"""Render V3 in 6 parallel 11s chunks, concat, and mux the soundtrack."""
import os
import sys
import shutil
import subprocess
import time
import imageio_ffmpeg
from PIL import Image

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import make_v3

FFMPEG = imageio_ffmpeg.get_ffmpeg_exe()
SEG = os.path.join(HERE, 'segments')
os.makedirs(SEG, exist_ok=True)

N_CHUNKS = 6
chunk = make_v3.TOTAL / N_CHUNKS
procs = []
t0 = time.time()
for i in range(N_CHUNKS):
    s = i * chunk
    e = (i + 1) * chunk
    out = os.path.join(SEG, 'part_%d.mp4' % i)
    cmd = [sys.executable, os.path.join(HERE, 'make_v3.py'), '--render', out, str(s), str(e)]
    print('launch chunk %d: %.1f - %.1f' % (i, s, e), flush=True)
    procs.append(subprocess.Popen(cmd, cwd=HERE))

failed = []
for i, p in enumerate(procs):
    rc = p.wait()
    print('chunk %d done rc=%s elapsed %.1fs' % (i, rc, time.time() - t0), flush=True)
    if rc != 0:
        failed.append((i, rc))
if failed:
    raise SystemExit('chunks failed: %s' % failed)

list_path = os.path.join(SEG, 'list.txt')
with open(list_path, 'w', encoding='utf-8') as f:
    for i in range(N_CHUNKS):
        f.write("file 'part_%d.mp4'\n" % i)

raw = os.path.join(HERE, 'GEngine-4.1-Promo-V3-raw.mp4')
subprocess.check_call([FFMPEG, '-y', '-hide_banner', '-loglevel', 'error', '-f', 'concat', '-safe', '0',
                       '-i', list_path, '-c', 'copy', '-movflags', '+faststart', raw], cwd=HERE)

audio = os.path.join(HERE, 'audio_v3.wav')
if not os.path.exists(audio):
    subprocess.check_call([sys.executable, os.path.join(HERE, 'make_audio_v3.py')], cwd=HERE)

final = os.path.join(HERE, 'GEngine-4.1-Promo-V3.mp4')
subprocess.check_call([FFMPEG, '-y', '-hide_banner', '-loglevel', 'error', '-i', raw, '-i', audio,
                       '-map', '0:v:0', '-map', '1:a:0', '-c:v', 'copy', '-c:a', 'aac', '-b:a', '256k',
                       '-ar', '48000', '-t', '%.3f' % make_v3.TOTAL, '-movflags', '+faststart', final], cwd=HERE)
print('DONE %.1fs  raw=%s  final=%s (%.1f MB)' % (time.time() - t0, raw, final, os.path.getsize(final) / 1048576), flush=True)