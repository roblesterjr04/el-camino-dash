# Console board, RetroSound knobs

<!-- board renders -->
![ConsoleBoardRS, parts side (the back) (KiCad 3D render)](images/render_bottom.jpg)

![ConsoleBoardRS, front: OLED socket (KiCad 3D render)](images/render_top.jpg)

<sub>KiCad 3D renders of the generated board (parts side (the back), front: OLED socket), made with <code>kicad-cli pcb render</code>. Parts without a 3D model in KiCad's library (plug-in modules, the screens) are not shown.</sub>
<!-- board renders -->

A variant of the [console board](../ConsoleBoard/) (CAN node `0x13`) for a housing **111.5 × 38.5 mm outside**, with
the controls on two **RetroSound 258A-style knobs** (each an encoder with push, inside a ring that pushes left or
right) on RJ9 (4P4C) cables instead of keys on the board. Same ESP32-S3, the same **SSD1322 256 × 64 OLED** module
(100 × 33.5 mm) on the same 2 × 8 socket, CAN, USB-C and an IR receiver (a TSOP4838 on the board); no keys and no key LEDs.

| Files | |
| --- | --- |
| `ConsoleBoardRS.kicad_sch` / `.kicad_pcb` / `.kicad_pro` | The board: 108.0 × 35.0 mm, **2 layers** (since 2026-10-26; 4 before), SMD on the back only, the OLED socket and IR receiver on the front. KiCad 10 |
| `ConsoleBoardRS.pretty` | The Assmann WSW A-2014-3-4-N-T-R RJ9 footprint (from the Assmann drawing, see [Mechanics](#mechanics)). Everything else is stock KiCad |
| `generate/` | `gen_footprints.py`, `gen_sch.py`, `gen_pcb.py`, `drc.py` (see [Regenerating](#regenerating)) |
| `ConsoleBoardRS_BOM.csv`, `fab/` | BOM, Gerbers / drill, placement and centroid, PCBWay BOM |

**Status:** the current console board; on the panel ([`Panel/README.md`](../Panel/README.md)). Ordered or built: not stated.

**Firmware:** [`firmware/esp32s3_console/`](../firmware/esp32s3_console/README.md).

## Mechanics

```
                                 108.0 mm
   +----o------------------------------------------------------o----+  ---   module flush with the top edge
   |                                                          ::    |
   |                 OLED module 100 x 33.5                   ::    |  35.0  centred left to right (4 mm each side)
   |                 (on standoffs, o = M2 holes)             ::    |
   +123------------------------------------------------------o----+  ---   1.5 mm of board below the module
    J6: the IR receiver, pins 1-2-3 (no hole in that corner)
```

- **Housing:** the board is 108.0 × 35.0 mm, so the 111.5 × 38.5 housing has 1.5 mm walls with 0.25 mm clearance
  all round. The module is centred left to right and **flush with the board's top edge**, as high as the housing
  allows: its top is 1.75 mm below the housing's top outside edge and its bottom 3.25 mm above the bottom outside edge,
  which gives the bezel its text band below the screen. The module's top holes are 2.75 mm from the board's top
  edge, so the M2 standoffs (about 4 mm across the flats) end about 0.5 mm from it.
- **Module:** as on `ConsoleBoard` (`generate/gen_pcb.py` keeps the same parameters), except the right-hand holes,
  checked against the module: H1 at (7.0, 2.75), H2 at (102.0, 2.75), H4 at (102.0, 31.75) mm from the board's top-left
  corner (`R_HOLES_DX`, `H4_DY`: H2 and H4 1 mm right of the 94 × 28 pattern, H4 also 1 mm down). J1 a female 2 × 8
  socket on the old right-hand holes' line (x = 101) shifted 0.5 mm toward the edge (columns at 100.23 and 102.77),
  module pin *n* on socket pad 17 − *n*. Everything is moved 4 mm right (`MX`); `MY` = 0.
- **Front** (module side): J1, three M2 holes (H1, H2, H4) and the IR receiver (J6), nothing else. **Back:** the ESP32
  module (antenna on the top edge), RESET / BOOT, USB-C, the CAN cable, the two RJ9 jacks and all the passives. CAN
  (J3, under the ESP32) and USB-C (J2) are on the bottom edge; the two knob jacks (J4 Select, J5 Volume) face out of
  the back.
- **IR receiver:** J6 is a Vishay TSOP4838 (38 kHz, MOLD package, KiCad `OptoDevice:Vishay_MOLD-3Pin`) on the front in
  the bottom-left corner, where the module's fourth standoff (H3) was: that hole is gone, so the module rests on three.
  Seen from the front its pins read 1-2-3 left to right, **1 signal (IR_IN, GPIO 39, 10k pull-up R10), 2 GND,
  3 VIN (+3V3 through Vishay's supply filter: R11 100 R in series, C16 100 nF to GND, both on the back beside it)**, the TSOP's own order, so it goes straight in. The pins sit 1 mm in from the corner both ways
  (`IR_INSET`): pin 3 at x = 8.0 mm (1 mm right of H3's old centre), the row at y = 32.85 mm (the pads end 1.25 mm from
  the bottom edge, 0.65 mm above the module's bottom edge, so pins 2 and 3 are under the module's corner). Its body
  reaches the bottom edge, so only an "S G V" caption marks it. Assembled with the rest (in the BOM and the placement
  files since 2026-10-23), like its filter (R11, C16) and pull-up (R10).
- **CAN connector:** J3 is a **vertical (top-entry)** JST PH, B4B-PH-K, on its own footprint
  (`JST_PH_B4B-PH-K_1x04_P2.00mm_Vertical`), so the plug goes in from behind the board like the knob plugs.
- **RJ9 jacks:** M- **RJ9 jacks:** Assmann WSW A-2014-3-4-N-T-R (DigiKey 2183644; 4P4C, vertical / top entry, 16.38 mm tall, two
  locating pegs), on the back with their openings facing away from the board: the plugs go in from behind, straight
  toward the board. Centre lines at x = 57.0 and 75.0 mm (seen from the front); the bodies end 1 mm above the bottom
  edge. The footprint (`RJ9_Assmann_A-2014-3-4-N-T-R_Vertical`, `gen_footprints.py`) follows Assmann drawing
  ASS 7331 CO rev00: contacts 1-4 = pads 1-4 (pad 1 square), 0.90 mm holes on 1.27 mm staggered in two rows 2.54 apart
  (1 and 3 in the row nearer the pegs), two 3.20 mm unplated peg holes 7.62 apart, 6.35 mm beyond the near row. The
  body is 11.43 × 16.50 mm, from 6.50 mm beyond the pegs to 0.76 mm beyond the far contact row, so it reaches toward
  the bottom edge (`RJ_BODY` in `gen_pcb.py`). It replaced the Molex 95522-2447 (footprint never verified, 112-week
  lead time) on 2026-10-23.cks

As on [`ConsoleBoard`](../ConsoleBoard/README.md#schematic-blocks) (MCU, power, USB, CAN, OLED, IR), except:

| Block | Parts | Notes |
| --- | --- | --- |
| Knobs | J4 Select, J5 Volume: RJ9 4P4C top-entry jacks; contacts 1 and 4 to GND, 2 and 3 to ADC1 with a 33k pull-up + 10 nF each | See [Knobs](#knobs-rj9) |
| Keys, LEDs | None | Back / View, the four key LEDs, Q1 and their resistors are gone |

### Pins

| ESP32 GPIO | Signal | ESP32 GPIO | Signal |
| --- | --- | --- | --- |
| 12 / 11 / 10 | OLED SCK / MOSI / CS | 1 / 2 | Select knob, jack contacts 2 / 3 (ADC1) |
| 9 / 8 | OLED D/C / RST | 4 / 7 | Volume knob, jack contacts 2 / 3 (ADC1) |
| 5 / 6 | CAN TX / RX | 39 | IR in |
| 19 / 20 | USB D- / D+ | | |

GPIO 13-18, 21, 38, 47 and 48 are free. The console firmware
([`firmware/esp32s3_console/`](../firmware/esp32s3_console/README.md)) reads the knobs on the ADC and draws two
soft-key labels in the screen's bottom corners, used with the right knob's ring (left / right).

## Knobs (RJ9)

The knobs are RetroSound 258A-style dual controls (inner encoder with push, outer three-position ring), measured in
[gpiozero discussion #1119](https://github.com/gpiozero/gpiozero/discussions/1119). Each has a 4-wire RJ9 (4P4C) lead:

| Jack contact | Wire | Inside the knob |
| --- | --- | --- |
| 1 | Black | Ground |
| 2 | Red | Encoder: to ground through open, 82k, 30k (82k ∥ 47k), 47k, open as it turns one way (the reverse the other way). Open and 30k are the detents, so it is a 2-bit Gray code with two steps per detent |
| 3 | Green | Switches: open (none), 6.8k (outer ring left), 22k (outer ring right), 0 Ω (inner push) |
| 4 | Yellow | Ground (0 Ω to black inside the knob, so never power it) |

Contacts 2 and 3 each have a 33k pull-up to 3.3 V and 10 nF to ground, and go to ADC1 (12 dB attenuation). The
levels:

| Green | Volts | Red | Volts |
| --- | --- | --- | --- |
| push (0 Ω) | 0.00 | 30k (detent) | 1.57 |
| outer left (6.8k) | 0.56 | 47k | 1.94 |
| outer right (22k) | 1.32 | 82k | 2.35 |
| none (open) | 3.30 | open (detent) | 3.30 |

The two lines are wired identically on purpose: a reversed phone cord (the usual kind) swaps black with yellow, which
does nothing, and red with green. The firmware tells them apart by their levels (only the encoder ever reads 1.5 to
2.4 V; only the switches read below 1.4 V) and remembers which is which. Sample each line at 1 kHz or so; the 10 nF
settles in about 1.7 ms (5 τ with 33k), well inside one step of a quickly turned knob.

J3 (cable to the DigiDash board): 1 +5 V, 2 CANH, 3 CANL, 4 GND (the cable-port order, see
`docs/hardware/accessory_ports.md`).

## Regenerating

KiCad 10 with its stock libraries, numpy in KiCad's Python (`$KIPY -m pip install --user numpy`) and Freerouting
1.9.0 (Java 17 or newer, opens its window while it routes):

```bash
KIPY=/Applications/KiCad/KiCad.app/Contents/Frameworks/Python.framework/Versions/Current/bin/python3
python3 generate/gen_footprints.py                             # ConsoleBoardRS.pretty
python3 generate/gen_sch.py                                    # also writes generate/refs.json
JAVA=/opt/homebrew/opt/openjdk@17/bin/java $KIPY generate/gen_pcb.py --route freerouting.jar
python3 generate/drc.py
python3 ../tools/fab_export.py ConsoleBoardRS
```
