#!/usr/bin/env python3
"""Add the three zmk-oowolf-lamp call sites to a west workspace before a build.

The lamp transmits in the gaps of the BLE connection of the peripheral half.
ZMK and the Zephyr BLE controller offer no supported hook for that, so this
script inserts guarded calls into a disposable checkout (CI or a scratch
workspace):

  zmk/app/src/split/peripheral.c   key positions go to the lamp first
  zephyr/.../lll/lll.c             one radio slot after every BLE event
  zephyr/.../ull_conn.c            no skipped events while a command is sending

Every insertion is wrapped in `#if defined(CONFIG_ZMK_OOWOLF_LAMP)`, so a build
without the module compiles exactly as before. The script checks the
revisions and the surrounding code, is idempotent, and exits non-zero with an
explanation when anything does not match.

Usage:
  oowolf_patch.py --workspace . [--when-enabled --config config --shield "corne_right" --cmake-args "..."]
  oowolf_patch.py --workspace . --check     # report only
  oowolf_patch.py --workspace . --revert    # restore the original files (git)
"""
import argparse
import re
import subprocess
import sys
from pathlib import Path

MARK = 'ZMK_OOWOLF_LAMP_HOOK'
SUPPORTED = {
    # zmk commit -> zephyr commit (zmk v0.3.0 with zmkfirmware/zephyr v3.5.0+zmk-fixes)
    'edf5c0814fd3ea202e43aad2d68fd32e882a518c': 'dacab4875df72109b96cc8977547a0dc04875bcd',
}

PERIPHERAL = 'app/src/split/peripheral.c'
LLL = 'subsys/bluetooth/controller/ll_sw/nordic/lll/lll.c'
ULL_CONN = 'subsys/bluetooth/controller/ll_sw/ull_conn.c'

HOOKS = [
    ('zmk', PERIPHERAL,
     'if ((pos_ev = as_zmk_position_state_changed(eh)) != NULL) {\n',
     '#if defined(CONFIG_ZMK_OOWOLF_LAMP) /* ' + MARK + ' */\n'
     '        extern bool zmk_oowolf_lamp_key(uint32_t position, bool pressed, int64_t timestamp);\n'
     '        if (zmk_oowolf_lamp_key(pos_ev->position, pos_ev->state, pos_ev->timestamp)) {\n'
     '            return ZMK_EV_EVENT_BUBBLE;\n'
     '        }\n'
     '#endif\n',
     'after'),
    ('zephyr', LLL,
     '\tradio_tmr_stop();\n\tradio_stop();\n\n\terr = lll_hfclock_off();\n',
     '#if defined(CONFIG_ZMK_OOWOLF_LAMP) /* ' + MARK + ' */\n'
     '\t{\n'
     '\t\textern void zmk_oowolf_lamp_radio_slot(void);\n'
     '\t\tzmk_oowolf_lamp_radio_slot();\n'
     '\t}\n'
     '#endif\n',
     'before:\n\terr = lll_hfclock_off();\n'),
    ('zephyr', ULL_CONN,
     '\t\t\tif (ull_tx_q_peek(&conn->tx_q) ||\n'
     '\t\t\t    memq_peek(lll->memq_tx.head,\n'
     '\t\t\t\t      lll->memq_tx.tail, NULL)) {\n'
     '\t\t\t\tlll->latency_event = 0U;\n',
     None,  # handled below: a guarded extra condition
     'ull'),
]

ULL_OLD = ('\t\t\tif (ull_tx_q_peek(&conn->tx_q) ||\n'
           '\t\t\t    memq_peek(lll->memq_tx.head,\n'
           '\t\t\t\t      lll->memq_tx.tail, NULL)) {\n')
ULL_NEW = ('#if defined(CONFIG_ZMK_OOWOLF_LAMP) /* ' + MARK + ' */\n'
           '\t\t\textern bool zmk_oowolf_lamp_busy(void);\n'
           '\t\t\tif (zmk_oowolf_lamp_busy() ||\n'
           '\t\t\t    ull_tx_q_peek(&conn->tx_q) ||\n'
           '#else\n'
           '\t\t\tif (ull_tx_q_peek(&conn->tx_q) ||\n'
           '#endif\n'
           '\t\t\t    memq_peek(lll->memq_tx.head,\n'
           '\t\t\t\t      lll->memq_tx.tail, NULL)) {\n')


def fail(msg):
    print('zmk-oowolf-lamp: ' + msg, file=sys.stderr)
    sys.exit(2)


def git(repo, *args):
    try:
        return subprocess.check_output(['git', '-C', str(repo), *args], text=True,
                                       stderr=subprocess.DEVNULL).strip()
    except (subprocess.CalledProcessError, FileNotFoundError):
        return None


def enabled(config: Path, shields: str, cmake_args: str) -> bool:
    """True when this build turns the module on: a -DCONFIG_ZMK_OOWOLF_LAMP=y
    argument, or CONFIG_ZMK_OOWOLF_LAMP=y in config/<shield>.conf for a shield
    of this build. The shared <keyboard>.conf is not consulted on purpose."""
    on = re.compile(r'^\s*-?D?CONFIG_ZMK_OOWOLF_LAMP\s*=\s*y\s*$', re.M)
    if any(on.match(a) for a in (cmake_args or '').split()):
        return True
    for shield in (shields or '').split():
        f = config / f'{shield}.conf'
        if f.exists() and on.search(f.read_text()):
            return True
    return False


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('--workspace', default='.', type=Path)
    ap.add_argument('--zmk', type=Path, help='default: <workspace>/zmk')
    ap.add_argument('--zephyr', type=Path, help='default: <workspace>/zephyr')
    ap.add_argument('--check', action='store_true', help='verify only, change nothing')
    ap.add_argument('--revert', action='store_true', help='restore the three files from git')
    ap.add_argument('--when-enabled', action='store_true',
                    help='patch only if this build enables CONFIG_ZMK_OOWOLF_LAMP, else revert')
    ap.add_argument('--config', type=Path, default=Path('config'))
    ap.add_argument('--shield', default='')
    ap.add_argument('--cmake-args', default='')
    ap.add_argument('--allow-untested', action='store_true',
                    help='skip the revision check (anchors are still verified)')
    a = ap.parse_args()
    roots = {'zmk': a.zmk or a.workspace / 'zmk', 'zephyr': a.zephyr or a.workspace / 'zephyr'}

    files = {(k, rel): roots[k] / rel for k, rel, *_ in HOOKS}
    for (k, rel), p in files.items():
        if not p.exists():
            fail(f'{p} not found. Point --workspace at the west workspace (zmk/ and zephyr/).')

    def revert():
        for (k, rel), p in files.items():
            if MARK in p.read_text():
                if git(roots[k], 'checkout', '--', rel) is None:
                    fail(f'cannot restore {p} with git; reset the workspace')
                print(f'restored {rel}')

    if a.revert:
        revert()
        return
    if a.when_enabled and not enabled(a.config, a.shield, a.cmake_args):
        print(f'zmk-oowolf-lamp: not enabled for "{a.shield}", sources left unchanged')
        revert()
        return

    zmk_rev, zephyr_rev = git(roots['zmk'], 'rev-parse', 'HEAD'), git(roots['zephyr'], 'rev-parse', 'HEAD')
    if not a.allow_untested:
        if zmk_rev not in SUPPORTED:
            fail(f'ZMK revision {zmk_rev or "unknown"} is not supported. Tested: '
                 + ', '.join(SUPPORTED) + ' (ZMK v0.3.0). Pin zmk to v0.3 in config/west.yml '
                 'or pass --allow-untested to try anyway.')
        if zephyr_rev != SUPPORTED[zmk_rev]:
            fail(f'Zephyr revision {zephyr_rev or "unknown"} is not supported with ZMK {zmk_rev[:8]}. '
                 f'Expected {SUPPORTED[zmk_rev]}.')

    for k, rel, anchor, insert, where in HOOKS:
        p = files[(k, rel)]
        text = p.read_text()
        if MARK in text:
            print(f'{rel}: already patched')
            continue
        if where == 'ull':
            if text.count(ULL_OLD) != 1:
                fail(f'{rel}: expected code not found once; this version is not supported')
            new = text.replace(ULL_OLD, ULL_NEW)
        else:
            if text.count(anchor) != 1:
                fail(f'{rel}: expected code not found once; this version is not supported')
            if where == 'after':
                new = text.replace(anchor, anchor + insert)
            else:
                tail = where.split(':', 1)[1]
                new = text.replace(anchor, anchor.replace(tail, insert + tail))
        if a.check:
            print(f'{rel}: can be patched')
        else:
            p.write_text(new)
            print(f'{rel}: patched')


if __name__ == '__main__':
    main()
