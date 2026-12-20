"""Fail if the repository contains identifiers or files that must stay private:
real lamp identities, captured radio logs or firmware images."""
import re, sys, subprocess
from pathlib import Path
root = Path(__file__).resolve().parents[1]
try:
    files = subprocess.check_output(['git', 'ls-files'], cwd=root, text=True).split()
except Exception:
    files = [str(p.relative_to(root)) for p in root.rglob('*') if p.is_file() and '.git' not in p.parts]
bad = []
for name in files:
    if re.search(r'\.(uf2|hex|bin|elf|zip|npz|log|csv|fap)$', name):
        bad.append(f'{name}: binary, capture or log file')
        continue
    if not (root / name).exists():
        continue
    text = (root / name).read_text(errors="ignore")
    # A profile setting with a value must not be committed here.
    for m in re.finditer(r'CONFIG_ZMK_OOWOLF_PROFILE_[AB]="([0-9A-Fa-f]{6})"', text):
        bad.append(f'{name}: profile identity {m.group(0)}')
    if re.search(r'/Users/|C:\\\\Users\\\\|/home/[a-z]', text) and name != 'tests/no_private_data.py':
        bad.append(f'{name}: personal path')
if bad:
    print('\n'.join(bad)); sys.exit(1)
print('no private data found in', len(files), 'files')
