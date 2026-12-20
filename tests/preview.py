"""Render tests/preview.c frames to PNG files (2x scale, OLED-like colours)."""
import subprocess as sp, sys, tempfile, zlib, struct
from pathlib import Path
root = Path(__file__).resolve().parents[1]
out = Path(sys.argv[1] if len(sys.argv) > 1 else root / 'docs/oled')
out.mkdir(parents=True, exist_ok=True)
with tempfile.TemporaryDirectory() as t:
    exe = t + '/preview'
    sp.run(['cc', '-std=c11', '-Wall', '-Wextra', '-Werror', '-Isrc', 'tests/preview.c',
            'src/hint_render.c', 'src/font.c', '-o', exe], cwd=root, check=True)
    lines = sp.check_output([exe]).decode().splitlines()
def png(path, rows, scale=3):
    h = len(rows) * scale; w = len(rows[0]) * scale
    raw = b''
    for r in rows:
        line = b''.join((b'\x9f\xe8\xff' if c == '1' else b'\x08\x0c\x14') * scale for c in r)
        raw += (b'\x00' + line) * scale
    def chunk(k, d): return struct.pack('>I', len(d)) + k + d + struct.pack('>I', zlib.crc32(k + d))
    path.write_bytes(b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR', struct.pack('>IIBBBBB', w, h, 8, 2, 0, 0, 0))
                     + chunk(b'IDAT', zlib.compress(raw, 9)) + chunk(b'IEND', b''))
i = 0
while i < len(lines):
    _, name, w, h = lines[i].split(); h = int(h)
    png(out / f'{name}.png', lines[i + 1:i + 1 + h]); i += 1 + h
print('wrote', out)
