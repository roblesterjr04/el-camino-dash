# DigiDash bench board, through-hole (rev TH-A)

The [bench board](../BenchBoard/) with **every part through-hole**, laid out to be **milled at home** on double-sided
copper-clad board, with **no plated holes**: two card slots and one round screen on one CAN bus, 12 V in, a USB-CAN header. Same circuit, same
slot pinout, same screen header, same jumpers and the same net names as `BenchBoard/`; only the parts that had no
through-hole twin changed.

- **140 × 100 mm, copper on both sides**, every part on the top. Fits a 100 × 160 mm (Eurocard) blank
- **Hobby-mill rules:** tracks 0.6 mm (signals) to 1.2 mm (12 V, 5 V, AUX), **0.4 mm clearance** everywhere, pads 1.9 mm
  or larger, no track between the pins of a header or an IC. Drills: **0.8, 1.0, 1.2, 1.5 mm** (and 3.2 mm for the
  mounting holes), nothing plated
- **Every part is soldered on the bottom only.** No top track ever reaches a part's pad (its top ring stays bare,
  under the part where an iron can't reach), so the board needs no plated holes and no top-side joints at parts
- **The sides meet only at vias**, each a short bare wire (a rivet) through a 1.0 mm hole, soldered on both sides,
  and never under a part. `mill/BenchBoardTH_vias.csv` lists them
- **Why two sides:** the slot bus. A slot's pin n meets the other slot's pin n, and between two parallel 2×15 sockets
  that can't be drawn on one layer without crossings. A one-sided try needed some 60 long jumper wires

| Files | |
| --- | --- |
| `BenchBoardTH.kicad_sch` / `.kicad_pcb` / `.kicad_pro` | The board. KiCad 10 |
| `BenchBoardTH_BOM.csv` | Parts list, every part through-hole with maker and part number (`python3 generate/gen_bom.py`) |
| `mill/` | What to mill and drill: top and bottom copper, outline and silkscreen Gerbers, one Excellon drill file, 1:1 PDFs of both copper sides for toner transfer, the assembly drawing, the via list (`generate/mill_export.py`) |
| `BenchBoardTH.pretty/` | The radial PTC footprint and the through-hole net tie (two pads joined by a copper bridge on the bottom) |
| `generate/` | `gen_sch.py`, `gen_pcb.py`, `gen_bom.py`, `mill_export.py`, `drc.py`, `sexp.py`: the bench board's generators, turned through-hole and plating-free |

**Firmware:** none on the board. The screen runs [`firmware/esp32_p4_display`](../firmware/esp32_p4_display/); each
card runs its own (see [`HARDWARE.md`](../HARDWARE.md)).

## What changed from BenchBoard

| BenchBoard (SMD) | Here (through-hole) | Why |
| --- | --- | --- |
| TPS563201 buck, 3.3 µH, 2 × 22 µF, feedback divider | **Traco TSR 2-2450** module (5 V, 2 A, 7805 pinout), 47 µF in and out | No through-hole 3 A buck IC that small. The module also takes **6.5–36 V in** (the buck's limit was 17 V). 2 A covers a screen and two cards (each slot's 5 V has a 0.5 A PTC) |
| AP2112K-3.3 | **LD1117V33** (TO-220), 47 µF out | About 0.5 W at the 3.3 V load here: no heatsink |
| MCP2562-E/SN | **MCP2562-E/P** (DIP-8) | Same part, DIP |
| 2N7002 | **2N7000** (TO-92, legs spread to 2.54 mm) | Same part, TO-92 |
| SS34 | **1N5822** | 3 A Schottky, axial |
| 1206 / 1812 PTCs | **Bourns MF-R** radial (MF-R050, -R010, -R020, -R150) | Same holding currents; the 0.5 A ones are rated 60 V, so the slots' switched 12 V no longer needs a special part |
| 0603 resistors, capacitors | 1/4 W metal film on 10.16 mm (a track fits between the legs), 100 nF on 5 mm, 47 µF 35 V electrolytics | |
| Barrel jack (PJ-063AH) | **2-way screw terminal**, 5.08 mm | The jack's flat pins need slots a hand drill can't make. A barrel-to-screw-terminal pigtail takes the bench adapter |
| 3.5 mm PCB jack (SJ1-3523N) | **3-pin header**: L R G | Slotted pins again. Put a 3.5 mm jack on flying leads (tip L, ring R, sleeve G) |
| Net ties NT1 / NT2 (SMD) | Through-hole net ties: two pads, a copper bridge on the bottom | AUX GND and audio GND still meet GND at one point each |
| 2 layers, plated vias, GND pours both sides | 2 layers, **riveted** vias, GND pour on the bottom only | A top pour would touch the parts' unsoldered top rings |

Everything else is as `BenchBoard/`: slot 1 and slot 2 (DigiDash2's 2×15 socket, 25.4 mm apart, same pinout, slot IDs
1k and 3.3k so the cards come up as nodes 0x14 and 0x15), the screen's right-angle 2×20 header on the bottom edge
with the same pad-to-screen-pin mapping (pad p meets screen pin 40 − p odd / 42 − p even), and the jumpers, LEDs and
headers in the table below. The [bench board's README](../BenchBoard/README.md) explains the screen mapping, the
standoffs and the screen's USB rule; all of it holds here.

## Connectors, jumpers, LEDs

| Ref | Silk | What it is |
| --- | --- | --- |
| J1 | +12V GND | 2-way screw terminal, 12 V in. A **12 V, 3 A** adapter; **36 V at most** (the module's limit). 1N5822 reverse-polarity diode behind it |
| J7 | CAN H L G | USB-CAN adapter |
| J8 | TERM | Fitted = 120 Ω across the bus here. Terminate the adapter's end too |
| J2 | IGN | Fitted = key on: switched 12 V to the slots (pin 8). Pull it to test a card's key-off behaviour |
| J5 | LAMP | Fitted = dash lights on: the slots' LAMP level (pin 13) goes to 3.3 V and the screen's illumination pin (GPIO24) goes low (dim) |
| J6 | REV | Fitted = in reverse: the slots' REV level (pin 14) goes to 3.3 V and the screen's reverse trigger (GPIO25) goes low |
| D3 | WAKE | Lit while a card holds the slots' WAKE line high |
| D2 | PWR | 5 V present |
| J3, J4 | SLOT 1, SLOT 2 | Card slots, cards on edge with their parts side toward the top edge |
| J9 | SCREEN | The screen's 40-pin socket plugs onto this right-angle header |
| J10 | ROLE L C R | Jumper 1-2 = **left**, 2-3 = **right**, none = **center** |
| J11 | SENS | Sensor serial in (from the sensor card's J8), 10k / 20k divider to the screen's GPIO5 |
| J12 | 3V3 TX RX G | Serial port for a GPS puck, JST PH 4 pin: TX out = screen GPIO3, RX in = screen GPIO2 |
| J13 | SCL SDA G | Cluster I2C (screen GPIO48 / GPIO47, 4.7k pull-ups) |
| J14 | BCK WS MIC RET MCLK G | I2S rail probe (slot pins 15–18, 24) |
| J15 | AUDIO L R G | The slots' audio bus (21 L, 22 R, 23 audio GND) |

Tall parts (PTCs, electrolytics, the TO-220, the module) stay out of the 12 mm north of each socket, where a card's
parts side hangs over the board; only axial resistors sit there.

## Making it

1. **Drill the four 3.2 mm mounting holes first**, through the blank into the spoil board, and pin the blank on
   them. They line the two sides up.
2. **Mill the top copper** from `mill/gerbers/BenchBoardTH-F_Cu.gtl`. A 0.2–0.3 mm V-bit and two isolation passes do
   it; the narrowest gap is 0.4 mm.
3. **Flip the blank** about the board's vertical centre line onto the same pins and **mill the bottom** from
   `mill/gerbers/BenchBoardTH-B_Cu.gbl`. Like every KiCad layer it is drawn seen from the top: mirror it in your CAM
   tool about the same line (FlatCAM: *Mirror*, axis Y, around the board's centre; pcb2gcode: `--mirror-axis`).
   - Etching instead: print `mill/BenchBoardTH_top_copper_1to1.pdf` and `mill/BenchBoardTH_bottom_copper_1to1.pdf`
     at 100 % (no "fit to page"), check the 100 mm side with a ruler, and lay each face down on its side for toner
     transfer (both are already mirrored for that). Line them up on the mounting holes.
4. **Drill** from `mill/gerbers/BenchBoardTH.drl` (every hole, mm, origin at the bottom-left corner seen from the top;
   drill from the bottom with the bottom's mirroring, or from the top as drawn). Bits: 0.8 (resistors, capacitors,
   DIP, TO-92, JST), 1.0 (headers, sockets, net ties, vias), 1.2 (TO-220, the module), 1.5 (the 1N5822, the screw
   terminal).
5. **Cut the outline** (`BenchBoardTH-Edge_Cuts.gm1`).
6. **Rivet the vias first**, before the parts hide them: a piece of bare tinned wire (0.6–0.8 mm, or a resistor's
   cut leg) through each via, soldered top and bottom, trimmed flush. `mill/BenchBoardTH_vias.csv` lists them. Ring
   each one out top to bottom with a meter.
7. **Then the parts**, lowest first: resistors, the 1N5822, capacitors, TO-92s, the DIP-8 (a socket is fine), PTCs,
   headers and sockets, the LD1117 and the TSR module, the screw terminal. **Every part is soldered on the bottom
   only**; its top ring connects to nothing.
8. **Before plugging anything in:** 12 V on J1 with nothing in the slots and no screen: PWR lit, 5 V on J9 pins 2 / 4
   (screen pins), 3.3 V on J12 pin 1, nothing warm. Then a card, then the screen.

## Status

@@STATUS@@

### Check before building

- **The screw terminal's wire entry** faces the top edge in the layout; if your terminal block opens the other way,
  turn it around in `gen_pcb.py` (`J1` in `FIXED`).
- **The TSR 2-2450's pinout** (Vin, GND, Vout, as a 7805) against the module in hand; a Recom R-78-series module with
  the same pinout fits the same holes (watch its current: R-78E5.0-1.0 is 1 A).
- The screen's back board and the standoffs: as the [bench board's checks](../BenchBoard/README.md#check-before-ordering).

## Regenerating

```bash
KIPY=/Applications/KiCad/KiCad.app/Contents/Frameworks/Python.framework/Versions/Current/bin/python3
python3 generate/gen_sch.py                                 # also writes generate/refs.json
kicad-cli sch erc BenchBoardTH.kicad_sch                    # expect warnings only
$KIPY generate/gen_pcb.py --route freerouting-1.9.0.jar     # place, route (Freerouting 1.9.0, Java 17+), pour
python3 generate/drc.py                                     # DRC with the schematic parity check
python3 generate/gen_bom.py                                 # the BOM
$KIPY generate/mill_export.py                               # mill/: Gerbers, drill, PDFs, via list
```

Freerouting opens a window while it works (on a machine without a display, `gen_pcb.py` runs it under `xvfb-run`). The
DSN it gets has the parts' pads on the bottom layer only, keep-outs over their top rings and no via under a part, so
the top copper runs from via to via. `--import-ses FILE` imports a session routed by hand instead.
