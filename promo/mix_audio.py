"""Mix GEngine trailer soundtrack: music bed + ducked narration, mux into mp4."""
import os, subprocess, sys

HERE = os.path.dirname(os.path.abspath(__file__))
AUD = os.path.join(HERE, 'audio')
RAW = os.path.join(HERE, 'GEngine-4.0-trailer-raw.mp4')
FINAL = sys.argv[1] if len(sys.argv) > 1 else os.path.join(HERE, 'GEngine-4.0-Official-Trailer.mp4')
FF = r'C:\Users\zhu\AppData\Local\DoubaoWork\User Data\sandbox_runtime\bases\443d029cf52a32ab98529bf54f395ce1\python\Lib\site-packages\imageio_ffmpeg\binaries\ffmpeg-win-x86_64-v9.0.2.exe'

# (file, start seconds)
VO = [
    ('v1.wav', 9.6,  '每个世界，都始于一个念头。现在，把想象交给 GEngine 4.1。'),
    ('v2.wav', 26.2, 'VeeStudio 出品。轻量、开源，2D 与 3D 一体化的游戏引擎。'),
    ('v3.wav', 56.2, '动画编辑器、音效创作、瓦片地图、实时光照与 3D 物理，五项全新创作力，一次到位。'),
    ('v4.wav', 99.6, '从《晶石地牢》的像素肉鸽，到《晶核突围》的 3D 射击，完整流程，全部由你亲手掌控。'),
    ('v5.wav', 125.5, '把 AI 放到离代码最近的地方。Ctrl 加 K 行内改写，MCP 实时对话与状态，支持任意 STDIO 或 HTTP 客户端。'),
    ('v6.wav', 138.8, 'GEngine CLI 与线程级追踪，把每一毫秒，都看得清清楚楚。'),
    ('v7.wav', 154.0, '一个引擎，两个世界。从像素到三维，从第一行代码，到第一个世界。'),
    ('v8.wav', 169.6, 'GEngine 4.1，创作，自由发生。现已开放下载。'),
]

def build_audio_filter():
    parts = []
    parts.append('[0:a]aresample=44100,volume=0.52,afade=t=in:st=0:d=2.2,afade=t=out:st=176.0:d=4.0,atrim=0:180,asetpts=PTS-STARTPTS[mus]')
    for i, (fn, st, _) in enumerate(VO):
        idx = i + 1
        d = int(round(st * 1000))
        parts.append(f'[{idx}:a]aresample=44100,aformat=channel_layouts=stereo,volume=0.95,adelay={d}|{d},apad=whole_dur=180,atrim=0:180[n{i}]')
    parts.append(''.join(f'[n{i}]' for i in range(len(VO))) + f'amix=inputs={len(VO)}:normalize=0:duration=longest,atrim=0:180[nar]')
    parts.append('[nar]asplit=2[nar1][nar2]')
    parts.append('[mus][nar2]sidechaincompress=threshold=0.012:ratio=6:attack=40:release=420:makeup=1[musduck]')
    parts.append('[musduck][nar1]amix=inputs=2:normalize=0:duration=first,alimiter=limit=0.94,loudnorm=I=-14.5:TP=-1.2:LRA=11[aout]')
    return ';'.join(parts)

def main():
    script = os.path.join(HERE, 'logs', 'mix_filter.txt')
    os.makedirs(os.path.dirname(script), exist_ok=True)
    with open(script, 'w', encoding='utf-8') as f:
        f.write(build_audio_filter())
    inputs = ['-i', os.path.join(AUD, 'music.m4a')]
    for fn, _, _ in VO:
        inputs += ['-i', os.path.join(AUD, fn)]
    if os.path.exists(RAW):
        inputs += ['-i', RAW]
        map_args = ['-map', '9:v:0', '-map', '[aout]', '-c:v', 'copy']
    else:
        map_args = ['-map', '[aout]', '-vn']
    cmd = [FF, '-y'] + inputs + [
        '-filter_complex', build_audio_filter(),
    ] + map_args + [
        '-c:a', 'aac', '-b:a', '192k', '-ar', '44100',
        '-t', '180', '-movflags', '+faststart', FINAL,
    ]
    print(' '.join(cmd[:6]), '...')
    r = subprocess.run(cmd, capture_output=True, text=True, encoding='utf-8', errors='replace')
    print('rc', r.returncode)
    print(r.stderr[-1800:])
    if r.returncode == 0:
        print('OUT', FINAL, os.path.getsize(FINAL))

if __name__ == '__main__':
    main()