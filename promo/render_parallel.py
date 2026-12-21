"""Parallel segment renderer for the GEngine 4.0 trailer.

Splits 180 s into N contiguous chunks, renders each in its own Python
process (frames are a pure function of time, so chunk boundaries are
exact), then concatenates the H.264 segments losslessly.
"""
import os, subprocess, sys, time, shutil

HERE = os.path.dirname(os.path.abspath(__file__))
SCRIPT = os.path.join(HERE, 'render_trailer.py')
SEG_DIR = os.path.join(HERE, 'segments')
LOG_DIR = os.path.join(HERE, 'logs')
OUT = os.path.join(HERE, 'GEngine-4.0-trailer-raw.mp4')
FF = r'C:\Users\zhu\AppData\Local\DoubaoWork\User Data\sandbox_runtime\bases\443d029cf52a32ab98529bf54f395ce1\python\Lib\site-packages\imageio_ffmpeg\binaries\ffmpeg-win-x86_64-v9.0.2.exe'

SEGMENTS = [(0, 30), (30, 60), (60, 90), (90, 120), (120, 150), (150, 180)]

def main():
    os.makedirs(SEG_DIR, exist_ok=True)
    os.makedirs(LOG_DIR, exist_ok=True)
    seg_files = []
    procs = []
    t0 = time.time()
    for i, (a, b) in enumerate(SEGMENTS):
        out = os.path.join(SEG_DIR, f'seg_{i}.mp4')
        seg_files.append(out)
        log = open(os.path.join(LOG_DIR, f'seg_{i}.log'), 'w', encoding='utf-8')
        cmd = [sys.executable, SCRIPT, '--render', '--start', str(a), '--end', str(b), '--out', out]
        env = dict(os.environ)
        env['PYTHONUNBUFFERED'] = '1'
        p = subprocess.Popen(cmd, stdout=log, stderr=subprocess.STDOUT, env=env)
        procs.append((p, log, out))
        print(f'started segment {i}: {a}-{b}s -> {out}', flush=True)
    ok = True
    for i, (p, log, out) in enumerate(procs):
        rc = p.wait()
        log.close()
        sz = os.path.getsize(out) if os.path.exists(out) else 0
        print(f'segment {i} exited rc={rc} size={sz} elapsed={time.time()-t0:.0f}s', flush=True)
        if rc != 0 or sz < 10000:
            ok = False
            tail = open(os.path.join(LOG_DIR, f'seg_{i}.log'), encoding='utf-8', errors='replace').read()[-1500:]
            print(f'--- seg {i} log tail ---\n{tail}', flush=True)
    if not ok:
        print('RENDER FAILED', flush=True)
        sys.exit(1)
    lst = os.path.join(SEG_DIR, 'concat.txt')
    with open(lst, 'w', encoding='utf-8') as f:
        for s in seg_files:
            f.write(f"file '{s.replace(chr(92), '/')}'\n")
    cmd = [FF, '-y', '-f', 'concat', '-safe', '0', '-i', lst, '-c', 'copy', '-movflags', '+faststart', OUT]
    r = subprocess.run(cmd, capture_output=True, text=True)
    print('concat rc', r.returncode, r.stderr[-600:], flush=True)
    print('RAW:', OUT, os.path.getsize(OUT) if os.path.exists(OUT) else 'MISSING', f'total {time.time()-t0:.0f}s', flush=True)

if __name__ == '__main__':
    main()