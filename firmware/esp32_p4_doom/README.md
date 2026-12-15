# esp32_p4_doom: Doom on a round display

Doom on one of the cluster's round ESP32-P4 screens. A bench toy, not part of the cluster: flashing it replaces the
gauge firmware on that board until you flash [`esp32_p4_display`](../esp32_p4_display/) back.

![Freedoom on the 800×800 panel, as the desktop preview draws it: title, menu, skill select, E1M1, walking, firing](../../assets/readme/doom_preview.jpg)

<sub>Rendered on a PC by [`tools/doom_preview`](../../tools/doom_preview/) from the same engine build and scaler, with
[Freedoom](https://freedoom.github.io/) Phase 1.</sub>

Overview of all the firmware: [`../README.md`](../README.md).

The cluster firmware has its own opt-in build with Doom on the center screen, played parked with the IR remote,
the console's knobs or a BLE gamepad, without giving up the gauges:
[`../esp32_p4_display/README.md`](../esp32_p4_display/README.md#doom-on-the-center-screen-opt-in).

## Status

Builds for both envs. The engine, the scaler and the menu / movement / fire inputs have been run on a PC through
[`tools/doom_preview`](../../tools/doom_preview/). **Not yet run on a board**: the panel bring-up, touch and TF card
code are the cluster's own (tested there), but this app's frame rate, the touch layout's feel and the flash-WAD
path have not been tried on hardware. No sound in this app (the display boards have no audio output). The cluster's
`-doom` build streams the sound effects to the audio card: `src/doom_sound.c`, built when `FEATURE_SOUND` is defined.

## What it does

| Part | Where |
| --- | --- |
| Engine | [doomgeneric](https://github.com/ozkl/doomgeneric) (Chocolate Doom based, GPL-2.0), fetched at a pinned commit by `scripts/doomgeneric.py` into `.pio/doomgeneric` on the first build; built with `CMAP256` at 320×200 |
| Panel | `create_tsps_display()` from [`esp32_p4_common`](../esp32_p4_common/), the same profiles as the gauge firmware |
| Picture | `src/doom_scale.c`: each frame's palette indices → RGB565, nearest-neighbour scaled into the DSI framebuffer. `FIT` (default) puts the whole frame inside the glass: 640×400 on the 800 panel (exactly 2×), 604×378 on the 720. `-DDOOM_SCALE_MODE=DOOM_SCALE_FILL` fills the glass's width and lets it cut the corners |
| Touch | `p4_touch.cpp` from [`esp32_p4_ui`](../esp32_p4_ui/) (GT911 / CST816), mapped in `src/doom_input.cpp` |
| IWAD | TF card root first, then the `wad` flash partition (`src/flash_wad.cpp`, a read-only VFS at `/flash`) |

## Build and flash

```bash
cd firmware/esp32_p4_doom
./flash.sh -e doom-waveshare3c4 --upload-port /dev/cu.usbmodem…     # 3.4" 800×800
./flash.sh -e doom-waveshare4c  --upload-port /dev/cu.usbmodem…     # 4" 720×720
```

`flash.sh` is the display firmware's script (local `.venv` with PlatformIO). The first build needs `git` and network
access to github.com to fetch doomgeneric.

| Env | Board | Panel | Serial | Flash for the IWAD |
| --- | --- | --- | --- | --- |
| `doom-waveshare3c4` | Waveshare ESP32-P4-WIFI6-Touch-LCD-3.4C | 800×800 SH8601 | UART0 (CH343 port) | 28 MB (`partitions_32mb.csv`) |
| `doom-waveshare4c` | Waveshare 4" (rev 3 P4) | 720×720 JD9365 | USB-Serial-JTAG | 12 MB (`partitions_16mb.csv`) |

Both use their own partition tables (4 MB app + the `wad` data partition), so after Doom, flash the gauge firmware
with `--erase-first` to get its own table back.

## The IWAD

Doom needs an IWAD, which this repository does not carry (`*.wad` is in `.gitignore`). Any of these work:

- **Freedoom** (free, BSD): `freedoom1.wad` (Doom 1 style) or `freedoom2.wad` from
  [freedoom.github.io](https://freedoom.github.io/). 28 MB each: TF card on the 4", card or flash on the 3.4C.
- **Shareware Doom**: `doom1.wad` (4 MB), freely distributable unmodified.
- Your own `doom.wad`, `doom2.wad`, `plutonia.wad`, `tnt.wad`.

**TF card** (3.4C has the slot): copy the file to the card's root. The first of `doom2.wad`, `plutonia.wad`, `tnt.wad`,
`doom.wad`, `doomu.wad`, `doom1.wad`, `freedoom2.wad`, `freedoom1.wad`, `freedm.wad` found is played.

**Flash** (no card needed), after flashing the firmware once:

```bash
./upload_wad.sh -e doom-waveshare3c4 --port /dev/cu.usbmodem… doom1.wad
```

It writes the file at 0x410000 with PlatformIO's esptool and refuses a file larger than the partition. Flashing the
firmware again keeps it; `--erase-first` erases it. With neither, the screen says `NO IWAD`.

## Controls

**Touch** (one finger; the glass is a circle of radius R):

| Where | Action |
| --- | --- |
| Centre disc (inner quarter of R) | Tap: Enter + Use (menu select, doors, switches). Hold > 180 ms: fire while held |
| Anywhere else | D-pad by direction from the centre: up = forward, down = back, left / right = turn; diagonals press both. Also moves the menu cursor |
| Top of the rim (outer 14 %, within 35° of 12 o'clock) | Tap: Esc (menu) |

During the title and demo, any key opens the menu, so a tap anywhere starts things.

**Serial console** (115200; `pio device monitor -e doom-waveshare3c4`): a terminal sends no key-up, so a movement
key stays down 160 ms after its last character and the terminal's auto-repeat holds it.

| Key | Action | Key | Action |
| --- | --- | --- | --- |
| `w` / ↑ | Forward | `s` / ↓ | Back |
| `a` / ← | Turn left | `d` / → | Turn right |
| `q` / `e` | Strafe left / right | `r` | Run (toggle) |
| `f` | Fire | Space | Use |
| Enter | Menu select | Esc | Menu |
| Tab | Automap | `1`–`7`, `y`, `n` | Weapons, answers |

## Not done

- Saves and settings are not kept (the engine's config directory is `.`, which has no file system here). A TF card
  config directory would fix it.
- Sound here; music anywhere.
- The console's knobs over CAN as a controller; the second touch point (move and fire at once).

## License

The code in this directory is MIT like the rest of `firmware/`. doomgeneric is GPL-2.0 and is not stored in the
repository; the firmware image that links it is a combined work under GPL-2.0, so if you distribute a built
`firmware.bin`, distribute it under GPL-2.0 with its source (this directory plus doomgeneric at the commit in
`scripts/doomgeneric.py`). IWADs keep their own licenses.
