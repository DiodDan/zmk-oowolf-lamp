# zmk-oowolf-lamp

[![CI](https://github.com/DiodDan/zmk-oowolf-lamp/actions/workflows/ci.yml/badge.svg)](https://github.com/DiodDan/zmk-oowolf-lamp/actions/workflows/ci.yml)
[![Release](https://img.shields.io/github/v/tag/DiodDan/zmk-oowolf-lamp?label=release)](https://github.com/DiodDan/zmk-oowolf-lamp/tags)
![ZMK v0.3](https://img.shields.io/badge/ZMK-v0.3-blue)
[![License: MIT](https://img.shields.io/badge/license-MIT-green)](LICENSE)

**Control an OOWOLF TL03 / TL03R monitor light bar from a ZMK keyboard: no remote, no computer, no extra hardware.**

Double-tap Raise and hold. The right half turns into the lamp's remote, and its OLED shows which key does what. Power, brightness, front and rear light, pairing and unpairing all work from the keyboard. The keyboard's own Bluetooth radio sends the commands, sharing the radio with the link between the two halves.

<p align="center">
  <img src="docs/oled/anim-brightness.gif" height="300" alt="Holding I: the sun turns and chevrons stream up">
  <img src="docs/oled/anim-light.gif" height="300" alt="Holding J: a ring fills until the front light toggles">
  <img src="docs/oled/anim-pair.gif" height="300" alt="Holding O: countdown, sending, done">
  <img src="docs/oled/guide@6x.png" height="300" alt="The key guide at 6x, one square per OLED pixel">
</p>

> [!NOTE]
> Unofficial project, not affiliated with or endorsed by OOWOLF. The radio protocol was worked out from recordings of the author's own remote, for compatibility. Use at your own risk.

[Русская версия](README.ru.md)

## Contents

- [What you need](#what-you-need)
- [Setup](#setup)
- [Controls](#controls)
- [Pairing with your lamp](#pairing-with-your-lamp)
- [The screen](#the-screen)
- [Configuration](#configuration)
- [How it works](#how-it-works)
- [Flashing and rollback](#flashing-and-rollback)
- [Development](#development)
- [Status and limits](#status-and-limits)

## What you need

| | |
|---|---|
| Lamp | OOWOLF TL03 or TL03R monitor light bar with the 2.4 GHz wireless remote. Front light with colour temperature, rear ambient light, stepless brightness |
| Keyboard | Split ZMK keyboard on **nice!nano v2** (nRF52840). The reference is a 42-key Corne v3. The lamp runs on the peripheral (right) half; the central half is not changed |
| Firmware | ZMK **v0.3.0** with its Zephyr fork `v3.5.0+zmk-fixes`. Other versions are refused at build time |
| Screen (optional) | SSD1306 128×32 OLED on the right half. Without a screen the lamp still works |
| Build | GitHub Actions in your `zmk-config` repository. No local toolchain needed |

## Setup

These steps are for a Corne. For another keyboard, change the key positions in step 2.

**1. Add the module** to `config/west.yml`, next to `zmk`. ZMK must stay on `v0.3`:

```yaml
manifest:
  defaults:
    revision: v0.3
  remotes:
    - name: zmkfirmware
      url-base: https://github.com/zmkfirmware
    - name: oowolf
      url-base: https://github.com/DiodDan
  projects:
    - name: zmk
      remote: zmkfirmware
      import: app/west.yml
    - name: zmk-oowolf-lamp
      remote: oowolf
      revision: v0.3.2
  self:
    path: config
```

**2. Map the keys.** Copy [examples/corne/config/oowolf_lamp.dtsi](examples/corne/config/oowolf_lamp.dtsi) to `config/` and include it in your keymap, after the other includes:

```c
#include "oowolf_lamp.dtsi"
```

This file is the only place where lamp keys are defined: the trigger key, each key's position and command, and the letter shown on screen. Positions are keymap indices (0 is the top-left key of the left half). The keys must be on the right half.

**3. Turn it on for the right half** in `config/corne_right.conf` ([example](examples/corne/config/corne_right.conf)):

```ini
CONFIG_ZMK_OOWOLF_LAMP=y
CONFIG_ZMK_OOWOLF_HINTS=y
CONFIG_ZMK_OOWOLF_SERVICE=y
```

**4. Use the module's build workflow.** Replace `.github/workflows/build.yml` with:

```yaml
name: Build ZMK firmware
on: [push, pull_request, workflow_dispatch]
jobs:
  build:
    uses: DiodDan/zmk-oowolf-lamp/.github/workflows/build-user-config.yml@v0.3.2
```

It is ZMK's own v0.3 workflow with one extra step that adds three hooks to ZMK before compiling (see [How it works](#how-it-works)). It takes the same inputs (`build_matrix_path`, `config_path`, `archive_name`).

**5. Build and flash.** Push, wait for Actions, download the `firmware` archive, and flash `corne_right-nice_nano_v2-zmk.uf2` to the right half. See [Flashing and rollback](#flashing-and-rollback).

**6. Pair the lamp** once, see [Pairing with your lamp](#pairing-with-your-lamp).

## Controls

**Enter lamp mode:** tap Raise (shorter than 230 ms), then press it again within 330 ms and keep holding. Lamp mode lasts while Raise is held. A single Raise press and a normal hold still switch to your Raise layer as before. Any other key between the two presses cancels.

| Key (Corne example) | Tap | Hold |
|---|---|---|
| **P** | Power on / off | — |
| **I** | One step brighter | Brighter smoothly while held |
| **K** | One step dimmer | Dimmer smoothly while held |
| **J** | Next front light colour temperature | After 1–2 s, front light on / off |
| **L** | Next rear light colour | After 1–2 s, rear light on / off |
| **O** | — | Pair, hold 9 s |
| **Y** | — | Unpair, hold 13 s |

In lamp mode these keys do not reach the computer, including their release, even if you let go of Raise first. A key that was already down when you entered the mode is released normally. All other keys keep working. Sleep or a lost link between the halves cancels any command that is still being sent.

Any lamp command can also go on an ordinary key with the `&lamp` behavior, for example `&lamp OOWOLF_POWER` on a layer.

## Pairing with your lamp

The keyboard acts as a remote with its own identity. By default the identity comes from the nice!nano's factory chip ID: it is stable across builds, resets and battery changes, and differs from every other keyboard. Pair it once, like a new remote:

1. Cut power to the lamp for 10 seconds.
2. Power it on, then at once enter lamp mode and hold **O** for 9 seconds. The screen counts down, then shows the lamp sending.
3. The lamp flashes when it accepts the new remote. Your original remote keeps working.

To **unpair**: cut power for 10 seconds, enter lamp mode and hold **Y**, power the lamp on after 2 seconds, and keep holding for another 11 seconds.

If you release O or Y (or Raise) before the countdown ends, nothing is paired or unpaired. During the first seconds of a hold the lamp may still toggle its power (O) or rear light (Y), as the original remote does.

**Use an existing remote's identity instead:** set `CONFIG_ZMK_OOWOLF_PROFILE="xxxxxx"` (six hex digits) in your config. The keyboard then controls the lamp without pairing, as a copy of that remote. Unpairing will then unpair the original remote too. Keep this value out of public repositories.

## The screen

![All lamp-mode screens at 4x: guide, a pressed key, brightness up and down, front and rear light, pairing countdown, sending, done, cancelled](docs/oled/montage.png)

While lamp mode is held, the right OLED shows a guide drawn for a 32×128 portrait screen and turned to fit the 128×32 panel. It has four blocks: power; brightness; front and rear light; pairing. The pulses under J/L are the legend: a short press changes the colour, a long press switches the light on or off. The key you press lights up.

Holding a key opens its own screen. Brightness shows a turning sun and chevrons moving up or down. A light key shows a ring that fills until the light toggles. Pairing shows a ring with a countdown to the special packet, a lamp while it sends, then ✓, or ✗ if you let go early. Screens cross-fade in 0.2 s. The screen updates every 40 ms while something moves and not at all otherwise.

The lamp sends nothing back, so the screen shows only what was sent, never whether the lamp received it. Check the lamp itself.

## Configuration

Kconfig, in the right half's `.conf`:

| Option | Default | |
|---|---|---|
| `CONFIG_ZMK_OOWOLF_LAMP` | n | Enable the lamp on this half |
| `CONFIG_ZMK_OOWOLF_HINTS` | y | Show the guide and key screens on the OLED |
| `CONFIG_ZMK_OOWOLF_HINTS_ROTATE_270` | n | Turn the guide the other way if it is upside down |
| `CONFIG_ZMK_OOWOLF_SERVICE` | n | Allow the pair and unpair keys. Without it, a dtsi with O/Y does not build |
| `CONFIG_ZMK_OOWOLF_PROFILE` | `""` | Remote identity, six hex digits. Empty: derived from the chip ID |
| `CONFIG_ZMK_OOWOLF_TAP_MS` | 230 | Longest first tap of the trigger key |
| `CONFIG_ZMK_OOWOLF_DOUBLE_MS` | 330 | Longest gap before the second press |
| `CONFIG_ZMK_OOWOLF_TX_DBM` | 8 | Lamp transmit power, dBm. Bluetooth power is not changed |

Devicetree (`oowolf_lamp.dtsi`):

```c
oowolf_lamp {
    compatible = "oowolf,tl03-lamp";
    trigger-key-position = <40>;  /* key that enters lamp mode */
    power { key-position = <10>; command = <OOWOLF_POWER>; key-label = "P"; };
    /* ...one child per key: OOWOLF_BRIGHTER, _DIMMER, _FRONT, _REAR, _PAIR, _UNPAIR */
};
```

Two keys on the same position are a build error. The guide follows this table, so if you move a key or change its `key-label`, the screen changes with it. If you remap keys in ZMK Studio, the lamp still follows the physical positions from this file.

## How it works

The remote sends short packets on a fixed 2.4 GHz channel (2419 MHz, GFSK 1 Mbit/s). Each packet carries the remote's identity, the button, and two counters. Every press is repeated dozens of times over ~0.6 s so the lamp catches it. The nRF52840 radio can produce exactly this signal, so the keyboard needs no extra chip.

The right half uses its one radio both for the lamp and for its Bluetooth link to the left half. After each Bluetooth event, once the controller has stopped the radio, the module sends at most one lamp packet and restores the radio. While a command runs, the half attends every Bluetooth event so that these gaps come every ~7.5 ms. Bluetooth is never interrupted.

ZMK has no hooks for this, so the build workflow adds three calls to ZMK and Zephyr sources before compiling. The patch is checked against the exact revisions, safe to run twice, and left out of builds that do not enable the module.

Details, the packet layout and timing tables are in [docs/protocol.md](docs/protocol.md).

## Flashing and rollback

1. Connect the right half over USB and double-press its reset button. A drive named `NICENANO` appears.
2. Copy the `.uf2` file onto it. The half restarts with the new firmware.

To go back, do the same with your previous right-half `.uf2`. Keyboard settings and Bluetooth pairings are kept, and no settings reset is needed. The module never touches the bootloader.

## Development

```
lib/            TL03 packet encoder and repeat schedule (plain C11), nRF52840 transmitter
src/            ZMK glue: lamp.c (radio, keys), gesture.c (lamp mode), hints.c + hint_render.c (screens)
dts/, include/  Devicetree bindings and command constants
scripts/        oowolf_patch.py (build hooks), make_font.py (OLED font)
examples/corne/ A complete zmk-config for a Corne
tests/          Host tests and screen previews
docs/           Protocol notes and screen images
```

```sh
python3 tests/check.py           # encoder, gestures, renderer; needs Python 3 and a C compiler
python3 tests/preview.py         # every screen and animation into build/oled (GIFs need ffmpeg)
python3 tests/preview.py --docs  # refresh the images in docs/oled
```

CI runs the host tests and builds the example for the right half, the left half, without a display, and with the module off. It also checks that a wrong ZMK revision and a missing hook are refused, that the patch can run twice, and that no private identity is in the repository.

## Status and limits

- Early release. The radio timing and key handling come from a firmware that was verified on the author's Corne and lamp; this packaged module is built and tested in CI and is being tried on hardware now. Reports from other lamps are welcome.
- Only ZMK v0.3.0 with its Zephyr fork, nRF52840, and the peripheral half of a split keyboard. Other boards and versions are not supported yet.
- Only one OLED layout (128×32, shown in portrait).
- The lamp sends no feedback, so nothing can confirm that a command arrived.

## License

[MIT](LICENSE). OOWOLF is a trademark of its owner and is used here only to name the compatible lamp.
