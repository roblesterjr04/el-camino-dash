# LTE gateway card

A **slot card** for the DigiDash rev 2 board: **80 × 60 mm**, standing on edge in a 2×15 slot, its right-angle header
on the bottom edge (`docs/hardware/accessory_ports.md`, rev 2 section). Spec: [`docs/hardware/lte_card.md`](../docs/hardware/lte_card.md).
It goes in **any slot**. On it:
- an **ESP32-S3-WROOM-1-N16R8** module (16 MB flash, 8 MB octal PSRAM), antenna at the top-left corner
- **J2**, a 1 × 12 pin header for the cable of a **SIMCom A7670G-LABE mini core board** (LTE Cat-1, US bands 2 / 4 / 5 /
  12 / 13 / 66), with a clear area beside it where the mini board can be taped down
- a **TPS54560B buck** making the LTE board's 5 V from **AUX 12 V** (slot pins 25–30), with 470 µF bulk at J2's VIN.
  AUX is **constant** (on with the key off), so the **ESP32 switches the buck** (GPIO14, through Q1 / Q2, as on the AI
  card): with the ESP32 off, the LTE board has no power
- an **MCP2562** CAN transceiver and an **AP7361C-33** 3.3 V regulator, both from the slot's 5 V
- **USB-C** (mid-mount, left edge) to the ESP32-S3's native USB, **BOOT** and **RESET** buttons, a **debug serial**
  header, two LEDs

CAN node from its slot (`0x14 + (slot − 1)`). Firmware: `docs/hardware/lte_card.md`, "Firmware".

> ## Check the mini board before ordering
>
> **Rev B (2026-12-06):** the LTE board is now an **A7670G-LABE mini core board**, joined by the **7-wire cable of its
> kit** (a connector on the board end, one Dupont end per wire). It replaces rev A's core board on two sockets, whose
> suffix (and so whether it has the US bands) was never confirmed. J2 offers **every signal the card can use**,
> labelled on the silkscreen, so each wire goes on the pin of the same name whatever the mini board's pin order. **The schematic is rev B; the PCB and the
> fab files in `fab/` are still rev A** until `gen_pcb.py` is re-run (see [Status](#status)).
>
> With the mini board in hand (or its documentation), check:
>
> 1. **Which 7 signals its connector has.** J2 has VIN, GND, TXD, RXD, PWRKEY, RST, DTR, RI, STA, RTS, CTS, VREF. The
>    minimum is VIN, GND, TXD, RXD and PWRKEY. Without RTS / CTS, PPP runs without flow control (fine at 115 200 baud).
>    A signal it has that J2 does not (NET, for one): edit `J2_PINS` / `J2_NETS` in `generate/gen_sch.py` (GPIO14 is
>    now the buck enable; GPIO15–18 are free).
> 2. **Its supply.** VIN on J2 is 5.0 V from the card's buck. If the mini board's power pin is the module's own supply
>    (VBAT, 3.4–4.2 V) instead of a 5 V input, change **R13** (buck feedback bottom) from 10.2k to **14.3k** for 3.8 V.
> 3. **Its UART level.** The ESP32 is 3.3 V. A board with a level shifter is fine (wire its reference pin, VTTL / VIO, to
>    **VREF**). A board that brings out the module's 1.8 V lines directly needs a level shifter, which the card does not
>    have. **Never** put VREF on a power input: it is a reference only.
> 4. **PWRKEY's polarity.** On the module it is an active-low pulse; some boards invert it with a transistor. The card
>    drives it through 1k with a 100k pull-down, so either works from the firmware.
> 5. **The cable's Dupont ends.** J2 is a male header for female ends. If the ends are male, fit a 1 × 12 female socket
>    in J2's holes (same pitch and positions).
> 6. **Its size and antennas.** The area beside J2 is about 38 × 31 mm. If the mini board does not fit, mount it on the
>    case and run the cable to J2. Find which IPEX socket is the main LTE antenna.
>
> Best first: wire the mini board to an ESP32-S3 dev kit on the bench, run it from a 5 V supply that gives 2 A, and get
> it registered with `AT+CPSI?` before ordering the card.

| Files | |
| --- | --- |
| `LTECard.kicad_sch` / `.kicad_pcb` / `.kicad_pro` | The card: 80 × 60 mm, 4 layers, parts on the front (two capacitors on the back). KiCad 10 |
| `LTECard_BOM.csv` | Bill of materials |
| `generate/` | Scripts that produced the files (`gen_sch.py`, `gen_pcb.py`, `drc.py`, `sexp.py`; `refs.json` is written by `gen_sch.py`). Copied from `AudioCarrier/generate/` and adapted. Every footprint is stock KiCad 10, so there is no `gen_footprints.py` or `.pretty` library |

## What's on it

```
AUX 12 V (pins 25-27) ─ 3 × 2.2 µF 100 V ─ TPS54560B (400 kHz) ─ 6.8 µH ─ LTE_5V ─┬─ 3 × 47 µF
AUX GND  (pins 28-30) ─────── all of the buck's grounds, J2 GND ───────────────┘    └─ 470 µF ─ J2 VIN (pin 1)
AUX 12 V ─ Q1 DMP6350S (P-FET) ─ EN_SRC ─ 442k / 90.9k + 5.1 V zener ─ buck EN     Q1 gate: 47k to AUX 12 V, 47k to Q2
GPIO14 BUCK_ON ─ 1k ─ Q2 2N7002 (100k gate pull-down) ─ pulls Q1's gate: GPIO14 high = LTE powered, anything else = off
AUX 12 V ─ 220k / 47k ─ GPIO5 (AUX present: 2.5 V at 14.4 V; about 55 µA with the key off)
+5 V (pins 1, 2) ─ AP7361C-33 ─ +3V3 ─ ESP32-S3, MCP2562 VIO, J2 VREF (a level-shifter reference, not a supply)
ESP32-S3 UART1 TX GPIO41 ──► J2 RXD       RX GPIO42 ◄── J2 TXD       RTS GPIO40 ──► J2 RTS      CTS GPIO39 ◄── J2 CTS
         DTR GPIO38 ──► J2 DTR            RI GPIO21 ◄── J2 RI        (no pull-ups on the UART lines)
         PWRKEY GPIO11 ─ 1k ─► J2 PWRKEY (100k pull-down)   RST GPIO12 ─ 1k ─► J2 RST
         STA GPIO13 ◄─ 1k ─ J2 STA                          BUCK_ON GPIO14 ──► Q2 (LTE power)
CAN: GPIO9 TX / GPIO10 RX ── MCP2562 (VDD 5 V, VIO 3.3 V, STBY low, no termination) ── pins 5 / 6
Slot ID (pin 11): 10k to 3.3 V here, the slot's resistor to GND on the main board ──► GPIO4 (ADC1)
USB-C D+ / D- ── USBLC6-2SC6 ── GPIO20 / GPIO19 (native USB); CC1 / CC2 5.1k to GND; VBUS only to the clamp
```

### ESP32-S3 pins

| GPIO | Function | GPIO | Function |
| --- | --- | --- | --- |
| 41 | UART1 TX → J2 RXD | 9 | CAN TX (TWAI) |
| 42 | UART1 RX ← J2 TXD | 10 | CAN RX (through 1k) |
| 40 | UART1 RTS → J2 RTS | 4 | Slot ID (ADC1_CH3) |
| 39 | UART1 CTS ← J2 CTS | 5 | AUX present (ADC1_CH4): AUX 12 V through 220k / 47k |
| 38 | DTR out (hold low) | 1 | LED D1, LTE |
| 21 | RI in | 2 | LED D2, Wi-Fi |
| 11 | PWRKEY out (1k, 100k pull-down) | 19 / 20 | USB D− / D+ |
| 12 | RST out (1k) | 43 / 44 | TXD0 / RXD0, debug serial J5 |
| 13 | STA in (1k) | 0 | BOOT button (strap) |
| 14 | BUCK_ON out: LTE power (high = on) | EN | RESET button, 10k / 1 µF |

Not used: the strapping pins GPIO3, 45, 46 (and GPIO0 except for BOOT), the octal-PSRAM pins GPIO35–37, GPIO47 / 48.
UART1 runs through the GPIO matrix (its default pins are the USB pins).

### Grounds: AUX GND is not GND

On the main board AUX GND meets GND **only at NT1**, at the power entry. If this card joined them too, the two would
form a loop through NT1, and AUX return current (this card's and every other card's) would share the slot GND pins and
the main board's logic ground. So **the card does not join them**: there is no net tie.
- **AUX side (AUX_GND):** the buck and everything around it, the 470 µF, and J2's GND pin (the LTE board's ground). AUX_GND has
  its own pours on F, In2 and B over the buck area (stitched with AUX_GND vias), 0.8 mm tracks elsewhere.
- **Logic side (GND):** the ESP32, CAN, USB, LDO. In1 is a solid GND plane under the whole card, the buck included
  (it is only a reference plane there: nothing of the AUX side connects to it).
- Only logic signals cross between the two (UART, control lines through 1k, the AUX-present divider). The offset
  between the grounds is the voltage drop on the main board between the card and NT1 (tens of mV), well inside the
  logic margins.
- **On the bench:** a card powered without the main board needs AUX GND and GND joined at the supply, or the core
  board's ground floats.
- **The LTE board's other pins:** the mini board joins its ground to the module's, so no other wire of the cable may
  go to a GND of the logic side (J5 pin 1, a USB shell).

## Slot connector (J1)

| Pins | Signal | Used |
| --- | --- | --- |
| 1 / 2 | +5 V | ESP32-S3, CAN, 3.3 V regulator |
| 3 / 4, 7, 19 / 20 | GND | logic ground |
| 5 / 6 | CANH / CANL | MCP2562 |
| 11 | slot ID | 10k to 3.3 V, GPIO4 |
| 25 / 26 / 27 | AUX 12 V | the LTE buck |
| 28 / 29 / 30 | AUX GND | the LTE buck and LTE board return |
| 8, 9, 10, 12–18, 21–24 | switched / constant 12 V, 3.3 V, WAKE, LAMP, REV, links, audio bus | not connected |

| Other connectors | | |
| --- | --- | --- |
| J2 | LTE mini board cable, 1 × 12 male header, vertical. Pin 1 at the bottom: 1 VIN, 2 GND, 3 TXD, 4 RXD, 5 PWRKEY, 6 RST, 7 DTR, 8 RI, 9 STA, 10 RTS, 11 CTS, 12 VREF (names on the silkscreen; TXD is the module's output) | each wire of the kit's cable on the pin of the same name |
| J4 | USB-C, mid-mount, left edge (Amphenol 12401948E412A) | native USB: flash and serial console. The card is powered from the slot |
| J5 | debug serial, 1 × 3 right angle, left edge | 1 GND, 2 TX0 (to the adapter's RX), 3 RX0. 3.3 V logic, not a supply |
| SW1 / SW2 | RESET / BOOT, beside the USB-C | Flash: hold BOOT, tap RESET (only needed if the USB-JTAG is not answering) |

## Board

- **Outline:** 80 × 60 mm, no mounting holes. A notch in the left edge for the mid-mount USB-C (it is in the
  footprint's own Edge.Cuts).
- **Slot header (J1):** placed exactly as on the audio card (`PinHeader_2x15_P2.54mm_Horizontal`, pin 1 17.78 mm right
  of the centre, the pins counting to the left, its body on the bottom edge); `gen_pcb.py` checks the orientation from
  the pads.
- **Top left:** the module, antenna end on the top edge at the corner, with the stock footprint's keep-out (no copper,
  vias or parts on any layer, 15 mm to its right; nothing on the back under it). Keep metal away from that corner of
  the case. J2 starts right of the keep-out.
- **Top right:** J2 (pin 1, VIN, at the bottom by the 470 µF) and right of it a clear area (about 38 × 31 mm, nothing
  placed on F) where the mini board can sit on foam tape. The cable's Dupont ends on J2 stand about 17 mm, under the
  20 mm parts-side limit.
- **Left edge:** LEDs (under the module), USB-C, RESET / BOOT, the debug header.
- **Bottom:** the buck by the AUX pins (25–30), the 470 µF under J2's VIN pin, the CAN transceiver and
  the 3.3 V regulator by pins 1–6.
- **Back:** only the module's 22 µF / 100 nF (C3 / C4), behind its 3V3 pin: there is no room between the module's pads
  and the edge.
- **Layers:** F signal, In1 solid GND, In2 signal / pours, B signal. 0.2 mm tracks, 0.13 mm clearance, 0.6 / 0.3 mm
  vias (as the audio card). Net classes as on the main board: Power 0.3 mm (GND, +5V, +3V3); Aux 1.0 mm / 0.2 mm
  (AUX12, LTE_5V); AuxGnd 0.8 mm / 0.2 mm (AUX_GND); Switch 1.0 mm / 0.2 mm (BUCK_SW).
- **Antenna (LTE):** nothing RF on the card: an IPEX-to-SMA pigtail from the mini board's main LTE socket to the case
  panel, then an external LTE antenna. The FPC antenna in the kit is for the bench.

## Status

**Rev B, 2026-12-11: schematic and PCB regenerated.** `gen_sch.py` writes the rev B schematic (67 parts: J3, the
NET resistor and the rev A core board's unused pins gone; J2 is the mini board's header; Q1 / Q2 and four resistors
switch the buck from GPIO14, because AUX is constant; the AUX-present divider now reads AUX 12 V). ERC in KiCad 10.0.8:
**no errors**; the warnings are off-grid pins, library-table notices and the generated symbol library. `gen_pcb.py`
placed and routed it with Freerouting 1.9.0 (659 tracks and vias, no hand edits); DRC with the schematic parity
check: **0 errors, 0 unconnected**, warnings only (21 silkscreen-past-the-edge, 3 silkscreen overlaps, and 62
footprint-library notices). `fab/` holds the rev B Gerbers. The BOM is rev B. **Not ordered:** check the mini board
first (above).

![LTE card rev B, 3D render of the routed PCB](../assets/readme/board_lte.png)

The mini board is not modelled: it sits on foam tape in the labelled area on the right, and its cable lands on J2.

Rev A (below) for the record.

**Schematic: done** (63 parts, ERC: no errors; the warnings are off-grid pins and the generated `LTECard` symbol
library not being in the library table). **PCB: placed and routed** by `gen_pcb.py` (Freerouting 1.9.0 plus the
script's finisher and stitching, no hand edits). DRC with the schematic parity check (2026-10-01): **0 errors,
0 unconnected**, warnings only: 21 silkscreen-past-the-edge (J1, J4 and J5 stick out of the outline on purpose), 2 LED
legend / LED outline overlaps, and the module footprint differing from the library (its 0.2 mm ground-pad vias are
opened to 0.3 mm). Three short pieces of the switch node were necked to 0.6 mm by the router at the pads.
**Not ordered:** the mini board items above come first.

Also check before ordering:
- the buck: L1's ratings (Isat ≥ 5 A, Irms ≥ 3 A); the compensation is the main board's (TI typical application for
  7.2 µH and 3 × 47 µF) with a 6.8 µH inductor and the 470 µF electrolytic added at the load: check the loop (TI
  WEBENCH, or a load-step test) once the parts are known.
- pin 1 of J1 against the main board's slot in KiCad's 3D viewer, and the USB-C notch against the case.
- the module's ground-pad vias were opened from the footprint's 0.2 mm to 0.3 mm drills (the board's minimum).

## Regenerating

KiCad 10 with its stock libraries, numpy in KiCad's python, and Freerouting **1.9.0** (Java 17 or newer; it opens its
window while it routes). Temp files go to `$TMPDIR` with `ltecard` in their names.

```bash
KIPY=/Applications/KiCad/KiCad.app/Contents/Frameworks/Python.framework/Versions/Current/bin/python3
python3 generate/gen_sch.py        # also writes generate/refs.json (part groups for placement)
JAVA=/opt/homebrew/opt/openjdk@17/bin/java $KIPY generate/gen_pcb.py --route freerouting-1.9.0.jar   # place, route, fill
python3 generate/drc.py
```

`FR_PASSES` sets Freerouting's pass limit (default 120). `--stitch` / `--fill` re-run only the ground stitching / zone
fill on the routed board. Hand fixes after the routing (if any) are listed under [Status](#status) and are lost on a
re-run.
