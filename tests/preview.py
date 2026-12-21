"""Render tests/preview.c frames: PNG at true size (1:1), 6x with a pixel grid, a montage,
and (when ffmpeg is installed) animated GIFs of the timelines."""
import shutil, subprocess as sp, sys, tempfile, zlib, struct
from pathlib import Path
root = Path(__file__).resolve().parents[1]
# python3 tests/preview.py [OUT]   all stills, montage and GIFs into OUT (default build/oled)
# python3 tests/preview.py --docs  only the images the README shows, into docs/oled
docs = '--docs' in sys.argv
args = [a for a in sys.argv[1:] if a != '--docs']
out = root / 'docs/oled' if docs else Path(args[0] if args else root / 'build/oled')
out.mkdir(parents=True, exist_ok=True)
with tempfile.TemporaryDirectory() as t:
    exe = t + '/preview'
    sp.run(['cc', '-std=c11', '-Wall', '-Wextra', '-Werror', '-Isrc', 'tests/preview.c',
            'src/hint_render.c', 'src/font.c', '-o', exe], cwd=root, check=True)
    lines = sp.check_output([exe]).decode().splitlines()
ON, OFF, GRID, BG = b'\xe8\xf4\xff', b'\x05\x08\x10', b'\x1a\x20\x2c', b'\x30\x30\x34'
def write(path, px):  # px: list of rows of 3-byte colours
    h, w = len(px), len(px[0])
    raw = b''.join(b'\x00' + b''.join(r) for r in px)
    def chunk(k, d): return struct.pack('>I', len(d)) + k + d + struct.pack('>I', zlib.crc32(k + d))
    path.write_bytes(b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR', struct.pack('>IIBBBBB', w, h, 8, 2, 0, 0, 0))
                     + chunk(b'IDAT', zlib.compress(raw, 9)) + chunk(b'IEND', b''))
def scaled(rows, k, grid):
    px = []
    for r in rows:
        for j in range(k):
            line = []
            for c in r:
                for i in range(k):
                    edge = grid and (i == k - 1 or j == k - 1)
                    line.append(GRID if edge and c == '0' else (ON if c == '1' else OFF))
            px.append(line)
    return px
frames = {}
i = 0
while i < len(lines):
    _, name, w, h = lines[i].split(); h = int(h)
    frames[name] = lines[i + 1:i + 1 + h]; i += 1 + h
stills = {n: r for n, r in frames.items() if not n.startswith('seq-')}
for name, rows in stills.items():
    if docs and name != 'guide':
        continue
    if not docs:
        write(out / f'{name}.png', scaled(rows, 1, False))
    write(out / f'{name}@6x.png', scaled(rows, 6, True))
def montage(names, path, k=4, gap=12):
    cols = [scaled(frames[n], k, False) for n in names]
    h = max(len(c) for c in cols)
    px = [[BG] * gap for _ in range(h + 2 * gap)]
    for c in cols:
        for y in range(h + 2 * gap):
            row = c[y - gap] if gap <= y < gap + len(c) else [BG] * len(c[0])
            px[y] += row + [BG] * gap
    write(path, px)
montage(['guide', 'tap-P', 'bright-up', 'bright-down', 'front-hold-1s', 'rear-hold-2s',
         'pair-2s-left', 'pair-sending', 'pair-done', 'unpair-cancel'], out / 'montage.png')
ffmpeg = shutil.which('ffmpeg')
stories = sorted({n.rsplit('-', 1)[0][4:] for n in frames if n.startswith('seq-')})
for story in stories:
    names = sorted(n for n in frames if n.startswith(f'seq-{story}-'))
    if not ffmpeg:
        continue
    with tempfile.TemporaryDirectory() as t:
        for i, n in enumerate(names):
            write(Path(t) / f'{i:04d}.png', scaled(frames[n], 4, False))
        sp.run([ffmpeg, '-loglevel', 'error', '-y', '-framerate', '25', '-i', f'{t}/%04d.png',
                '-vf', 'split[a][b];[a]palettegen=max_colors=4[p];[b][p]paletteuse',
                '-loop', '0', str(out / f'anim-{story}.gif')], check=True)
print('wrote', out)
