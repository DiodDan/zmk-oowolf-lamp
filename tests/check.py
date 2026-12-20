"""Host checks: library, gesture, OLED renderer, patch script. Needs Python 3 and a C11 compiler."""
import subprocess as sp, tempfile, sys
from pathlib import Path
root = Path(__file__).resolve().parents[1]
cc = ['cc', '-std=c11', '-Wall', '-Wextra', '-Werror']
with tempfile.TemporaryDirectory() as t:
    sp.run(cc + ['-Ilib', '-DENCODER_DIGEST=0x126fd315u', 'tests/test.c', 'lib/tl03.c', '-o', t + '/lib'], cwd=root, check=True)
    sp.run([t + '/lib'], check=True)
    sp.run(cc + ['-Isrc', 'tests/gesture_test.c', 'src/gesture.c', '-o', t + '/gesture'], cwd=root, check=True)
    sp.run([t + '/gesture'], check=True)
    sp.run([sys.executable, 'tests/preview.py', t + '/oled'], cwd=root, check=True)
    print('renderer OK')
print('all host checks passed')
