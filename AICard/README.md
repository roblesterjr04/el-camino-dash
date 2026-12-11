# AI voice card

<!-- board renders -->
<table><tr>
<td width="50%"><img src="images/render_iso.jpg" alt="AICard, parts side (KiCad 3D render)"></td>
<td width="50%"><img src="images/render_bottom.jpg" alt="AICard, back (KiCad 3D render)"></td>
</tr></table>

<sub>KiCad 3D renders of the generated board (parts side, back), made with <code>kicad-cli pcb render</code>. Parts without a 3D model in KiCad's library (plug-in modules, the screens) are not shown.</sub>
<!-- board renders -->

A **slot card** for the DigiDash rev 2 board: **80 × 60 mm**, standing on edge in a 2×15 slot, its right-angle header on the
bottom edge (`docs/hardware/accessory_ports.md`, rev 2 section). Requirements and design:
[`docs/hardware/ai_card.md`](../docs/hardware/ai_card.md). Firmware: [`firmware/ai_card/`](../firmware/ai_card/README.md)
(this card's ESP32-S3) and [`firmware/ai_agent/`](../firmware/ai_agent/README.md) (the assistant on the compute module).
It goes in **any slot**. On it:
- an **ESP32-S3-WROOM-1U-N16R8** (16 MB flash, 8 MB octal PSRAM; the IPEX version, because the radio is not used): CAN node,
  the I2S rail as a slave (microphone in, voice out), the wake word, the compute module's power switch
- a **2 × 20 female socket** (2.54 mm, 8.5 mm insulator) for the **compute module**, a Raspberry-Pi-header Linux board
  (reference: Radxa Zero 3W 8 GB with eMMC), held by two M2.5 standoffs
- a **TPS54560B buck** making the module's 5 V from **AUX 12 V** (slot pins 25–30), switched by the ESP32 through a P-FET
  (fail-safe: off whenever the ESP32 is off), with 470 µF bulk and a 220k / 47k sense of the AUX 12 V input
- a **74LVC125** that drives the rail's **RET** line only while the audio card grants it (enable pulled to *off*), 33 Ω in series
- a **self-latching power switch** (Q3 DMP6350S P-FET, Q4 BSS138) from the slot's **constant 12 V** (pin 10), turned on by
  the key (switched 12 V, pin 8) or held on by the ESP32 (HOLD, GPIO18) until the module has shut down; off, the card draws
  only leakage
- an **LMR16006Y** 3.3 V buck (adjustable, set by 33.2k / 10k; 4–60 V in, 0.6 A, 2.1 MHz) after the latch, for the ESP32 side, and an **MCP2562** CAN transceiver
  (VDD from the slot's 5 V, VIO 3.3 V)
- **USB-C** (left edge) to the ESP32-S3's native USB, **BOOT** and **RESET** buttons, a **debug serial** header, two LEDs
  (module running, microphone open) and a **10k NTC** read by the ESP32
- a **fan header** (J5, 1.25 mm 2-pin, right edge) for the module heatsink's 5 V blower, PWM from the ESP32 (GPIO38)
  through a low-side AO3400A on the module's 5 V, so it only runs while the module is powered

CAN node from its slot (`0x14 + (slot − 1)`), product `0x0007`. Firmware: `firmware/ai_card/`.

> ## Measure the compute module before ordering
>
> The module's size, header position and mounting holes on this card are **provisional**: they follow the Raspberry Pi Zero
> format, not a module in hand. The header map itself is the Raspberry Pi standard. Check, and edit the constants,
> then re-run the generators (see [Regenerating](#regenerating)):
>
> 1. **Pin 1 end and orientation of the header.** `J2_PIN1` in `generate/gen_pcb.py` (pin 1 at the left end, odd pins in the
>    upper row). If the module's pin 1 is at the other end the 5 V pins (2, 4) move to the other side of the card.
> 2. **Module outline** `MOD_X0, MOD_Y0, MOD_W, MOD_H` (65 × 30 mm, header 5 mm in from its lower edge). Nothing taller than
>    about 7 mm may stand inside it (the 470 µF is outside); check the module's bottom-side parts against the 8.5 mm socket.
> 3. **Mounting holes** `MOUNT_HOLES` (two of the module's far corners, 3.5 mm in; M2.5, 2.7 mm holes). Fit the standoffs
>    before judging: a 2×20 socket alone will walk out of a vibrating dash.
> 4. **Which header pins the module really uses** (`HEADER_NETS` in `generate/gen_sch.py`): UART on 8 / 10, ALIVE on 29,
>    SHUTDOWN_REQ on 31, ATTN on 33. Check that the module **accepts its 5 V supply on header pins 2 / 4** (it does on a Pi
>    Zero; confirm for the module in hand, and that nothing else powers it: no USB-C power while it sits on the card), which UART
>    pins 8 / 10 are on it and the device-tree overlay that enables it (`[link] port` in the agent's config), and that the GPIOs are
>    3.3 V.
> 5. **Height:** 8.5 mm socket + module + its heatsink must stay under the **20 mm** parts-side limit.
> 6. **Power:** the module's idle and peak current from the bench (the buck is 5 A; the design assumes 3 A peak).

| Files | |
| --- | --- |
| `AICard.kicad_sch` / `.kicad_pcb` / `.kicad_pro` | The card: 80 × 60 mm, 2 layers, parts on the front only. Regenerated with KiCad 10.0.2 on 2026-12-09 |
| `AICard_BOM.csv` | Bill of materials (`generate/gen_bom.py`) |
| `generate/` | `gen_sch.py`, `gen_pcb.py`, `gen_bom.py`, `drc.py`, `sexp.py`; `refs.json` is written by `gen_sch.py`. Copied from `LTECard/generate/` and adapted. Every footprint is stock KiCad, so there is no `.pretty` library |

## What's on it

```
AUX 12 V (pins 25-27) ─ 3 × 2.2 µF 100 V ─ TPS54560B (400 kHz) ─ 6.8 µH ─ MOD_5V ─┬─ 3 × 47 µF
AUX GND  (pins 28-30) ─────── all of the buck's grounds ─┘                         └─ 470 µF ─ socket pins 2, 4 (5 V)
                              socket GND pins (6, 9, 14, 20, 25, 30, 34, 39) = AUX_GND
AUX 12 V ─ 1M / 220k ─ GPIO5 (AUX present: the buck's INPUT; its output is off until the firmware has seen this)
Enable:  AUX12 ─ Q1 (P-FET) ─ 442k / 90.9k divider (starts at ~6.5 V, 5.1 V zener) ─ buck EN
         Q1 gate: 47k to AUX12, 47k to Q2; Q2 (N-FET) gate: GPIO11 through 1k, 100k pull-down. ESP32 off / in reset / unpowered = buck off
Constant 12 V (pin 10) ─ Q3 (DMP6350S, gate 100k to source, 12 V zener) ─ LATCH12 ─ LMR16006Y (6.8 µH, SS16, FB 33.2k / 10k) ─ +3V3 ─ ESP32-S3,
         MCP2562 VIO, 74LVC125, thermistor divider
         Q3 gate ─ 22k ─ Q4 (BSS138) drain; Q4 gate (100k pull-down) ◄─ 1N4148W ◄─ 150k ◄─ key (switched 12 V, pin 8)
                                                                  ◄─ 1N4148W ◄─ HOLD (GPIO18, 100k pull-down)
Key (pin 8) ─ 220k / 47k ─ GPIO2 (ADC1_CH1: the firmware's key-on input, debounced 200 ms)
+5 V (pins 1, 2) ─ MCP2562 VDD only
ESP32-S3 UART1  TX GPIO41 ─ 1k ─► module RXD (socket 10)     RX GPIO42 ◄─ 1k ─ module TXD (socket 8)
         SHUT GPIO12 ─ 1k ─► socket 31   ALIVE GPIO13 ◄─ 1k ─ socket 29   ATTN GPIO14 ◄─► 1k ─ socket 33   (100k pull-downs on the ESP32 side)
I2S rail (slave): slot 15 BCK ─ 100 R ─ GPIO6   16 WS ─ 100 R ─ GPIO7   17 MIC ─ 100 R ─ GPIO15
         GPIO16 (RET data) ─► 74LVC125 gate 1 (/OE = GPIO17, 100k pull-up: off at power-up) ─ 33 R ─► slot 18 RET
CAN: GPIO9 TX / GPIO10 RX ── MCP2562 (VDD 5 V, VIO 3.3 V, STBY low, no termination) ── slot pins 5 / 6
Slot ID (pin 11): 10k to 3.3 V here, the slot's resistor to GND on the main board ──► GPIO4 (ADC1)
Fan: MOD_5V ─ J5 pin 1 (fan +) · J5 pin 2 ─ Q5 (AO3400A) ─ AUX_GND; Q5 gate ◄─ 1k ◄─ GPIO38 (25 kHz PWM), 100k to AUX_GND;
         B5819W across the fan, 10 µF at J5
USB-C D+ / D- ── USBLC6-2SC6 ── GPIO20 / GPIO19 (native USB); CC1 / CC2 5.1k to GND; VBUS only to the clamp
```

### ESP32-S3 pins

| GPIO | Function | GPIO | Function |
| --- | --- | --- | --- |
| 41 / 42 | UART1 TX / RX to the module | 9 / 10 | CAN TX / RX (through 1k) |
| 11 | BUCK_ON (module's buck enable) | 4 | Slot ID (ADC1_CH3) |
| 12 | SHUTDOWN_REQ out | 5 | AUX 12 V present (ADC1_CH4): 2.2 V at 12 V (1M / 220k) |
| 13 | ALIVE in | 8 | NTC (ADC1_CH7) |
| 14 | ATTN (spare) | 1 / 21 | LED module / LED microphone |
| 18 | HOLD (power latch: high keeps the card on) | 2 | Key on (ADC1_CH1), 220k / 47k from switched 12 V |
| 6 / 7 / 15 | rail BCK / WS / MIC in | 19 / 20 | USB D− / D+ |
| 16 / 17 | RET data out / RET buffer enable (low = drive) | 43 / 44 | TXD0 / RXD0, debug serial J3 |
| 0 | BOOT button (strap) | EN | RESET button, 10k / 1 µF |
| 38 | FAN (Q5 gate through 1k, 25 kHz PWM) | 39, 40, 47, 48 | spare |

Not used: the strapping pins GPIO3, 45, 46 (and GPIO0 except for BOOT), the flash and octal-PSRAM pins GPIO26–37, GPIO38–40, 47, 48.
`firmware/ai_card/src/ai_pins.h` repeats this table; keep them in step.

### Grounds: AUX GND is not GND

As on the LTE card: on the main board AUX GND meets GND only at NT1, so this card does **not** join them. The buck, the 470 µF and the
module's return are on AUX_GND (its own pours on F and B over the buck area); the ESP32, CAN, USB, the rail and the 3.3 V
buck are on GND (pours on F and B everywhere else, joined by a grid of vias). Only logic crosses, through 1k resistors. On the bench a card
powered without the main board needs AUX GND and GND joined at the supply.

## Slot connector (J1)

| Pins | Signal | Used |
| --- | --- | --- |
| 1 / 2 | +5 V | the MCP2562's VDD only |
| 3 / 4, 7, 19 / 20 | GND | logic ground |
| 5 / 6 | CANH / CANL | MCP2562 |
| 11 | slot ID | 10k to 3.3 V, GPIO4 |
| 15 / 16 / 17 | I2S BCK / WS / MIC | inputs through 100 Ω |
| 18 | I2S RET | 74LVC125 and 33 Ω: a 3-state output, never driven without the audio card's grant |
| 25 / 26 / 27 | AUX 12 V | the module's buck |
| 28 / 29 / 30 | AUX GND | the buck and the module's return |
| 8 | switched 12 V (key) | turns the power latch on; read on GPIO2 |
| 10 | constant 12 V | the ESP32 side's only supply, through the latch (0.2 A PTC on the main board) |
| 9, 12–14, 21–24 | 3.3 V, WAKE, LAMP, REV, audio bus, MCLK | not connected |

| Other connectors | | |
| --- | --- | --- |
| J2 | Compute module, 2 × 20 female, 8.5 mm | Raspberry Pi 40-pin map: 5 V on 2 / 4, GND on 6 / 9 / 14 / 20 / 25 / 30 / 34 / 39, UART 8 / 10, ALIVE 29, SHUTDOWN_REQ 31, ATTN 33 |
| J3 | debug serial, 1 × 3 right angle, left edge | 1 GND, 2 TX0 (to the adapter's RX), 3 RX0. 3.3 V logic, not a supply |
| J4 | USB-C (GCT USB4105, horizontal), left edge | native USB: flash and serial console. The card is powered from the slot |
| J5 | fan, 1.25 mm 2-pin right angle SMD (PicoBlade / MX1.25 compatible), right edge | 1 +5 V (red), 2 switched return (black). The plug type was judged from a photo: measure the fan's plug pitch before ordering |
| SW1 / SW2 | RESET / BOOT, top edge | Flash: hold BOOT, tap RESET (only needed if the USB-JTAG is not answering) |
| H1 / H2 | M2.5 holes for the module's standoffs | provisional positions |

## Board

- **Outline:** 80 × 60 mm, no card-mounting holes (the slot and the case hold it); two M2.5 holes for the module only.
- **Slot header (J1):** placed exactly as on the audio and LTE cards (`PinHeader_2x15_P2.54mm_Horizontal`, pin 1 17.78 mm right of
  the centre, the pins counting to the left, its body on the bottom edge); `gen_pcb.py` checks the orientation from the pads.
- **Middle:** the module's socket across the card (pin 1 at the left); the module hangs over the upper half of the card,
  8.5 mm up. **Under it** (all lower than 7 mm): the ESP32-S3-1U at the left, the buttons and thermistor, LEDs, resistors.
- **Left edge:** LEDs, USB-C (plug facing out), the debug header (pins out of the edge). **Top edge:** RESET / BOOT.
  **Right edge:** the fan header J5 and its switch (Q5, D9, C27, R44, R45), outside the module's shadow.
- **Bottom:** the buck by the AUX pins (25–30), the 470 µF beside it (10 mm tall, so outside the module's shadow), the RET
  buffer by the rail pins (15–18), the CAN transceiver and the 3.3 V regulator by pins 1–6.
- **Back:** nothing (it faces the next card; the 2.5 mm allowance is not used).
- **Layers: two** (since 2026-12-09; it was four). F and B each carry signals and GND pours, joined by a grid of stitching
  vias; GND is not routed, the pours carry it. No tracks on B under the ESP32 module (a rule area), so its GND pad's pour
  stays joined to the rest. Anything the router could not finish gets a through-hole wire link on F. 0.2 mm tracks, 0.13 mm clearance, 0.6 / 0.3 mm vias.
  Net classes as on the LTE card: Power 0.3 mm (GND, +5V, +3V3); Aux 0.8 mm / 0.2 mm (AUX12); Mod5V 1.0 mm / 0.2 mm (MOD_5V); AuxGnd 0.8 mm / 0.2 mm
  (AUX_GND); Switch 1.0 mm / 0.2 mm (BUCK_SW).
- **No antenna:** the -1U module's IPEX connector is left empty; Wi-Fi is the compute module's (its own antenna).

## Status

**Rev B (2026-12-09): power latch, two layers.** Not ordered.
- **2026-12-10 changes (hand edits to the routed board, mirrored in the generators):** U3 → adjustable LMR16006YDDCR with
  R42 / R43 (the divider sits about 4 mm from U3, below-right of L2); a **heatsink fan header J5** on the right edge
  (1.25 mm 2-pin, PicoBlade / MX1.25: measure your fan's plug) switched low-side by Q5 (AO3400A) on AUX_GND from MOD_5V,
  with D9 flyback and C27, gate from GPIO38 at 25 kHz through R44 / R45. GPIO38 was fenced in, so /IGN_SENSE was lifted and
  re-routed (now 16 mm, 2 vias; `maze.py` takes `MZ_IGNORE=net,...` for this). MOD_5V to the fan comes from L1 (40 mm).
  DRC: 0 errors, 0 unconnected (warnings: silk, J5's silk clipped at the edge, 2 library mismatches). Fab files re-exported.
- **Schematic** (103 parts): the latch (Q3, Q4, D5–D7, R35–R41, C23), the LMR16006 3.3 V buck (U3, L2, D8, C24–C26) in place of
  the AP7361C, slot pins 8 and 10 used, HOLD on GPIO18, the key on GPIO2, LED_MIC moved to GPIO21, the AUX sense now 1M / 220k
  (lower key-off drain). ERC (KiCad 10.0.2): 0 errors (487 warnings: endpoints off grid, library notes). BOM regenerated.
- **PCB: two layers** (it was four), 80 × 60 mm, 96 footprints, about 1,260 tracks and 575 vias (about 475 of them GND
  stitching). Placed and routed by `gen_pcb.py` with Freerouting 1.9.0 (Java 17) on KiCad 10.0.2, which left 6 connections;
  they were finished with `generate/maze.py` (below), **no wire links were needed**:
  - **/IGN12** J1-8 → R38-1, 22 mm on F;
  - **GND** of U4-2 (2.8 mm, 3 vias), J1-19/20 (6 mm, 1 via, a short GND track across the AUX_GND pour), U1-1 and C4-2 (the
    module's top corner, each a short track and two vias to the solid B pour under the module), J4-A12/B1 (a 2 mm track);
  - to make room for those two, **/SLOT_ID** and **/LED_MIC** were lifted and re-routed by `maze.py` (long, but slow signals:
    SLOT_ID 9 + 88 mm, 8 vias; LED_MIC 52 mm, 6 vias); a stray AUX_GND via and two coincident GND vias were removed.
- **DRC with the parity check** (`generate/drc.py`): **0 errors, 0 unconnected.** Warnings: 18 silkscreen past the edge (J1,
  J3, J4, on purpose), 7 silkscreen over copper, 4 silkscreen overlaps, 2 footprints differ from KiCad 10's library (U1, J4).
- **Mask dams** re-run (nothing under 0.22 mm); fab files re-exported (`fab/`: two copper layers, the `.g1` / `.g2` are gone).

**Rev A (4 layers, 2026-10-04 / 2026-11-22), for the record.** **Schematic: done** (78 parts). **PCB: placed and routed** by `gen_pcb.py` (2026-10-04): 80 × 60 mm, 4 layers, 78 footprints,
747 tracks and 635 vias (558 of them GND stitching), Freerouting 2.4.1 plus the script's own steps, no hand edits.
DRC (KiCad 7.0.11): **0 errors, 0 unconnected.** Warnings only: 78 "library not in the library table" (the project has no
`fp-lib-table`, as on the LTE card), 20 silkscreen past the edge (J1, J3 and J4 stick out of the outline on purpose), 3 silkscreen
clipped by mask, 2 silkscreen overlaps. **Not ordered.** Merged to main on 2026-11-22; the BOM CSV was regenerated then (the committed one predated the
220k / 47k AUX sense divider and listed 22k / 33k, which would have put about 7 V on GPIO5). Fab files: `fab/` (`python3 ../tools/fab_export.py AICard`).

**KiCad 10 pass (2026-11-22).** Both files upgraded with `kicad-cli sch upgrade` / `pcb upgrade`; nothing on the board moved.
- **ERC** (KiCad 10.0.2): 0 errors, 409 warnings: 396 endpoints off grid, 13 library notes (the `AICard` symbol nickname is not in a
  library table; J4's and the LEDs' symbols differ from KiCad 10's copies).
- **DRC with the schematic parity check** (`generate/drc.py`, now kicad-cli as on the other cards): 0 errors, 0 unconnected.
  Warnings: 68 footprints differ from KiCad 10's library copies, 68 *Description* fields set in the schematic only, 20 silkscreen past
  the edge (J1, J3, J4, on purpose), 5 silkscreen over copper, 2 silkscreen overlaps. Parity otherwise clean: every part, value and net matches.
- **Mask dams:** `tools/mask_dams.py` narrowed J4's eight 0.5 mm-pitch signal pads to 0.28 mm (0.22 mm gaps); zones refilled.
- **AP7361C-33E pinout checked** against the Diodes datasheet: suffix E is SOT223 (ER is the reversed SOT223R), pin 1 IN, 2 GND
  (tab), 3 OUT, as drawn. ConsoleBoardRS uses the same part and pinout.
- **Power tracks** measured in the routed board (the 5 V pre-route was blocked and the router laid them): MOD_5V 1.0 mm on F.Cu
  and B.Cu (a 0.8 mm stub at a pad), AUX12 and AUX_GND 0.8 mm, BUCK_SW 1.0 mm, the slot +5 V 0.3 mm (it feeds only the ESP32 side).
- **Fab files** re-exported with KiCad 10 (`fab/`, inner layers now `.g1` / `.g2`, plus a JLC CPL).

What has **not** been checked, and what to do about it before ordering:
- **The latch** has not been built. On the bench, check: the card draws only leakage with pin 8 at 0 V (target well under
  1 mA from pin 10); it comes up when pin 8 goes to 12 V; it stays up after pin 8 drops until the module is down, then lets
  go; a watchdog reset with the key off switches it off. **The card needs 12 V on slot pins 8 and 10 to power up.**
- **Tracks near the standoffs:** Freerouting brought tracks within about 2 mm of H1's centre, under the M2.5 standoff's foot
  (solder mask only between them). Use a nylon washer, or keep tracks out of a 3 mm radius before ordering.
- **The LMR16006's layout** is the router's (no hand-placed switch loop); check its input-cap and SW loop in the layout.
- **The compute module** (size, header end, mounting holes, which pins it powers from): see the box at the top.
- **The buck** is the main board's circuit with a smaller inductor and the 470 µF at the load; its loop was not simulated. Check L1's
  ratings (Isat ≥ 5 A, Irms ≥ 3 A) and the compensation with TI WEBENCH or a load-step test on the real module.
- **J4 (the GCT USB4105)**: its own locating hole is 0.194 mm from pad B12, so the project's minimum hole clearance is set to
  0.19 mm instead of 0.25 mm; confirm the fab's limit. Only the A4 / B9 VBUS contacts are wired (the others sit 4.8 mm away across the
  signal pads, and VBUS powers nothing here).
- **Thermal**: nothing has been measured; the design relies on the two-step throttle in the firmware (`docs/hardware/ai_card.md`).
- **AUX budget (changed on the main board after this card was drawn).** Since 2026-10-19 DigiDash2's AUX 12 V is sized for
  about **3 A for all slots together** (5 A fuse; it was 10 A). This card's 3 A peak at 5 V is about 1.4 A from 12 V, and the
  LTE card's modem buck about 1 A: both fit, with little margin. Measure the module's peak before adding another AUX user.
- **The module's UART on header pins 8 / 10** may be its Linux debug console (on Radxa Zero 3 boards it usually is, at
  1.5 Mbaud): either turn the console off in the module's image or move the link to another UART. Confirm on the module.
- **Slot numbering was fixed on the main board on 2026-10-19** (`accessory_ports.md`, Numbering). The card side did not change
  and J1 is placed as on the audio and LTE cards, so this card should mate; confirm in KiCad's 3D viewer with DigiDash2.
- **PCBWay BOM: `fab/AICard_BOM_PCBWay.csv`** (2026-12-10), with LCSC numbers and stock from JLC's parts search. J1–J3 are DNP (we fit them by hand); `tools/smd_only.py AICard` writes the SMD-only files in `fab/assembly/`. SMD parts are about $14.50 at LCSC 1-off prices (99 parts; U1 $5.31). U3 is now the adjustable **LMR16006YDDCR** (C290195, in stock; the fixed-3.3 V LMR16006YQ3 had none) with R42 / R43 (33.2k / 10k) setting 3.30 V. L1 is Sunltech SLO0630H6R8MTT (the Bourns SRP7028A-6R8M isn't stocked), and SW1/SW2 are G-Switch 4.2 × 3.2 mm parts (check their pads). RT1 is B = 3380 K and the firmware uses 3380 (it used to assume 3950).
- **Pin 1 of J1** against the main board's slot, and the USB-C and debug header against the case, in KiCad's 3D viewer.

## Regenerating

Run on macOS with KiCad 10.0.2 (`KIPY=/Applications/KiCad/KiCad.app/Contents/Frameworks/Python.framework/Versions/Current/bin/python3`,
which has numpy) and Freerouting **1.9.0** on **Java 17** (give the jar's absolute path: it runs from `$TMPDIR`). On KiCad 10
`pcbnew.WriteDRCReport` crashes, so `gen_pcb.py` runs its DRC checks through `kicad-cli`.

```bash
python3 generate/gen_sch.py && kicad-cli sch upgrade AICard.kicad_sch   # also writes generate/refs.json
KICAD_CLI=kicad-cli python3 generate/gen_bom.py
JAVA=/opt/homebrew/opt/openjdk@17/bin/java FR_PASSES=120 $KIPY generate/gen_pcb.py --route /abs/path/freerouting-1.9.0.jar
python3 generate/drc.py                       # lists what the router left unconnected
cd generate && $KIPY maze.py /IGN12 J1-8 --to R38-1     # one per open connection; GND pieces: maze.py GND U4-2 --to-main
cd .. && $KIPY ../tools/mask_dams.py AICard && $KIPY generate/gen_pcb.py --fill && python3 generate/drc.py
python3 ../tools/fab_export.py AICard
```

`maze.py` options (environment): `MZ_S=0.05 MZ_HW=0.075 MZ_CLR=0.14` for a finer grid and 0.15 mm tracks in tight spots,
`MZ_VIA_UNDER=U1` to allow a via under the module's body, `MZ_AUX=1` to let a GND track cross the AUX_GND area. If a
connection still cannot be made, lift the signal that blocks it, route the stuck one, then re-route the lifted one; a
through-hole 0 Ω link (board-only footprint, `Resistor_THT`) is the last resort. Freerouting differs run to run, so the
list of fixes above is this run's, not a recipe. `--stitch` / `--fill` re-run only the ground stitching / zone fill.
