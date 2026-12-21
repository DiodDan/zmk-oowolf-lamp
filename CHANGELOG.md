# Changelog

## v0.3.2
- MIT license.

## v0.3.1
- README rewritten (English and Russian), protocol notes in `docs/protocol.md`.
- Example config: build matrix added, versions bumped.
- `tests/preview.py` writes to `build/oled`; `--docs` refreshes the README images.

## v0.3.0
- Full remote replacement: O pairs and Y unpairs inside lamp mode.
- New OLED screens: geometric icons, smoothed letters, short/long pulse legend, progress rings, animated brightness, cross-fades.

## v0.2.0
- One lamp identity, derived from the chip ID unless `CONFIG_ZMK_OOWOLF_PROFILE` is set.
- `&lamp` behavior for keymap bindings. Vertical OLED guide.

## v0.1.1
- Build workflow passes CMake arguments that start with a dash.

## v0.1.0
- First release: TL03 encoder, radio sharing with BLE, lamp mode on double-tap Raise, OLED guide, build-time hooks for ZMK v0.3.
