# LTE gateway card, rev C (multi-board)

<!-- board renders -->
<table><tr>
<td width="50%"><img src="images/render_iso.jpg" alt="LTECard2, parts side (KiCad 3D render)"></td>
<td width="50%"><img src="images/render_bottom.jpg" alt="LTECard2, back: the three solder jumpers and their legends (KiCad 3D render)"></td>
</tr></table>

<sub>KiCad 3D renders of the generated board (parts side, back: the three solder jumpers and their legends), made with <code>kicad-cli pcb render</code>. Parts without a 3D model in KiCad's library (plug-in modules, the screens) are not shown.</sub>
<!-- board renders -->

**Rev C** of the [LTE gateway card](../LTECard/README.md). [`LTECard`](../LTECard/README.md) (rev B, 2 layers) is made
for the A7670G-LABE mini core board alone: its 7-wire cable on a 1 × 7 header, a fixed 3.8 V supply. **This card takes
different LTE boards** on one 12-pin header, with the supply and the I/O level set by solder jumpers. Same slot, same
CAN messages, same firmware plan: fit one or the other.

A **slot card** for the DigiDash rev 2 board: **80 × 60 mm, 4 layers**, standing on edge in a 2×15 slot, its right-angle
header on the bottom edge (`docs/hardware/accessory_ports.md`, rev 2 section). Spec: [`docs/hardware/lte_card2.md`](../docs/hardware/lte_card2.md)
(the multi-board differences), on top of [`docs/hardware/lte_card.md`](../docs/hardware/lte_card.md) (the card).
It goes in **any slot**. On it:
- an **ESP32-S3-WROOM-1-N16R8** module (16 MB flash, 8 MB octal PSRAM), antenna at the top-left corner
- **J2**, a 1 × 12 pin header for the cable of an **LTE breakout board**: the **SIMCom A7670G-LABE mini core board**
  (LTE Cat-1, US bands 2 / 4 / 5 / 12 / 13 / 66), a **SIM7600** breakout (Cat-4, SIM7600G-H for the US bands), or another
  board with a UART. A clear area beside it takes the board on foam tape
- a **TPS54560B buck** making the LTE board's supply, **LTE_V**, from **AUX 12 V** (slot pins 25–30), with 470 µF bulk
  at J2's VIN. Solder jumper **JP1** sets it: **3.3 V** (open, as made), **3.8 V** or **5.0 V**. AUX is **constant** (on
  with the key off), so the **ESP32 switches the buck** (GPIO14, through Q1 / Q2, as on the AI card): with the ESP32
  off, the LTE board has no power
- **level translators** (two SN74AVC4T245) on every signal to the LTE board, at the board's own I/O voltage (J2
  VREF, 1.2–3.6 V, or the card's 3.3 V with **JP2**), and open-drain PWRKEY / RST (**JP3** turns PWRKEY push-pull for a
  board whose input is active high)
- an **MCP2562** CAN transceiver and an **AP7361C-33** 3.3 V regulator, both from the slot's 5 V
- **USB-C** (mid-mount, left edge) to the ESP32-S3's native USB, **BOOT** and **RESET** buttons, a **debug serial**
  header, two LEDs

CAN node from its slot (`0x14 + (slot − 1)`). Firmware: `docs/hardware/lte_card.md`, "Firmware".

> ## Setting the card for an LTE board
>
> The card takes different LTE boards. Three solder jumpers set it. **As made it is in its safest state**: 3.3 V
> supply, no I/O reference, PWRKEY open-drain. A board that needs more simply does not start.
>
> | | JP1: supply (LTE_V on J2 VIN) | JP2: I/O reference | JP3: PWRKEY |
> | --- | --- | --- | --- |
> | As made | open: **3.34 V** | open: VREF from the board | 1-2 (made): open-drain, pulled low to power on |
> | A7670G-LABE mini board, SIM7600 breakouts with a 5 V input | bridge **2-3: 5.0 V** | bridge if the cable has no VREF / VIO wire | as made |
> | A bare module's VBAT (3.4–4.2 V) | bridge **1-2: 3.8 V** | open: wire the module's VDD_EXT (1.8 V) to VREF | as made |
> | A board whose PWRKEY is active high | as the board needs | as the board needs | cut 1-2, bridge **2-3** |
>
> - **JP1: never bridge both sides** (5.5 V). The legend is on the silkscreen. The firmware reads LTE_V (GPIO6) right
>   after it turns the buck on and turns it off again if the voltage is not the one set in the menu. That limits a
>   mistake to a few milliseconds; it does not undo one, so set JP1 before the board is first connected.
> - **JP2 / VREF:** VREF on J2 is an **input**: the board's own I/O voltage (its VDD_EXT, VIO, VTTL or VCCIO pin). With
>   no wire on VREF, bridge JP2 and the card's side runs at 3.3 V. The firmware reads LTE_VIO (GPIO7) and says so in
>   the menu if it is missing. Both translators stay off until the firmware turns them on (GPIO8), so nothing is driven
>   into an unpowered board.
> - **Wiring:** each wire of the board's cable on the J2 pin of the same name (silkscreen). A board need not have them
>   all: the minimum is VIN, GND, TXD, RXD and PWRKEY. Without RTS / CTS, PPP runs without flow control (fine at
>   115 200 baud). TXD is the board's output.
>
> **Check before ordering the card** (with the board, or its documentation): which signals its cable carries, its
> supply and I/O voltage (to set JP1 / JP2), PWRKEY's polarity (JP3), whether the cable's Dupont ends are female (J2
> is a male header; for male ends fit a 1 × 12 female socket), its size against the 38 × 31 mm area beside J2, and which
> IPEX socket is the main LTE antenna. Best first: wire the board to an ESP32-S3 dev kit on the bench, run it from a
> supply that gives 2 A, and get it registered with `AT+CPSI?`.
>
> **The A7670G-LABE kit's cable has 7 wires**; J2 has 12 pins so that every board's set of signals has a place. The
> other five pins stay empty.

| Files | |
| --- | --- |
| `LTECard2.kicad_sch` / `.kicad_pcb` / `.kicad_pro` | The card: 80 × 60 mm, 4 layers, parts on the front (two capacitors and the solder jumpers on the back). KiCad 10 |
| `LTECard2_BOM.csv` | Bill of materials |
| `generate/` | Scripts that produced the files (`gen_sch.py`, `gen_pcb.py`, `drc.py`, `sexp.py`; `refs.json` is written by `gen_sch.py`). Copied from `LTECard/generate/` as it stood before rev B went to 2 layers. Every footprint is stock KiCad 10, so there is no `gen_footprints.py` or `.pretty` library |

## What's on it

```
AUX 12 V (pins 25-27) ─ 3 × 2.2 µF 100 V ─ TPS54560B (400 kHz) ─ 6.8 µH ─ LTE_V ─┬─ 3 × 47 µF
AUX GND  (pins 28-30) ─────── all of the buck's grounds, J2 GND ────────────────┘    └─ 470 µF ─ J2 VIN (pin 1)
LTE_V ─ 53.6k ─ FB ─ 16.9k ─ AUX GND (3.34 V); JP1 1-2 adds 93.1k (3.80 V), JP1 2-3 adds 25.5k (5.02 V)
AUX 12 V ─ Q1 DMP6350S (P-FET) ─ EN_SRC ─ 442k / 90.9k + 5.1 V zener ─ buck EN     Q1 gate: 47k to AUX 12 V, 47k to Q2
GPIO14 BUCK_ON ─ 1k ─ Q2 2N7002 (100k gate pull-down) ─ pulls Q1's gate: GPIO14 high = LTE powered, anything else = off
AUX 12 V ─ 220k / 47k ─ GPIO5 (AUX present: 2.5 V at 14.4 V; about 55 µA with the key off)
LTE_V ─ 100k / 47k ─ GPIO6 (1.60 V at 5.0 V, 1.21 V at 3.8 V, 1.07 V at 3.34 V)
+5 V (pins 1, 2) ─ AP7361C-33 ─ +3V3 ─ ESP32-S3, MCP2562 VIO, the translators' A side (and LTE_VIO with JP2)
J2 VREF = LTE_VIO ─ translators' B side; 100k / 100k ─ GPIO7 (0 V: no reference)
U6 SN74AVC4T245 (A 3.3 V → B LTE_VIO): GPIO41 UART1 TX → J2 RXD, GPIO40 RTS → J2 RTS, GPIO38 DTR → J2 DTR,
                                       GPIO11 → JP3 pad 3 (PWRKEY push-pull)
U7 SN74AVC4T245 (B LTE_VIO → A 3.3 V): J2 TXD → GPIO42 UART1 RX, J2 CTS → GPIO39, J2 RI → GPIO21, J2 STA → GPIO13
   both: OE from GPIO8 (100k pull-up: off until the firmware drives it low); off whenever either supply is 0
   pulls on J2: TXD and RI 100k up to LTE_VIO, CTS and STA 100k down
GPIO11 ─ 1k ─ Q3 2N7002 (100k gate pull-down) ─ JP3 pad 1 ─ JP3 (1-2 as made) ─ J2 PWRKEY: high = PWRKEY pulled low
GPIO12 ─ 1k ─ Q4 2N7002 (100k gate pull-down) ─ J2 RST: high = RST pulled low
CAN: GPIO9 TX / GPIO10 RX ── MCP2562 (VDD 5 V, VIO 3.3 V, STBY low, no termination) ── pins 5 / 6
Slot ID (pin 11): 10k to 3.3 V here, the slot's resistor to GND on the main board ──► GPIO4 (ADC1)
USB-C D+ / D- ── USBLC6-2SC6 ── GPIO20 / GPIO19 (native USB); CC1 / CC2 5.1k to GND; VBUS only to the clamp
```

### ESP32-S3 pins

| GPIO | Function | GPIO | Function |
| --- | --- | --- | --- |
| 41 | UART1 TX → U6 → J2 RXD | 9 | CAN TX (TWAI) |
| 42 | UART1 RX ← U7 ← J2 TXD | 10 | CAN RX (through 1k) |
| 40 | UART1 RTS → U6 → J2 RTS | 4 | Slot ID (ADC1_CH3) |
| 39 | UART1 CTS ← U7 ← J2 CTS | 5 | AUX present (ADC1_CH4): AUX 12 V through 220k / 47k |
| 38 | DTR out (hold low), through U6 | 6 | LTE_V (ADC1_CH5), through 100k / 47k |
| 21 | RI in, through U7 | 7 | LTE_VIO (ADC1_CH6), through 100k / 100k |
| 11 | PWRKEY: Q3 (high = pulled low), and U6 for JP3 2-3 | 8 | LTE_OE: low turns U6 / U7 on (100k pull-up) |
| 12 | RST: Q4 (high = pulled low) | 1 / 2 | LEDs D1 (LTE) / D2 (Wi-Fi) |
| 13 | STA in, through U7 | 19 / 20 | USB D− / D+ |
| 14 | BUCK_ON out: LTE power (high = on) | 43 / 44 | TXD0 / RXD0, debug serial J5 |
| 0 | BOOT button (strap) | EN | RESET button, 10k / 1 µF |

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
- Only logic signals cross between the two (the UART and the other translated lines, the gates of Q2–Q4, the AUX-present
  and LTE_V dividers). The translators' ground is GND; Q3 and Q4 pull PWRKEY / RST to AUX GND, the LTE board's own. The offset
  between the grounds is the voltage drop on the main board between the card and NT1 (tens of mV), well inside the
  logic margins.
- **On the bench:** a card powered without the main board needs AUX GND and GND joined at the supply, or the core
  board's ground floats.
- **The LTE board's other pins:** the LTE board joins its ground to the module's, so no other wire of the cable may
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
| J2 | LTE board cable, 1 × 12 male header, vertical. Pin 1 at the bottom: 1 VIN (LTE_V), 2 GND (AUX GND), 3 TXD, 4 RXD, 5 PWRKEY, 6 RST, 7 DTR, 8 RI, 9 STA, 10 RTS, 11 CTS, 12 VREF (an input: the board's I/O voltage). Names on the silkscreen; TXD is the board's output | each wire of the board's cable on the pin of the same name |
| JP1 / JP2 / JP3 | solder jumpers: LTE_V, I/O reference, PWRKEY drive | see [Setting the card for an LTE board](#setting-the-card-for-an-lte-board) |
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
  placed on F) where the LTE board can sit on foam tape. The cable's Dupont ends on J2 stand about 17 mm, under the
  20 mm parts-side limit.
- **Left edge:** LEDs (under the module), USB-C, RESET / BOOT, the debug header.
- **Bottom:** the buck by the AUX pins (25–30), the 470 µF under J2's VIN pin, the CAN transceiver and
  the 3.3 V regulator by pins 1–6.
- **Between the module and J2:** the two level translators (U6 above U7), their A side toward the module's UART pins
  and their B side toward J2.
- **Back:** the module's 22 µF / 100 nF (C3 / C4), behind its 3V3 pin (there is no room between the module's pads and
  the edge), and the three solder jumpers with their legends: JP1 behind the buck, JP2 and JP3 behind the LTE board's
  area. They are bare pads, so the back still has no parts to assemble. Set them before the card goes in its slot.
- **Layers:** F signal, In1 solid GND, In2 signal / pours, B signal. 0.2 mm tracks, 0.13 mm clearance, 0.6 / 0.3 mm
  vias (as the audio card). Net classes as on the main board: Power 0.3 mm (GND, +5V, +3V3); Aux 1.0 mm / 0.2 mm
  (AUX12, LTE_V); AuxGnd 0.8 mm / 0.2 mm (AUX_GND); Switch 1.0 mm / 0.2 mm (BUCK_SW).
- **Antenna (LTE):** nothing RF on the card: an IPEX-to-SMA pigtail from the LTE board's main LTE socket to the case
  panel, then an external LTE antenna. The FPC antenna in the kit is for the bench. A SIM7600 board's second (diversity)
  socket can take a second antenna or stay empty.

## Status

**Rev C, 2026-12-11: schematic and PCB generated** (it was drawn as a second rev B on a branch while LTECard
became the 2-layer rev B on main, and was split out as LTECard2 when they met). Rev C joins the LTE board by a cable and takes different boards
(the A7670G-LABE mini core board, SIM7600 breakouts): JP1 sets the supply (3.3 / 3.8 / 5.0 V), two SN74AVC4T245 level
translators run the board's side at its own I/O voltage (J2 VREF, or 3.3 V with JP2), PWRKEY and RST are open-drain
(Q3 / Q4; JP3 makes PWRKEY push-pull), and the ESP32 reads LTE_V and LTE_VIO. Also: Q1 / Q2 switch the buck from
GPIO14, because AUX is constant. 85 parts. ERC in KiCad 10.0.8: **no errors**; the warnings are off-grid pins,
library-table notices and the generated symbol library. `gen_pcb.py` placed and routed it with Freerouting 1.9.0 (no
hand edits); DRC with the schematic parity check: **0 errors, 0 unconnected**, warnings only (21
silkscreen-past-the-edge, 3 silkscreen overlaps, 1 label clipped by a pad, and footprint-library notices). `fab/` holds
the rev C Gerbers (`LTECard2-*`). The BOM is rev C. **Not ordered:** check the LTE board first (above). The buck's compensation is
the TI typical application's for 5 V: check it with a load step at the voltage you set.

The LTE board is not modelled in the renders: it sits on foam tape in the labelled area, and its cable lands on J2.

Rev A (sockets for a guessed core board) is in LTECard's history.

Also check before ordering:
- the buck: L1's ratings (Isat ≥ 5 A, Irms ≥ 3 A); the compensation is the main board's (TI typical application for
  7.2 µH and 3 × 47 µF) with a 6.8 µH inductor and the 470 µF electrolytic added at the load: check the loop (TI
  WEBENCH, or a load-step test) once the parts are known.
- pin 1 of J1 against the main board's slot in KiCad's 3D viewer, and the USB-C notch against the case.
- the module's ground-pad vias were opened from the footprint's 0.2 mm to 0.3 mm drills (the board's minimum).

## Regenerating

KiCad 10 with its stock libraries, numpy in KiCad's python, and Freerouting **1.9.0** (Java 17 or newer; it opens its
window while it routes). Temp files go to `$TMPDIR` with `ltecard2` in their names.

```bash
KIPY=/Applications/KiCad/KiCad.app/Contents/Frameworks/Python.framework/Versions/Current/bin/python3
python3 generate/gen_sch.py        # also writes generate/refs.json (part groups for placement)
JAVA=/opt/homebrew/opt/openjdk@17/bin/java $KIPY generate/gen_pcb.py --route freerouting-1.9.0.jar   # place, route, fill
python3 generate/drc.py
```

`FR_PASSES` sets Freerouting's pass limit (default 120). `--stitch` / `--fill` re-run only the ground stitching / zone
fill on the routed board. Hand fixes after the routing (if any) are listed under [Status](#status) and are lost on a
re-run.
