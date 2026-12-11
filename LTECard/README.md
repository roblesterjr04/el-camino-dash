# LTE gateway card (rev B)

<!-- board renders -->
<table><tr>
<td width="50%"><img src="images/render_iso.jpg" alt="LTECard, parts side (KiCad 3D render)"></td>
<td width="50%"><img src="images/render_top.jpg" alt="LTECard, top (KiCad 3D render)"></td>
</tr></table>

<sub>KiCad 3D renders of the generated board (parts side, top), made with <code>kicad-cli pcb render</code>. Parts without a 3D model in KiCad's library (plug-in modules, the screens) are not shown.</sub>
<!-- board renders -->

A **slot card** for the DigiDash rev 2 board: **80 × 60 mm, 2 layers**, standing on edge in a 2×15 slot, its right-angle
header on the bottom edge (`docs/hardware/accessory_ports.md`, rev 2 section). Spec: [`docs/hardware/lte_card.md`](../docs/hardware/lte_card.md).
It goes in **any slot**. On it:
- an **ESP32-S3-WROOM-1-N16R8** module (16 MB flash, 8 MB octal PSRAM), antenna at the top-left corner
- the area for a **SIMCom A7670G-LABE core board** (LTE Cat-1 + 2G + voice, its own SIM slot and IPEX antenna
  sockets, about 32 × 32 mm), which lies on foam tape in the upper right, module side down. The cable that comes
  with it (MX1.25 at the board's "TO MCU" connector, single Dupont sockets at the other end) plugs onto **J2**, a
  1 × 7 2.54 mm right-angle pin header. Its 4-pin USB connector is not used
- a **TPS54560B buck** making the core board's **3.8 V supply (LTE_VDD)** from **AUX 12 V** (slot pins 25–30), with
  470 µF bulk at J2. AUX is **constant** (on with the key off), so the **ESP32 switches the buck** (GPIO14, through
  Q1 / Q2, as on the AI card and LTECard2): with the ESP32 off, the core board has no power
- two **SN74LVC1T45** level shifters for the UART (3.3 V ↔ LTE_VDD), their directions set by the ESP32
- an **MCP2562** CAN transceiver and an **AP7361C-33** 3.3 V regulator, both from the slot's 5 V
- **USB-C** (mid-mount, left edge) to the ESP32-S3's native USB, **BOOT** and **RESET** buttons, a **debug serial**
  header, two LEDs

CAN node from its slot (`0x14 + (slot − 1)`). Firmware: `docs/hardware/lte_card.md`, "Firmware".

**Rev B (2026-12-09)** replaces rev A's guessed core board (23 pins on two 2.54 mm rows, on sockets) with the real
A7670G-LABE board, which has no pin headers, and goes from 4 layers to 2.

**Other LTE boards:** [`LTECard2`](../LTECard2/README.md) (rev C) takes a SIM7600 breakout or another board with a
UART as well as this one, with jumpers for the supply and the I/O level (4 layers). Fit one card or the other.

> ## Check the core board before ordering
>
> From the vendor's pinout picture, the **TO MCU** connector carries SLEEP, STATUS, power switch (L off, H on), MCU_TX,
> MCU_RX, GND and VDD (+1.2 to 4.2 V). The card rests on assumptions about it. Check them on the board in hand, then
> edit the constants and re-run (see [Regenerating](#regenerating)):
>
> 1. **VDD is the board's supply** (decided 2026-12-09). The card gives it **3.8 V** at up to about 2 A in bursts. Bench
>    test: 3.8 V from a current-limited supply (2.5 A) on VDD and GND only, nothing on the USB connector, then the
>    power-switch pin high. The module should start (STATUS high, the network LED blinking). If it needs the USB
>    connector's 5 V as well, the card must change (a second cable from the buck at 5 V).
> 2. **Logic level.** The card assumes the board's logic pins follow VDD (3.8 V): the UART goes through U6 / U7 with
>    their B side on LTE_VDD, STATUS comes in through 10k. Measure STATUS high and the idle level of the board's TX line.
>    If they are 3.3 V, U6 / U7 still work. If they are 1.8 V, U6 / U7's VCCB must come from the board instead (no pin
>    for that on this connector: a level-shifter change).
> 3. **Which Dupont wire is which.** J2 is numbered in the vendor table's order (1 SLEEP, 2 STATUS, 3 PWR, 4 MCU_TX,
>    5 MCU_RX, 6 GND, 7 VDD) and each pin is named on the silkscreen; plug each wire by its signal. Identify the wires
>    with a meter before powering: GND beeps to the SIM holder's shell and the antenna sockets' outer contacts. A wire
>    on the wrong pin can put 3.8 V on SLEEP or ground STATUS.
> 4. **The cable's current.** VDD's bursts (about 2 A) go through one 1.25 mm contact at the board end and one Dupont
>    contact. Check VDD at the board end during a call or a data burst (it must stay above 3.4 V). If it sags, double
>    the GND and VDD wires or solder them.
> 5. **STATUS and SLEEP polarity.** SLEEP is held low by the card (assumed awake): check it against the AT manual's DTR
>    description.
> 6. **MCU_TX / MCU_RX.** The picture doesn't say whose TX "MCU_TX" is. It doesn't matter here: each line has its own
>    level shifter and the firmware sets both directions (see GPIO39 / 40 below).
> 7. **Size, height and cable length.** The area on the card is 32.5 × 31.5 mm (`CORE_*` in `generate/gen_pcb.py`), with
>    the TO MCU connector toward the left and the SIM slot toward the right edge. The Dupont sockets lie on J2's pins in
>    the strip left of it (`PLUG_ZONE`). Check the outline, the height lying module side down (well under the 20 mm
>    limit) and that the cable is long enough (about 60 mm) without a big loop.
> 8. **Antennas.** On the A7670G only the **4G** IPEX (main antenna) and the **CAT1 BT** one are used. **CAT1 GPS** only
>    works on a module with GNSS (the GPS card does that job), and **NB GPS** is for the SIM7000 / 7070 versions.

| Files | |
| --- | --- |
| `LTECard.kicad_sch` / `.kicad_pcb` / `.kicad_pro` | The card, rev B: 80 × 60 mm, 2 layers, parts on the front only. KiCad 10 |
| `LTECard_BOM.csv` | Bill of materials (`generate/gen_bom.py`) |
| `fab/` | Gerbers, drill, placement and JLC CPL (`python3 ../tools/fab_export.py LTECard`), exported 2026-12-10. `fab/LTECard_BOM_PCBWay.csv` is the assembler's BOM; `fab/assembly/` its SMD-only set (`tools/smd_only.py`) |
| `generate/` | `gen_sch.py`, `gen_pcb.py`, `gen_bom.py`, `maze.py`, `drc.py`, `sexp.py`; `refs.json` is written by `gen_sch.py`. `gen_pcb.py` and `maze.py` come from `AICard/generate/` (the two-layer version of rev A's). Every footprint is stock KiCad |

## What's on it

```
AUX 12 V (pins 25-27) ─ 3 × 2.2 µF 100 V ─ TPS54560B (400 kHz, 3.8 V) ─ 6.8 µH ─ LTE_VDD ─┬─ 3 × 47 µF
AUX GND  (pins 28-30) ─────── all of the buck's grounds, J2 GND ─┘                          └─ 470 µF ─ J2 pin 1 (core board VDD)
AUX 12 V ─ Q1 DMP6350S (P-FET) ─ EN_SRC ─ 442k / 90.9k + 5.1 V zener ─ buck EN     Q1 gate: 47k to AUX 12 V, 47k to Q2
GPIO14 BUCK_ON ─ 1k ─ Q2 2N7002 (100k gate pull-down) ─ pulls Q1's gate: GPIO14 high = LTE powered, anything else = off
AUX 12 V ─ 220k / 47k ─ GPIO5 (AUX present: 2.5 V at 14.4 V; about 55 µA with the key off)
+5 V (pins 1, 2) ─ AP7361C-33 ─ +3V3 ─ ESP32-S3, MCP2562 VIO, U6 / U7 A side
J2 (core board TO MCU cable, 1 × 7 2.54 mm right angle, Dupont):
         GPIO41 ── U6 74LVC1T45 (DIR GPIO39) ── MCU_RX      GPIO42 ── U7 74LVC1T45 (DIR GPIO40) ── MCU_TX
         (A side 3.3 V, B side LTE_VDD; DIR high = ESP32 to the board; 100k pull-downs: both toward the ESP32 at reset)
         GPIO11 ─ 1k ─► power switch (H = on, 100k pull-down: off until the firmware raises it)
         GPIO38 ─ 1k ─► SLEEP (100k pull-down: awake)       GPIO13 ◄─ 10k ─ STATUS
         VDD = LTE_VDD (3.8 V), GND = AUX_GND
CAN: GPIO9 TX / GPIO10 RX ── MCP2562 (VDD 5 V, VIO 3.3 V, STBY low, no termination) ── pins 5 / 6
Slot ID (pin 11): 10k to 3.3 V here, the slot's resistor to GND on the main board ──► GPIO4 (ADC1)
USB-C D+ / D- ── USBLC6-2SC6 ── GPIO20 / GPIO19 (native USB); CC1 / CC2 5.1k to GND; VBUS only to the clamp
```

### ESP32-S3 pins

| GPIO | Function | GPIO | Function |
| --- | --- | --- | --- |
| 41 | UART1, line A (U6) → core MCU_RX (TX by default) | 9 | CAN TX (TWAI) |
| 42 | UART1, line B (U7) ← core MCU_TX (RX by default) | 10 | CAN RX (through 1k) |
| 39 | U6 direction (high = to the board) | 4 | Slot ID (ADC1_CH3) |
| 40 | U7 direction | 5 | AUX present (ADC1_CH4): AUX 12 V through 220k / 47k, read before the buck is on |
| 14 | BUCK_ON: high turns the LTE buck on (Q2 → Q1) | | |
| 11 | Power switch out (1k, 100k pull-down) | 1 / 2 | LEDs D1 (LTE), D2 (Wi-Fi) |
| 38 | SLEEP out (1k, 100k pull-down) | 19 / 20 | USB D− / D+ |
| 13 | STATUS in (10k) | 43 / 44 | TXD0 / RXD0, debug serial J5 |
| 0 | BOOT button (strap) | EN | RESET button, 10k / 1 µF |

Not used: the strapping pins GPIO3, 45, 46 (and GPIO0 except for BOOT), the octal-PSRAM pins GPIO35–37, GPIO47 / 48,
and GPIO12, 21.

**UART direction:** at start-up both level shifters point toward the ESP32 (DIR low), so nothing drives against the
board. The firmware sets GPIO41 as TX and turns U6 toward the board (GPIO39 high), sends `AT` at 115200, and with no
`OK` turns both round (GPIO41 RX, U6 toward the ESP32; GPIO42 TX, GPIO40 high). There is no RTS / CTS on this board:
run PPP at 921600 baud or below with large UART buffers (the PSRAM has room). A module that stops answering is reset by
switching its power off and on.

### Grounds: AUX GND is not GND

On the main board AUX GND meets GND **only at NT1**, at the power entry. If this card joined them too, the two would
form a loop through NT1, and AUX return current (this card's and every other card's) would share the slot GND pins and
the main board's logic ground. So **the card does not join them**: there is no net tie.
- **AUX side (AUX_GND):** the buck and everything around it, the 470 µF, and J2's GND pin (the core board's ground).
  AUX_GND has its own pours on F and B over the buck area (`AUX_REGION`), joined by their own vias.
- **Logic side (GND):** the ESP32, CAN, USB, LDO and the level shifters (their LTE_VDD-side 100 nF go to GND: AC only).
  GND pours fill F and B everywhere else, joined by a grid of stitching vias.
- Only logic signals cross between the two (UART through U6 / U7, control lines through 1k / 10k, the AUX-present
  divider, BUCK_ON through Q2, whose source is on AUX_GND). The offset between the grounds is the voltage drop on the main board between the card and NT1 (tens of
  mV), well inside the logic margins.
- **On the bench:** a card powered without the main board needs AUX GND and GND joined at the supply, or the core
  board's ground floats.

## Slot connector (J1)

| Pins | Signal | Used |
| --- | --- | --- |
| 1 / 2 | +5 V | ESP32-S3, CAN, 3.3 V regulator |
| 3 / 4, 7, 19 / 20 | GND | logic ground |
| 5 / 6 | CANH / CANL | MCP2562 |
| 11 | slot ID | 10k to 3.3 V, GPIO4 |
| 25 / 26 / 27 | AUX 12 V (constant) | the LTE buck, through Q1 |
| 28 / 29 / 30 | AUX GND | the LTE buck and core board return |
| 8, 9, 10, 12–18, 21–24 | switched / constant 12 V, 3.3 V, WAKE, LAMP, REV, links, audio bus | not connected |

| Other connectors | | |
| --- | --- | --- |
| J2 | LTE core board cable, 1 × 7 male header, 2.54 mm, right angle (through-hole), pins pointing up | 1 SLEEP, 2 STATUS, 3 PWR, 4 MCU_TX, 5 MCU_RX, 6 GND, 7 VDD (named on the silkscreen) |
| J4 | USB-C, mid-mount, left edge (Amphenol 12401948E412A) | native USB: flash and serial console. The card is powered from the slot |
| J5 | debug serial, 1 × 3 right angle, left edge | 1 GND, 2 TX0 (to the adapter's RX), 3 RX0. 3.3 V logic, not a supply |
| SW1 / SW2 | RESET / BOOT, beside the USB-C | Flash: hold BOOT, tap RESET (only needed if the USB-JTAG is not answering) |

## Board

- **Outline:** 80 × 60 mm, no mounting holes. A notch in the left edge for the mid-mount USB-C (it is in the
  footprint's own Edge.Cuts).
- **Slot header (J1):** as on the other cards (`PinHeader_2x15_P2.54mm_Horizontal`, pin 1 17.78 mm right of the centre,
  the pins counting to the left, its body on the bottom edge); `gen_pcb.py` checks the orientation from the pads.
- **Top left:** the module, antenna end on the top edge, 4 mm from the corner, with the stock footprint's keep-out. Its
  22 µF / 100 nF (C3 / C4) are left of its 3V3 pin, on the front: rev A had them on the back.
- **Top right:** the core board's area (silkscreen outline, nothing placed under it). Its TO MCU connector faces J2,
  its SIM slot the right edge (swapping the SIM means pulling the card).
- **Middle:** J2, under the ESP32's right side, its pins pointing up into an empty strip where the Dupont sockets lie
  (about 5 mm tall; a vertical header would stand over 20 mm with the sockets on). Below it, in the AUX region, the
  3.8 V buck and the 470 µF; the 3.8 V runs from the 470 µF to J2 pin 7 on a locked 1 mm track drawn before the
  router runs.
- **Left edge:** LEDs (under the module), USB-C, RESET / BOOT, the debug header.
- **Bottom right:** the CAN transceiver and the 3.3 V regulator by pins 1–6.
- **Layers:** 2. F and B carry signals plus GND pours (AUX_GND pours over the AUX region), joined by stitching vias; GND
  is left to the pours, not routed. No tracks on B under the ESP32's pads. 0.2 mm tracks, 0.13 mm clearance, 0.6 / 0.3 mm
  vias. Net classes: Power 0.3 mm (GND, +5V, +3V3); Aux 0.8 mm (AUX12); LteVdd 1.0 mm (LTE_VDD); AuxGnd 0.8 mm
  (AUX_GND); Switch 1.0 mm (BUCK_SW).
- **Antenna (LTE):** nothing RF on the card: an IPEX-to-SMA pigtail from the core board's 4G socket to the case panel.

## Status

**Rev B: drawn, routed, not ordered** (2026-12-09, KiCad 10).
- **AUX switch (2026-12-10):** the change that AUX is constant (commit d1e6c19) had gone only into the board that
  became LTECard2 when the two LTE cards were merged; it is ported here: Q1 / Q2, R24–R27 added, R10 fed from Q1,
  the AUX-present divider moved from LTE_VDD (22k / 33k) to AUX 12 V (220k / 47k). Hand-edited on the routed board
  (new parts in the free space bottom left, short tracks, `maze.py` for the rest; C23 moved beside R22 so its ground
  reaches the plane, one GND track C21 → plane). Still 2 layers, DRC the same as before the change.
- **Schematic:** 75 parts, ERC: no errors (warnings: off-grid pins, the generated `LTECard` symbol library not in the
  table).
- **PCB:** placed and routed by `gen_pcb.py` (Freerouting 1.9.0, then the script's joiner and stitching). DRC with the
  schematic parity check: **0 unconnected**, **1 error**, the rest warnings:
  - the error: **U1 / J2 courtyards overlap**. The stock ESP32-S3-WROOM-1 courtyard is one rectangle the full width of
    its antenna keep-out (to x 37.6) down to the module's bottom; J2's pin tips reach into it below the keep-out. Nothing
    physical meets: the module body ends 0.1 mm left of J2's courtyard. Accepted.
  - warnings: silkscreen past the edge (J1, J4, J5 stick out on purpose), silk over copper / overlapping, 0.6 mm pin
    names under J2 below the 0.7 mm text minimum, the module footprint differing from the library (its 0.2 mm
    ground-pad vias opened to 0.3 mm, and J4's pads narrowed by `tools/mask_dams.py`).
- **Hand fixes after the router (lost on a re-run):** the router's joiner had run a GND track out through the USB-C
  notch; removed, and J4's top GND pads (A1 / B12) joined to its shell pad and, with `maze.py` (0.15 mm), to SW1 pin 2.
  One duplicate GND via removed. The locked 3.8 V pre-route was blocked, so the router drew LTE_VDD (1 mm, necked to
  0.6 mm only in a few stubs under 0.5 mm at pads).
- **Mask dams** run (`tools/mask_dams.py LTECard`: J4's 8 fine-pitch pads to 0.28 mm).

Before ordering: the core board checks above, then:
- the buck at 3.8 V: L1's ratings (Isat ≥ 5 A, Irms ≥ 3 A); the compensation is the main board's 5 V one (TI typical
  application) with 6.8 µH and the 470 µF at the load: check the loop (TI WEBENCH, or a load-step test with 2 A bursts).
  The A7670's absolute maximum is about 4.7 V: check the overshoot when a burst ends.
- pin 1 of J1 against the main board's slot in KiCad's 3D viewer, and the USB-C notch against the case.
- the module's ground-pad vias were opened from the footprint's 0.2 mm to 0.3 mm drills (the board's minimum).
- PCBWay BOM: `fab/LTECard_BOM_PCBWay.csv` (LCSC numbers, stock 2026-12-10). U3 (AP7361C-33E-13) was out of stock at
  LCSC: other suppliers have it; no AMS1117 in its place (different pinout). Every part is SMD except J1, J2 and J5.

## Regenerating

KiCad 10 with its stock libraries (its python has pcbnew and numpy), and Freerouting **1.9.0** on **Java 17** (give the
jar's absolute path: it runs from `$TMPDIR`; the repo has one in `DigiDash2/generate/`). Temp files go to `$TMPDIR` with
`ltecard` in their names.

```bash
KIPY=/Applications/KiCad/KiCad.app/Contents/Frameworks/Python.framework/Versions/Current/bin/python3
python3 generate/gen_sch.py        # also writes generate/refs.json (part groups for placement)
JAVA=/opt/homebrew/opt/openjdk@17/bin/java FR_PASSES=120 $KIPY generate/gen_pcb.py --route /abs/path/freerouting-1.9.0.jar
KICAD_CLI=/Applications/KiCad/KiCad.app/Contents/MacOS/kicad-cli python3 generate/drc.py
KICAD_CLI=/Applications/KiCad/KiCad.app/Contents/MacOS/kicad-cli python3 generate/gen_bom.py
```

Without `--route`, `gen_pcb.py` only places. `--stitch` / `--fill` re-run only the ground stitching / zone fill on the
routed board. What the router leaves open is finished with `generate/maze.py` (from the AI card; see
`AICard/README.md`, Regenerating, for its options). Hand fixes after the routing (if any) are listed under
[Status](#status) and are lost on a re-run.
