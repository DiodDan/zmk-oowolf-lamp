# How the lamp's remote talks

These are notes on the OOWOLF TL03 / TL03R wireless remote. They come from recordings of one owner's remote, decoded for compatibility. They are not official, and some fields are still unknown. [lib/tl03.c](../lib/tl03.c) holds the code. Its host tests check it against 6,089 recorded packet windows.

## Radio

| | |
|---|---|
| Frequency | 2419 MHz, one fixed channel |
| Modulation | GFSK, 1 Mbit/s (nRF52 `Ble_1Mbit` mode) |
| Transmit power | +8 dBm (`CONFIG_ZMK_OOWOLF_TX_DBM`) |
| Framing | 20 bytes on air. The radio sends the first four, `23 BC 2A 08`, as its address. EasyDMA sends the other 16. No hardware CRC, no whitening |
| Bit order | Least significant bit first in every byte |

The lamp never answers. A remote, and therefore this module, cannot tell whether the lamp heard a command. That is why the screen only shows what was sent.

## Packet

The payload holds 14 bytes. Each byte is bit-reversed and XORed with a fixed mask, then a CRC-16 (polynomial 0x1021) follows. Decoded, the bytes are:

| Byte | Meaning |
|---|---|
| 0–5 | Constant preamble |
| 6–8 | Remote identity (the "profile"). Byte 8 is 1 for every remote seen so far |
| 9 | Type: 15 for a normal button, 0 for pairing and unpairing |
| 10 | Button: 1 brighter, 2 power, 3 dimmer, 4 front light, 5 rear light. In service packets, 3 means pair and 4 means unpair |
| 11 | Press counter. It goes up when the same button is pressed again within about 0.6 s, so the lamp can tell a double tap from a repeat |
| 12 | Event counter. It goes up on every new press and wraps 255 → 0 |
| 13 | Sum of bytes 5–12, modulo 256 |

The lamp accepts a remote's identity once it has been paired. Two remotes with different identities can drive the same lamp.

## Timing

A remote does not send a packet once. It repeats each packet many times, so the lamp catches one even with interference:

| Action | On air |
|---|---|
| Tap | Up to 55 copies in about 0.62 s: groups of three, one group every ~34 ms |
| Hold (brightness, light) | A new event number every ~200 ms. Brightness continues for up to 40 groups, light for up to 16. On release, the last group is finished |
| Pair | After 0.3 s, 15 power groups. At 3.3 s the special packet `00 03` starts, three series of 87 copies |
| Unpair | After 0.3 s, 40 rear-light groups. At 8.27 s the special packet `00 04` starts, up to five series |

Because of these pre-runs, holding the pairing key for 0.3 s can toggle the power, and holding the unpairing key can toggle the rear light, even when the lamp is not waiting to pair. Releasing the key before the special packet starts cancels the procedure.

## Sharing the radio with Bluetooth

The nRF52840 has one radio, and on a split keyboard the right half keeps a Bluetooth link to the left half. The module never interrupts Bluetooth. Instead it uses the gap after every Bluetooth event:

1. The Bluetooth controller finishes a connection event and stops the radio. The high-frequency clock is still on.
2. If a lamp command is active, the module sends at most one lamp packet. It then restores the RADIO, PPI and interrupt registers.
3. While a command is active, the half attends every connection event instead of skipping events by slave latency. That keeps the gaps ~7.5 ms apart, enough for the repeat schedule above.

ZMK v0.3 and its Zephyr fork have no hook for steps 2 and 3, and no hook to see key presses on the peripheral half before they go to the central. So [scripts/oowolf_patch.py](../scripts/oowolf_patch.py) adds three calls before the build, each wrapped in `#if defined(CONFIG_ZMK_OOWOLF_LAMP)`:

| File | Call | Purpose |
|---|---|---|
| `zmk/app/src/split/peripheral.c` | `zmk_oowolf_lamp_key()` | Sees key positions, takes lamp-mode keys out of the stream |
| `zephyr/subsys/bluetooth/controller/ll_sw/nordic/lll/lll.c` | `zmk_oowolf_lamp_radio_slot()` | Sends one packet after each Bluetooth event |
| `zephyr/subsys/bluetooth/controller/ll_sw/ull_conn.c` | `zmk_oowolf_lamp_busy()` | Turns off latency skipping while a command runs |

The script checks the ZMK and Zephyr revisions and the surrounding code. Running it twice changes nothing, and for a build without the module (the left half) it restores the original files. If the module is enabled but a call is missing, CMake stops the build with a message that says what to do.
