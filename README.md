# El Camino Dash

A modular, open hardware and firmware digital instrument cluster, built on a CAN bus and plug-in cards.

![The three round screens with the 60s theme: speedometer, tach and clock, and the fuel, oil, temperature and charge gauges](assets/readme/cluster_classic.jpg)

<sub>The 60s faces as drawn by the firmware's own gauge code (rendered on a PC with
[`tools/gauge_preview`](tools/gauge_preview/)).</sub>

The reference build is the dash of a **1964 Chevrolet El Camino**: three round touch screens sit where the original
gauges were, a main board behind them is shaped to that dash, and a small console works like the car's radio. But
only the main board knows which car it is in. Everything else (the screens, the sensor card, the audio card, the
radio, GPS, the LTE gateway, the console) is a node on one CAN bus that plugs into a **standard 2×15 card slot** or a
4-pin cable port. **Draw a main board for your own car, boat, kit car or bench, give it the same slots, and every card
in this repository plugs straight in.** Design a new card, and it adds its readings, alerts and settings pages to
the dash without a line of change to the screen firmware.

> **Status: work in progress.** The display, console and audio firmware run on bench hardware (Waveshare ESP32-P4
> round display boards, ESP32 dev kits). Nothing is installed in the car yet. Several cards exist as KiCad designs and
> as simulators in [`tools/`](tools/) but have not been built. Each README states what has and has not been tested
> on hardware. See [Status](#status).
>
> **Updated often; issues are not monitored, pull requests are welcome.** See [Contributing](#contributing).

## New here? Start here

In plain words: this project replaces a car's old gauges with round touch screens. The screens, a small "radio"
console and a handful of plug-in cards all talk to each other over one pair of wires (a **CAN bus**, the same kind
of network modern cars use). You do not need the car, or any custom circuit board, to try it.

A suggested path, easiest first:

1. **Look without buying anything.** Build the desktop preview and see the gauge faces on your computer
   ([See the gauges without hardware](#see-the-gauges-without-hardware)).
2. **Buy one screen and run the real firmware on it.** Get one Waveshare round display board (see
   [What to buy](#what-to-buy)), plug it into your computer with a USB-C cable and flash it
   ([Flash a screen](#flash-a-screen)).
3. **Fake the rest of the car.** Run [`tools/can_relay.py`](tools/can_relay.py) and the screen shows a simulated drive,
   with simulated radio, GPS and audio cards ([Run a bench without a main board](#run-a-bench-without-a-main-board)).
4. **Go further** when you are ready: more screens, the console, real cards, or a main board for your own vehicle
   ([`docs/hardware/main_board_guide.md`](docs/hardware/main_board_guide.md)).

### Words used in this repository

| Word | Meaning |
| --- | --- |
| **CAN bus** | A two-wire network that lets many small computers ("nodes") share messages. Every board here is a node |
| **Node number** | A board's address on the CAN bus. Cards get theirs automatically from the slot they sit in |
| **Main board** | The large circuit board behind the screens. It carries power, the bus and the card slots, but no processor |
| **Card / slot** | A small 80 × 60 mm board that plugs into a 2×15-pin socket (the slot) on the main board |
| **ESP32-P4, ESP32-S3, ESP32** | Microcontroller chips made by Espressif. The screens use the P4, the console the S3, the audio card the classic ESP32 |
| **Firmware / flashing** | The program that runs on a board, and the act of copying it onto the board |
| **PlatformIO** | The build tool that compiles the firmware and flashes it over USB |
| **LVGL** | The graphics library that draws the gauges |
| **I2S** | A digital audio connection; here a shared "audio rail" between cards |
| **KiCad** | Free circuit-board design software. Every board here is a KiCad project |
| **Gerbers / fab** | The files a PCB factory ("fab") needs to make a board. Each board keeps them in its `fab/` folder |
| **SMD / THT** | Surface-mount parts (tiny, soldered by machine) and through-hole parts (with legs, easy to solder by hand) |
| **Serial console** | A text window to a board over USB (115200 baud), for typing commands like `role left` |

## Contents

- [New here? Start here](#new-here-start-here)
- [A modular platform](#a-modular-platform)
- [What it does](#what-it-does)
- [System overview](#system-overview-the-el-camino-reference-build)
- [Hardware](#hardware)
- [Firmware](#firmware)
- [Repository layout](#repository-layout)
- [What to buy](#what-to-buy)
- [Getting started](#getting-started)
- [Firmware updates without USB](#firmware-updates-without-usb)
- [Tests](#tests)
- [Making the boards](#making-the-boards)
- [Documentation map](#documentation-map)
- [Status](#status)
- [History](#history)
- [Contributing](#contributing)
- [Safety](#safety)
- [License](#license)

## A modular platform

```mermaid
flowchart TB
  subgraph MB["Your main board, shaped for your dash"]
    direction LR
    PWR["Power, fuses,<br/>WAKE"]
    SCR["1 to 3<br/>screen headers"]
    BUS(["CAN bus,<br/>terminated at the ends"])
    SLOTS["1 to 6 card slots<br/>2x15"]
    PORT["Cable ports"]
  end
  subgraph CARDS["The cards, unchanged, from any project"]
    direction LR
    C1["Sensor"] ~~~ C2["Audio"] ~~~ C3["Radio"] ~~~ C4["GPS"] ~~~ C5["LTE"] ~~~ C6["Yours"]
  end
  MB ==>|"each slot: CAN, power, slot ID"| CARDS
  MB -->|cable port| CON["Console/radio"]
```

Every card gets CAN and power from its slot, takes its node number from the slot, and is found by discovery. None
needs configuration.

The platform is three agreements, each documented in full:

| Agreement | What it fixes | Document |
| --- | --- | --- |
| **The card slot** | A 2×15, 2.54 mm socket: power (5 V, 3.3 V, switched and constant 12 V, AUX 12 V), CAN, a slot-ID resistor, WAKE, dash-light and reverse levels, an I2S digital audio rail and an analog audio bus. 80 × 60 mm cards standing on edge | [`docs/hardware/main_board_guide.md`](docs/hardware/main_board_guide.md) (designing a main board), [`docs/hardware/accessory_ports.md`](docs/hardware/accessory_ports.md) (the slot spec) |
| **The CAN bus** | Classic CAN, 500 kbit/s, terminated only on the main board; node numbers from the slot (`0x14 + slot − 1`); IDs as `channel base + node` | [`docs/protocols/can_guide.md`](docs/protocols/can_guide.md) (the guide), [`docs/protocols/can_bus.md`](docs/protocols/can_bus.md) |
| **The channel protocol** | How a card announces itself and uses the dash: alerts, sensor readings, menu pages, input, sounds, discovery | [`docs/protocols/can_channels.md`](docs/protocols/can_channels.md) |

What that buys you:

- **A main board is cheap to redraw.** It has no microcontroller: just power, the bus, the slots, the screen headers
  and the vehicle connectors. [`BenchBoard/`](BenchBoard/) (100 × 100 mm, two slots, one screen) is a complete
  small example; [`DigiDash2/`](DigiDash2/) is the full El Camino board.
- **Cards need no configuration.** A card reads its slot from a resistor on the main board and takes its node number
  from it. Two identical cards never clash; moving a card just renumbers it.
- **The dash finds services by discovery.** Cards announce what they produce and consume; the screens find the audio
  sink, the GPS or the internet gateway from those announcements.
- **New cards extend the dash without firmware changes elsewhere.** A card that publishes a SENSOR reading gets it
  logged and shown; one that defines an ALERT gets a chime and a banner; one that describes UI items gets a page in
  the menu on the round screens and on the console.
- **Fewer screens or slots is fine.** One screen runs as the center; slots can be any subset of the six.
- **The sensor card is a card too.** If your car's senders, speed sensor or tach differ, change the sensor card
  (or calibrate it from the menu), not the main board.

Ideas for cards nobody has built yet: transmission or oil temperature, wideband O2, tire pressure, parking sensors
(PLAY a tick sound on the audio card), steering-wheel buttons (INPUT), a data logger, a voice assistant on the I2S rail.
`tools/cards_sim.py` already simulates several of them, so the dash side can be tried before the hardware exists.

## What it does

- **Gauges.** Speed, odometer and trip, tach, fuel, oil pressure, coolant temperature, battery voltage, charge lamp,
  efficiency. Vector faces (LVGL) scale to 720×720 and 800×800 panels. If sensor data stops for 400 ms the needles
  fall to rest and the face shows **NO DATA** rather than a false zero.
- **Themes.** 60s (black glass, chrome, cream numerals), 80s (digital dash: teal segments and bar graphs), Modern (flat,
  orange arcs), Fallout (green phosphor), Hellfire (1990s shooter pixel art), 70s (a 1970s German sports car), Hunter (a submarine's control room, all red at night),
  BTTF (the time machine: stainless steel, LED windows and a flux capacitor), KITT (a talking car's red LED dash) and Iron Man (the helmet display inside
  red and gold armour, with the arc reactor as the tachometer).
  Every theme shows the direction of travel from the GPS card.
  A long press on the center screen changes all three screens at once.

  ![The Modern and Fallout themes on all three screens](assets/readme/cluster_themes.jpg)
- **Sensors on CAN.** The sensor card reads the original senders, the speed sensor, the tach signal, ignition, battery
  and the alternator lamp, keeps the odometer in FRAM, and sends the readings on CAN. Calibration is done from the
  menu ([`docs/protocols/sensor_calibration.md`](docs/protocols/sensor_calibration.md)).
- **Audio and phone.** The audio card is a Bluetooth A2DP / AVRCP / HFP sink with two stereo DACs (front and rear), a
  microphone input, a 10-band equaliser, fader and balance. Now playing, album art and the call card appear on the
  screens; calls are answered from the console or the touch screen.
- **Radio head unit.** The console (ESP32-S3, 256×64 OLED, two RetroSound-style knobs, IR receiver) selects the
  source, tunes the radio, handles calls and pairing, and shows every card's settings page.
- **Accessory protocol.** Cards announce themselves and publish alerts, sensors, menu pages, input and sounds through a
  documented CAN channel protocol ([`docs/protocols/can_channels.md`](docs/protocols/can_channels.md)), so a new card
  can add a page to the menu without changing the screen firmware.
- **More.** GPS time and location with a POSIX time zone, a reversing camera on the center screen (TVP5150 decoder),
  per-screen touch menus, settings kept in NVS and on SD. The cluster never uses Wi-Fi, apart from the console's
  firmware-update hotspot, which you open by hand while the car is parked.
- **Firmware updates without USB.** New firmware for the screens, the console and the audio card goes in from a phone or a laptop
  with every board still in the dash: see [Firmware updates without USB](#firmware-updates-without-usb).

## System overview: the El Camino reference build

```mermaid
flowchart TB
  IN["Vehicle 12 V, senders, speed,<br/>tach, reversing camera"] --> MB
  subgraph MB["DigiDash main board, behind the screens"]
    direction LR
    PWR["Power, ignition / WAKE,<br/>reverse and dash-light sense"]
    VID["Video decoder<br/>TVP5150"]
    I2S(["I2S audio rail<br/>to every slot"])
  end
  MB --- BUS(["CAN bus, 500 kbit/s"])
  BUS --- SCREENS
  BUS --- SLOTS
  BUS ---|cable port| CON["Console/radio, node 0x13<br/>OLED, 2 knobs, IR"]
  BUS --- TAP["USB-CAN tap"]
  subgraph SCREENS["Three screens: ESP32-P4, one firmware image"]
    direction LR
    L["LEFT, J5, node 0x02<br/>speedometer"]
    C["CENTER, J1, node 0x01<br/>tach, clock, media,<br/>camera, GPS time"]
    R["RIGHT, J4, node 0x03<br/>fuel, oil, temp, charge"]
  end
  subgraph SLOTS["Six card slots, 2x15"]
    direction LR
    SC["Sensor card, node 0x04<br/>senders, speed, tach,<br/>odometer in FRAM"]
    AC["Audio card<br/>Bluetooth, DACs, mic, EQ,<br/>I2S clock master"]
    RC["Radio card<br/>Si4735 AM/FM, RDS"]
    GC["GPS card<br/>remote GPS puck"]
    LC["LTE card<br/>A7670G, or SIM7600 on rev C"]
  end
```

- **One CAN bus** (500 kbit/s, 11-bit IDs, terminated at the left and right screens) links everything. The cluster's
  own traffic (sensor frames, theme, settings, media, phone, console) is in
  [`docs/protocols/can_bus.md`](docs/protocols/can_bus.md); the accessory channel protocol that cards use is in
  [`docs/protocols/can_channels.md`](docs/protocols/can_channels.md).
- **The three screens run one firmware image.** Each reads its position from a strap on the main board's header
  (left to GND, right to 3.3 V, center open) and becomes the speedometer, the center screen or the right screen.
- **The center screen** owns the cluster settings, GPS time and location, the time zone, the camera and SD storage,
  and re-sends theme and settings to the others. Any screen can host the touch menu.
- **The sensor card is the source of truth** for readings and the odometer. A serial fallback (the original UART fan-out)
  can still feed the screens directly through a jumper.
- **The I2S rail** is a five-line digital audio bus to every slot. The audio card is its clock master; the radio and
  other cards ask for its return line before they send audio.

Pinouts, connectors and power are in [`docs/hardware/accessory_ports.md`](docs/hardware/accessory_ports.md) and
[`WIRING_PINOUT.md`](WIRING_PINOUT.md).

## Hardware

Every board is a KiCad 10 project generated by Python scripts in its `generate/` folder. The full list, with revision
history and status, is in [`HARDWARE.md`](HARDWARE.md).

| Board | What it is |
| --- | --- |
| [`DigiDash2/`](DigiDash2/) | Main board, rev 2: three screen headers, six card slots, power, video decoder, 4 layers, SMD assembled by the fab |
| [`DigiDash3/`](DigiDash3/) | Main board, rev 3: rev 2 with every part through-hole, 2 layers, for hand assembly |
| [`DigiDash/`](DigiDash/) | Main board, rev 1 (superseded): plug-in dev boards and accessory headers |
| [`SensorCard/`](SensorCard/) | Sensor card rev A: ATmega2560 + MCP2515 |
| [`SensorCard2/`](SensorCard2/) | Sensor card rev B: STM32G0B1 with built-in FDCAN, 2 layers |
| [`AudioCarrier/`](AudioCarrier/) | Audio card: ESP32-DevKitC-VE in sockets, 2× PCM5102A DAC, PCM1808 ADC + mic preamp, RCA outputs |
| [`RadioCard/`](RadioCard/), [`RadioCard2/`](RadioCard2/) | AM/FM radio card: Si4735 + STM32G0B1 (rev A, SMD) or a plug-in Si4737 module + PIC18F26Q83 (rev B, through-hole) |
| [`GPSCard/`](GPSCard/), [`GPSCard2/`](GPSCard2/) | GPS card: STM32G0B1 (rev A, SMD) or PIC18F26Q83 (rev B, through-hole) |
| [`LTECard/`](LTECard/), [`LTECard2/`](LTECard2/) | LTE gateway card: ESP32-S3 + SIMCom A7670G core board on a cable (rev B), or an A7670G / SIM7600 / other LTE board on a 12-pin header, 3.3 / 3.8 / 5 V and its I/O level set by jumpers (rev C) |
| [`AICard/`](AICard/) | AI voice card: ESP32-S3 front end + a Pi-header Linux compute module (speech, local and online models). Not ordered; the module's fit is provisional |
| [`ConsoleBoardRS/`](ConsoleBoardRS/) | Console/radio: ESP32-S3, SSD1322 OLED, RetroSound knobs on RJ9, IR receiver |
| [`ConsoleBoard/`](ConsoleBoard/) | Console/radio, earlier variant with keys and encoders on the board |
| [`BenchBoard/`](BenchBoard/) | Bench stand-in for the main board: two slots, one screen, a USB-CAN header |
| [`Panel/`](Panel/) | All current boards on one fab panel |
| [`Housing/`](Housing/) | Onshape FeatureScript for the cluster housing; a turn-signal indicator puck |

<table>
<tr>
<td width="50%"><img src="assets/readme/board_lte.png" alt="LTE card, 3D render"><br><sub><b>LTE card, rev C (LTECard2)</b>: ESP32-S3, AUX buck, level translators, the LTE board's cable header (J2)</sub></td>
<td width="50%"><img src="assets/readme/board_gps.png" alt="GPS card rev B, 3D render"><br><sub><b>GPS card rev B</b>: PIC18F26Q83, all through-hole</sub></td>
</tr>
<tr>
<td><img src="assets/readme/board_audio.png" alt="Audio card, 3D render"><br><sub><b>Audio card</b>: sockets for an ESP32-DevKitC, two DACs, ADC and mic preamp</sub></td>
<td><img src="assets/readme/board_main_slots.png" alt="DigiDash rev 2 main board, slot side"><br><sub><b>DigiDash rev 2 main board</b>, slot side: six card slots and the screen headers</sub></td>
</tr>
</table>

<sub>KiCad 3D renders of the generated boards (<code>kicad-cli pcb render</code>); build status per board is in <a href="HARDWARE.md">HARDWARE.md</a>.</sub>

Off-the-shelf parts: the screens are **Waveshare ESP32-P4-WIFI6-Touch-LCD-4C** (4", 720×720) on the left and right and
**-3.4C** (3.4", 800×800) in the center; they plug into the main board on 2×20 headers. Links are in
[What to buy](#what-to-buy).

## Firmware

PlatformIO projects under [`firmware/`](firmware/). Shared code is in libraries; every board runs the firmware that
ships (there are no separate bench builds). Details, gestures, console commands and panel targets:
[`firmware/README.md`](firmware/README.md).

| Directory | Runs on | What |
| --- | --- | --- |
| [`firmware/esp32_p4_display`](firmware/esp32_p4_display/) | All three screens (ESP32-P4) | One image; position from the strap |
| [`firmware/esp32_p4_ui`](firmware/esp32_p4_ui/) | library | LVGL screen layer, gauge faces, menu, media / phone / accessory pages, touch |
| [`firmware/esp32_p4_common`](firmware/esp32_p4_common/) | library | Sensor link, panel setup, cluster I2C, watchdog, boot splash |
| [`firmware/elc_can`](firmware/elc_can/) | library | CAN IDs, frame codecs, TWAI driver with heartbeat and bus-off recovery |
| [`firmware/esp32s3_console`](firmware/esp32s3_console/) | Console/radio (ESP32-S3) | Radio head unit UI on the OLED |
| [`firmware/esp32_classic_bt_audio`](firmware/esp32_classic_bt_audio/) | Audio card (classic ESP32) | Audio sink and Bluetooth bridge; builds [`arduino/sketches/esp32_audio_bridge`](arduino/sketches/) |
| [`firmware/sensor_card`](firmware/sensor_card/) | Sensor card rev A (ATmega2560) | Senders, speed, tach, odometer, calibration |
| [`firmware/sensor_card_stm32`](firmware/sensor_card_stm32/) | Sensor card rev B (STM32G0B1) | Port of rev A; same logic, new hardware layer |
| [`firmware/ai_card`](firmware/ai_card/) | AI voice card (ESP32-S3) | CAN node, rail audio, wake word, compute-module power, the assistant's allow-list |
| [`firmware/ai_agent`](firmware/ai_agent/) | AI card's compute module (Linux) | Speech to text, intents, on-board and online models, speech |
| [`firmware/gps_card_pic`](firmware/gps_card_pic/) | GPS card rev B (PIC18F26Q83) | Reads the GPS puck, sends position and time (host-tested, not run on a card) |
| [`firmware/radio_card_pic`](firmware/radio_card_pic/) | Radio card rev B (PIC18F26Q83) | Si4737 tuner, RDS, menu page, audio rail (host-tested, not run on a card) |
| [`firmware/pic_common`](firmware/pic_common/) | library | CAN driver and channel protocol shared by the PIC cards |
| [`firmware/esp32_p4_display_litmus`](firmware/esp32_p4_display_litmus/) | Any P4 panel | Panel bring-up test |
| [`firmware/esp32_p4_doom`](firmware/esp32_p4_doom/) | One round display | Doom (bench toy; doomgeneric, GPL-2.0, fetched at build time) |
| [`firmware/esp32_p4_display`](firmware/esp32_p4_display/#doom-on-the-center-screen-opt-in), env `display-waveshare3c4-doom` | Center display | Opt-in: the cluster firmware plus Doom, parked only, played with the IR remote, the console's knobs or a BLE gamepad (GPL-2.0 binary) |
| [`arduino/sketches/`](arduino/sketches/) | various | Rev 1 sensor pack (ATmega328P), the audio bridge source, older experiments |

The rev A radio and GPS cards (STM32), the LTE card and other cards do not have firmware yet. Their behaviour on CAN
is simulated by [`tools/can_relay.py`](tools/can_relay.py) and the `*_sim.py` modules next to it, so the screens can
be tried without them.

## Repository layout

```
el-camino-dash/
├── README.md               this file
├── HARDWARE.md             every board: lineage, status, how to regenerate and order
├── WIRING_PINOUT.md        vehicle harness and screen header pinouts
├── firmware/               PlatformIO firmware and shared libraries
├── arduino/                Arduino sketches and arduino-cli helpers (rev 1 sensor pack, audio bridge source)
├── docs/
│   ├── protocols/          wire formats: CAN bus, CAN channels, sensor UART, USB link, calibration, I2C
│   └── hardware/           specs and plans: accessory ports, cards, housing envelope, harnesses, costing
├── tools/                  bench relay and card simulators, gauge / console previews, fab export scripts
├── scripts/                asset export (boot splash to RGB565)
├── assets/                 boot splash and the original Classic gauge art (design reference)
├── <Board>/                one directory per KiCad board (see Hardware)
└── Housing/                enclosure CAD
```

Each directory has its own README.

## What to buy

Nothing is needed to read the code or run the desktop preview. To run the firmware on real hardware, start with one
screen. Prices and stock change; check the seller.

| Part | Used for | Where |
| --- | --- | --- |
| **Waveshare ESP32-P4-WIFI6-Touch-LCD-3.4C** (3.4", 800×800 round touch screen) | Center screen. **Buy this one first**: off the main board a screen starts as the center | [Product page](https://www.waveshare.com/esp32-p4-wifi6-touch-lcd-3.4c.htm) · [Wiki (pinout, drivers, demos)](https://www.waveshare.com/wiki/ESP32-P4-WIFI6-Touch-LCD-3.4C) |
| **Waveshare ESP32-P4-WIFI6-Touch-LCD-4C** (4", 720×720 round touch screen), ×2 | Left (speedometer) and right (fuel, oil, temperature) screens | [Product page](https://www.waveshare.com/esp32-p4-wifi6-touch-lcd-3.4c.htm?sku=31522) (the 4C is a version choice on the 3.4C page) · [Wiki](https://www.waveshare.com/wiki/ESP32-P4-WIFI6-Touch-LCD-4C) |
| USB-C data cable (one per board) | Flashing and the serial console. Charge-only cables do not work | Any |
| **ESP32-DevKitC-VE** (ESP32-WROVER-E) | The audio card's processor; also runs the audio firmware on its own on the bench | [Espressif](https://www.espressif.com/en/products/devkits/esp32-devkitc) |
| USB-CAN adapter (SocketCAN / slcan type) | Only for a real CAN bus: a main board, the BenchBoard or cards. Not needed for the USB bench in [`tools/can_relay.py`](tools/can_relay.py) | Any |
| Circuit boards from this repository | Main board, cards, console | Order from a PCB fab using each board's `fab/` folder; see [Making the boards](#making-the-boards) and [`HARDWARE.md`](HARDWARE.md) |

The 3.4C and the 4C need **different firmware builds** (`display-waveshare3c4` and `display-waveshare4c`). They look
alike, so label them.

## Getting started

### Prerequisites

- **Python 3** for the tools and generators ([python.org](https://www.python.org/downloads/); macOS and Linux usually
  have it already).
- **PlatformIO 6.1.18 or later** ([install](https://platformio.org/install)). You do not have to install it yourself:
  each `flash.sh` installs it into a local `.venv`. For a PlatformIO you installed yourself, add the builder's Python
  packages with `firmware/requirements-pio.txt` (see [`firmware/boards/README.md`](firmware/boards/README.md)).
  Platform and library versions are pinned in each `platformio.ini`.
- **A C++17 compiler** (Apple clang or gcc) for the host tests and the previews. On macOS, run
  `xcode-select --install`; on Debian or Ubuntu, `sudo apt install build-essential`.
- **KiCad 10** ([download](https://www.kicad.org/download/)), only to open or regenerate the boards.
- **Git**, to get the code: `git clone` this repository, then run the commands below from its top folder.

### See the gauges without hardware

The faces render on a desktop with the same code that runs on the screens:

```bash
cd firmware/esp32_p4_display && pio run -e display-waveshare3c4 && cd -   # once, to fetch LVGL
tools/gauge_preview/build.sh
python3 tools/gauge_preview/preview.py faces.png 0,1,0 2,1,0 1,1,0
```

The console's OLED has the same kind of preview in [`tools/console_preview/`](tools/console_preview/). See
[`tools/README.md`](tools/README.md).

### Flash a screen

Any Waveshare ESP32-P4 round display board will do. Pick the environment that matches the panel
(`display-waveshare3c4` = 3.4" 800×800, `display-waveshare4c` = 4" 720×720); never flash one panel's profile on the
other.

```bash
cd firmware/esp32_p4_display
./flash.sh -e display-waveshare3c4 --upload-port /dev/cu.usbmodem…
```

Replace `/dev/cu.usbmodem…` with your board's port: on macOS `ls /dev/cu.usbmodem*` after plugging it in, on Linux
usually `/dev/ttyACM0`, on Windows a `COM` port. To open the serial console afterwards:
`pio device monitor -b 115200 -p <port>` (from the same folder).

Off the main board the position strap is open, so the board starts as the center screen. Type `role left`,
`role right` or `role auto` on its serial console (115200) to change that.

### Run a bench without a main board

[`tools/can_relay.py`](tools/can_relay.py) connects every board plugged into the computer over USB as if they were
on one CAN bus ([`docs/protocols/usb_link.md`](docs/protocols/usb_link.md)). It also sends a simulated drive in place
of the sensor card, the computer's clock in place of GPS, and simulated radio, audio, GPS, LTE and other cards:

```bash
python3 tools/can_relay.py            # every USB serial port found
python3 tools/can_relay.py --frames   # also log the frames
```

With a real CAN bus, plug a USB-CAN adapter into the main board's tap or the [`BenchBoard`](BenchBoard/).

### Other boards

```bash
firmware/esp32s3_console/flash.sh --upload-port /dev/cu.usbmodem…         # console
firmware/esp32_classic_bt_audio/flash.sh --upload-port /dev/cu.usbmodem…  # audio card (DevKitC-VE)
cd firmware/sensor_card_stm32 && pio run -e sensorcard2 -t upload          # sensor card rev B (ST-Link on SWD)
cd firmware/sensor_card && pio run -e sensorcard_isp -t upload --upload-port usb   # sensor card rev A (USBasp on the ISP header)
```

Each firmware README has the details (programmers, environments, console commands).

## Firmware updates without USB

Once the cluster is in the dash, the boards' USB ports cannot be reached. The screens, the console and the audio card take new
firmware over the CAN bus instead, and nothing has to come out. Flash each board over USB once with firmware that has
this feature; after that, every update can go in this way.

```mermaid
sequenceDiagram
  actor You as Phone or laptop
  participant Con as Console/radio (Wi-Fi hotspot)
  participant Scr as Screen(s)
  You->>Con: Menu > Service > Firmware update, join ElCamino-XXXX
  You->>Con: upload a .elcfw file to http://192.168.4.1
  Con->>Scr: send the image over CAN
  Scr->>Scr: check product, build and CRC-32, write the spare app slot, check the image
  Scr->>Con: result: written, or refused and why
  Scr->>Scr: restart into the new firmware, on trial
  alt runs 20 s without a reset
    Scr->>Scr: keep the new firmware
  else crash, watchdog or ignition off first
    Scr->>Scr: boot the old firmware again
  end
  Con->>You: the page lists each screen's result
```

**1. Build.** Every build writes an update file next to `firmware.bin`:

| Board | Build | Update file |
| --- | --- | --- |
| Left and right screens (4") | `cd firmware/esp32_p4_display && pio run -e display-waveshare4c` | `.pio/build/display-waveshare4c/display-waveshare4c.elcfw` |
| Center screen (3.4") | `cd firmware/esp32_p4_display && pio run -e display-waveshare3c4` | `.pio/build/display-waveshare3c4/display-waveshare3c4.elcfw` |
| Console/radio | `cd firmware/esp32s3_console && pio run` | `.pio/build/console/console.elcfw` |
| Audio card | `cd firmware/esp32_classic_bt_audio && pio run -e audiocarrier` | `.pio/build/audiocarrier/audiocarrier.elcfw` |

`python3 firmware/scripts/elc_fw.py show <file>` prints what a file is for and when it was built. That time is the
firmware's version: the console's web page shows it for the file you pick, and for each board under Diagnostics, so you
can see whether an update took.

**2a. From a phone or laptop, over the console's Wi-Fi (the everyday way).** Park the car with the ignition on, then
choose **Menu → Service → Firmware update → OK** on the console. It opens a Wi-Fi hotspot named `ElCamino-XXXX`
and shows a new password on its screen. Join that network, open **http://192.168.4.1**, and upload the files one at a
time:

- `console.elcfw` updates the console. It restarts into the new firmware, which closes the page.
- `display-waveshare4c.elcfw` updates the left and right screens together. `display-waveshare3c4.elcfw` updates the
  center screen.
- `audiocarrier.elcfw` updates the audio card. It drops the phone while the file arrives and
  takes it back after the restart.

Each screen being updated shows its progress, then restarts. The page lists each screen's result. The hotspot closes
when you press Back on the console, or after 10 minutes with the page not in use. It is the only time
the cluster uses Wi-Fi.

The same page also has **Diagnostics** (warnings, boards, CAN, sensors, GPS) and **Settings** (display settings, time
zone, equaliser) and **Test** (made-up sensor readings for trying the gauges and warnings): see
[the console's README](firmware/esp32s3_console/README.md#diagnostics-settings-and-test-on-the-same-page).

**2b. From a laptop on the CAN bus (the bench, or recovery).** Connect a USB-CAN adapter to the main board's CAN tap
(J16), or to any point on the bus. On the bench, a board on USB can act as the gateway instead:

```bash
python3 tools/fw_update.py --can socketcan:can0 --list          # who is on the bus, and their firmware
python3 tools/fw_update.py --can socketcan:can0 display-waveshare4c.elcfw
python3 tools/fw_update.py --usb /dev/cu.usbmodem1101 --dest 0x13 console.elcfw   # one node only
```

**What protects you.**

- A board checks that a file is for its own product and build before anything touches flash. A 4" file never lands
  on the 3.4" center, and a damaged file is refused (CRC-32, then the ESP-IDF image check).
- The new image goes into the spare app slot. The running firmware is untouched until the new one has fully arrived
  and been checked.
- A new image starts **on trial**. If it crashes or resets in its first 20 s, the board goes back to the old firmware
  by itself. Turning the ignition off in those 20 s also counts as a failure, so wait for the gauges to come back.
- The center refuses an update while the reversing camera shows, and the audio card during a phone call.

How it works on the wire, for a card that wants to take updates too: [the firmware profile](docs/protocols/can_channels.md#the-firmware-profile-kind-2).

## Tests

The logic that does not touch hardware is tested on the host with sanitizers. No toolchain beyond a C++ compiler is needed:

```bash
firmware/elc_can/test/host/run_tests.sh               # CAN frame codecs, channels, alerts, BULK and firmware updates
firmware/esp32_p4_common/test/host/run_tests.sh       # sensor UART parser, test sensor data
firmware/esp32s3_console/test/host/run_tests.sh       # console UI state machine, web page data
firmware/esp32_classic_bt_audio/test/host/run_tests.sh  # chimes, DSP, audio sink
firmware/sensor_card/test/host/run_tests.sh           # sensor card rev A logic
firmware/sensor_card_stm32/test/host/run_tests.sh     # sensor card rev B (rev A suite plus its own)
make -C firmware/gps_card_pic test                    # GPS card rev B (PIC)
make -C firmware/radio_card_pic test                  # radio card rev B (PIC)
python3 tools/fw_update.py --test                     # the laptop update tool against the firmware's receiver
```

Run them all before sending a change that touches shared code.

## Making the boards

- Boards are generated, not hand-drawn: `generate/gen_sch.py`, `gen_pcb.py` and friends write the KiCad files, and a
  `drc.py` checks them. Small changes may be made by hand in the routed `.kicad_pcb` instead; each board README says how.
- `fab/` in each board holds Gerbers, drill files, placement and the assembler's BOM, made by
  `python3 tools/fab_export.py <Board>`. Run `tools/mask_dams.py` after regenerating a board.
- Fabrication and cost notes: [`docs/hardware/panel_order_costing.md`](docs/hardware/panel_order_costing.md) and
  [`HARDWARE.md`](HARDWARE.md).

## Documentation map

Start with [`docs/README.md`](docs/README.md). Building your own main board or card? Read the first two rows. The most important specs:

| Document | Covers |
| --- | --- |
| [`docs/hardware/main_board_guide.md`](docs/hardware/main_board_guide.md) | **Designing your own main board**: the slot contract, CAN wiring, slot IDs, power, screens, bring-up |
| [`docs/protocols/can_guide.md`](docs/protocols/can_guide.md) | **The CAN bus explained**: pins to bus, node numbers, ID map, framing, discovery, every channel, a card's life, worked frames |
| [`docs/protocols/can_bus.md`](docs/protocols/can_bus.md) | Physical layer, node numbers, the cluster's messages (sensors, settings, media, phone, console) |
| [`docs/protocols/can_channels.md`](docs/protocols/can_channels.md) | The accessory channel protocol: NET, SYSTEM, ALERT, SENSOR, UI, INPUT, AUDIO, BULK, ONLINE, LOG |
| [`docs/protocols/usb_link.md`](docs/protocols/usb_link.md) | CAN over USB for the bench |
| [`docs/protocols/sensor_uart.md`](docs/protocols/sensor_uart.md) | The serial sensor frames (rev 1 and the fallback) |
| [`docs/protocols/sensor_calibration.md`](docs/protocols/sensor_calibration.md) | How each reading is calibrated |
| [`docs/hardware/accessory_ports.md`](docs/hardware/accessory_ports.md) | Card slot pinout, I2S rail, power, node numbers |
| [`docs/hardware/digidash_rev2_plan.md`](docs/hardware/digidash_rev2_plan.md) | Why rev 2 looks the way it does |
| [`WIRING_PINOUT.md`](WIRING_PINOUT.md) | Vehicle harness |

## Status

Bench testing only; nothing is in the car. In short:

- **Screens:** run on Waveshare P4 boards on the bench: all three positions, themes, menu, media, phone, call card,
  accessory pages, the camera (capture still stalls about once a second on the bench).
- **Console/radio:** firmware runs on bench hardware; UI state machine host-tested.
- **Audio card:** Bluetooth bridge runs on a DevKitC; the I2S rail is untested on hardware.
- **Sensor card:** rev A and rev B firmware build and are host-tested; neither has run on a card.
- **GPS and radio cards:** rev A (STM32) and rev B (PIC, through-hole) designed. Rev B firmware is written and
  host-tested, not yet run on a card; rev A has none (simulated in `tools/`).
- **LTE card:** rev B designed (`LTECard`: 2 layers, A7670G core board on a cable) and rev C designed (`LTECard2`: 4 layers, other LTE boards by jumpers, routed, DRC clean); no firmware yet.
- **AI voice card:** 2 layers, routed; firmware host-tested; not ordered.
- **Main board:** rev 2 is routed and DRC clean; rev 3 (through-hole) is in progress.

Open items and known issues are listed in each README under *Status*, *Known issues* or *Open items*.

## History

- The first version ran on a Raspberry Pi with pygame. It is shelved and kept at git tag `pi-pygame-final`.
- The ESP32-P4 rev 1 main board ([`DigiDash/`](DigiDash/)) used an ATmega328P sensor pack on a UART fan-out
  ([`arduino/sketches/sensor_pack`](arduino/sketches/)) and plug-in dev boards.
- Rev 2 ([`DigiDash2/`](DigiDash2/)) moved the sensor pack and all accessories onto slot cards on CAN; rev 3
  ([`DigiDash3/`](DigiDash3/)) is the same board in through-hole parts.

## Contributing

**This repository is updated often, but issues are not monitored.** Questions, bug reports and feature requests
opened as issues will probably go unanswered. **Pull requests are welcome** and are read: a fix, a correction to the
docs, a new card, or a main board for another vehicle. If you find a bug, the best report is a pull request that fixes
it, or one that adds a failing test or a note to the right README's *Known issues*.

- **New card:** claim a product number by adding a row to the
  [products registry](docs/protocols/can_channels.md#products) in your pull request (or use `0x8000` and above for a
  private product that never needs one).
- **New main board:** add it to the repository in its own directory, or send a pull request that links to it from
  here.

Expect the main branch to move; rebase before you open a pull request. Some ground rules that keep the project
consistent:

- **Specs first.** Wire formats live in `docs/protocols/`. Change the spec and the code together, and keep IDs in
  `firmware/elc_can/include/elc_can_ids.h` in step with `can_bus.md` and `can_channels.md`.
- **One firmware per board.** No bench-only builds: bench setups use the USB CAN link and the serial consoles.
- **Run the host tests** for any library you touch.
- **Boards are generated.** Change the `generate/` scripts, regenerate, run the board's `drc.py`, and re-export `fab/`;
  say in the PR whether the board was regenerated or hand-edited.
- **Say what was tested on hardware** and what was not.

## Safety

This is a hobby project, not a certified instrument. A display can freeze, reboot or show a wrong value. Keep a way to
see speed and critical warnings that does not depend on this cluster, check every reading against a known-good gauge
before trusting it, and fuse every connection to the vehicle's 12 V. You use the designs and firmware at your own risk.

## License

Two licenses, split by what the file is:

| What | License | File |
| --- | --- | --- |
| Hardware: every board directory (KiCad schematics, PCBs, footprints, `generate/` output, `fab/`, BOMs), `Housing/` and the mechanical files | CERN Open Hardware Licence v2, Permissive (CERN-OHL-P-2.0) | [`LICENSE-HARDWARE`](LICENSE-HARDWARE) |
| Software and documentation: `firmware/`, `arduino/`, `tools/`, `scripts/`, the board generator scripts, `docs/` and the READMEs | MIT | [`LICENSE`](LICENSE) |

Third-party material keeps its own license: the LVGL fonts in `firmware/esp32_p4_ui/src/fonts/` are generated from Barlow, Saira and VT323 (SIL Open
Font License 1.1) and Material Icons (Apache 2.0); see [their README](firmware/esp32_p4_ui/src/fonts/README.md).
`firmware/esp32_p4_ui/include/FreeSansBold*.h` are Adafruit GFX conversions of GNU FreeFont (GPL with font exception).
The Waveshare panel init tables in `firmware/esp32_p4_common/src/` carry their own SPDX headers (MIT and Apache 2.0).
The BDF fonts in `tools/oled_sim/fonts/` keep the notices in their headers.
[`firmware/esp32_p4_doom`](firmware/esp32_p4_doom/) and the display firmware's opt-in `display-waveshare3c4-doom` env
fetch doomgeneric (GPL-2.0) at build time; a firmware image built from either is GPL-2.0 (see its README). The
normal display envs contain none of it.
