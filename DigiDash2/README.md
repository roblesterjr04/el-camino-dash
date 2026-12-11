# DigiDash main board, rev 2

<!-- board renders -->
![DigiDash2, back: every SMD part and the six card slots (KiCad 3D render)](images/render_bottom.jpg)

![DigiDash2, front: the screen headers (KiCad 3D render)](images/render_top.jpg)

<sub>KiCad 3D renders of the generated board (back: every SMD part and the six card slots, front: the screen headers), made with <code>kicad-cli pcb render</code>. Parts without a 3D model in KiCad's library (plug-in modules, the screens) are not shown.</sub>
<!-- board renders -->

The dash's main board, redrawn per [`docs/hardware/digidash_rev2_plan.md`](../docs/hardware/digidash_rev2_plan.md):

- all SMD except connectors, every SMD part on the back (single-sided assembly); only the three screen headers are on
  the front
- the sensor pack is **a slot card** ([`SensorCard/`](../SensorCard)), not part of this board: it talks to the screens on
  CAN, and its serial line can reach them through **J27** on a jumper wire (the old UART fan-out, kept as a fallback)
- the TVP5150AM1 video decoder on the board
- six card slots (2×15 sockets; cards stand on edge) with AUX 12 V on the slot, an I2S rail bused to all six and an
  analog audio bus
- four cable ports and a trunk port

Rev 1 stays in [`DigiDash/`](../DigiDash) as the reference.

| Files | |
| --- | --- |
| `DigiDash2.kicad_sch` / `.kicad_pcb` / `.kicad_pro` | The board: 329 × 113 mm (rev 1's 309.2 × 103.7, grown to take the screens' mounting holes), 4 layers. KiCad 10 |
| `DigiDash2.pretty` | The RCA jack footprint (video input). Everything else is stock KiCad or `DigiDash_Accessory` |
| `generate/` | `gen_footprints.py`, `gen_sch.py`, `gen_pcb.py`, `drc.py` (see [Regenerating](#regenerating)) |
| `fab/DigiDash2_BOM_PCBWay.csv` | The assembler's BOM: the 176 placed parts (154 SMD, 22 through-hole) with maker and part number (`$KIPY generate/gen_bom.py`) |

## What is on it

| Block | Parts | Notes |
| --- | --- | --- |
| Power in | J7 (Micro-Fit 3.0, 6 pin: 1–2 battery, 3–4 GND, 5 ignition, 6 illumination), Q2 reverse-polarity P-FET, SMCJ33A TVS | J7 carries about 10 A (two pins each for battery and ground) |
| 5 V | U2 TPS54560B, 5 A, 400 kHz: TI's typical application (datasheet figure 32) component for component | EN comes from the ignition through 442k / 90.9k (starts above about 6.5 V) with a 5.1 V clamp. A card holding the slots' WAKE line high also keeps it on: the sensor card does, after key-off, to finish its shutdown work |
| 3.3 V, 1.8 V | U11 AP7361C-33 (1 A), U12 AP2112K-1.8 | The board's own 3.3 V now feeds the CAN transceivers' VIO, the TVP5150's I/O, the serial port and the I2C pull-ups (rev 1 borrowed the center screen's 3V3). U11's GND tab joins the back ground pour solidly (no thermal spokes) to shed its heat. J6's 3.3 V goes through its own 0.1 A PTC (F32), so a short on the serial cable cannot take the rail down |
| Switched 12 V | Q5 P-FET high-side switch, turned on by the ignition through Q4 | Feeds pin 8 of every slot, the trunk port and the camera |
| AUX 12 V | J13 (Mini-Fit Jr, vertical), 5 A mini-blade fuse, Q6 reverse P-FET, TVS. Sized for about 3 A (1 mm tracks): the LTE card's modem buck is its only user | Slot power on pins 25–30 of every slot (no more bay plugs). Its return, AUX_GND, meets GND only at net tie NT1 |
| Sensor serial in | J27 (1×2 pin header, back side, top edge above slot 4) and one 10k / 20k divider per screen | Optional: a jumper wire from the sensor card's J8 brings its 5 V sensor-frame serial line here, and the dividers take it to 3.3 V on pin 15 of J5 / J1 / J4 (the screens' sensor UART RX). With no wire fitted the screens' RX sits low and the data comes from CAN |
| Screens | J5 / J1 / J4 (same pin use as rev 1), U5 / U9 / U10 MCP2562 | 120 Ω at the left end, and at the right end through SW1-1 (switch it off when the trunk port carries the bus on) |
| Video | U8 TVP5150AM1 (address 0x5C), 14.31818 MHz crystal, J11 RCA input (37.4 Ω + 37.4 Ω termination, per TI), anti-alias filter footprints (not fitted) | Same J1 pins as rev 1's module. RESETB: 10k / 2.2 µF power-on delay (about 26 ms), plus the center's GPIO52 (J1 pin 36) through 1k; the firmware pulses it at start-up. Reviewed against TI SLES209E on 2026-10-02: see [Video review](#video-review) |
| Card slots | J31–J36 (slot 1–6), 2×15 sockets, 25.4 mm apart (cards' parts up to 20 mm tall). Per slot: 0.5 A PTCs on 5 V and switched 12 V, 0.1 A on 3.3 V, 0.2 A on constant 12 V, a slot-ID resistor. Shared: CAN, WAKE (D-OR into the buck's EN), LAMP / REV levels (100k / 27k, clamped), the audio bus (its ground joins GND at NT2), AUX 12 V, and the I2S rail (BCK, WS, MIC, RET, MCLK on pins 15–18 and 24, bused to all six slots; the audio card is its clock master) | See [`accessory_ports.md`](../docs/hardware/accessory_ports.md#rev-2-digidash2-card-slots) |
| Cable ports, trunk | Cable ports J17, J22, J23, J24. Trunk J25 | As before |

## Connectors (what each one is, and what the silkscreen says)

Every connector carries its name and pin labels on the silkscreen, on the side you plug into. Where the pin labels
cannot fit beside the pins, a legend line ("1 FUEL  2 ETEMP ...") stands in for them. Pin 1 is the square pad.

**Every cable connector is vertical, on the back, in one group** at the right end (x 232–309, y 13–68), so
every cable plugs in from the rear and nothing enters through the board's edges (since 2026-10-19; see
[`housing_envelope.md`](../docs/hardware/housing_envelope.md#power-section-and-rear-connector-group-back-side)). The JST PH ports are
B4B-PH-K and the Micro-Fit ports 43650-0415 / -0615, so the cable plugs are the same as before.

| Ref | Silk name | What it is | Pins (1, 2, ...) |
| --- | --- | --- | --- |
| J5 / J1 / J4 | LEFT / CENTER / RIGHT SCREEN | The three round screens (front, face down), placed per [Screen headers and screen holes](#screen-headers-and-screen-holes). Their labels are on the back too | as rev 1, except pin 28 (illumination, GPIO24) is wired on J1 only: on the side screens (4C) GPIO24 is the P4's USB D-, so J5 / J4 leave it open (2026-10-23) |
| J7 | POWER IN | Vehicle power, Micro-Fit 3.0, 6 pin, vertical | 12V, 12V, GND, GND, IGN (key on), LAMP (dash lights) |
| J13 | AUX 12V IN | Separate high-current 12 V for the slots (own fuse at the fuse box) | 12V, GND |
| J9 | CAMERA | Backup camera and reverse trigger, JST PH 4 pin | REV (reverse lamp 12 V in), 12V (switched camera power), unused, GND |
| J11 | VIDEO IN | Camera's composite video, RCA | tip = video, sleeve = GND |
| J6 | SERIAL | Serial port: the center screen's UART2 (RX GPIO3 on J1 pin 20, TX GPIO2 on J1 pin 22; the firmware matches since 2026-10-23), 3.3 V logic, JST PH 4 pin. Was "GPS"; GPS now comes from the GPS card over CAN | 3V3, TX (out of the dash: to the device's RX), RX (into the dash: from the device's TX), GND |
| J17, J22, J23, J24 | CABLE 1 .. 4 | Cable ports for off-board CAN devices (console, nodes near a sensor) | 5V, H (CANH), L (CANL), G |
| J25 | TRUNK | Bus extension to the rear of the car, Micro-Fit 3.0, 4 pin, vertical | H, L, 12V (switched), G. Switch SW1-1 off and terminate at the far end |
| J31 … J36 | SLOT 1 … 6 | Card slots, 2×15 female socket (square pad = pin 1, at the top; numbered so each card pin meets its own pad, see [Numbering](../docs/hardware/accessory_ports.md#numbering)). Slot 1 is the one for a card with tall parts | see `docs/hardware/accessory_ports.md` |
| **J16** | CAN TAP | **A tap on the CAN bus** for a USB-CAN adapter, to watch the traffic while debugging | H (CANH), L (CANL), GND |
| **J27** | SENSOR SERIAL | **Optional** sensor-frame serial in: a jumper wire (2-pin Dupont) from the sensor card's J8 (pin 2 TX, pin 1 GND). On the back at the top edge, above the slot row, within reach of a card in any slot | 1 TX IN (5 V logic, from the card), 2 GND |
| SW1 | 1 TERM  2 -- | Back-side 2-way slide switch. 1: the bus's right-end 120 ohm, on at the factory; off if a trunk cable carries the bus on. 2: spare (demo mode moved to the sensor card's J9 jumper) | |

Notes on the labels: J6's "TX" and "RX" are the dash's side: TX goes to the device's RX. The labels are added by
`gen_pcb.py` (`--labels` re-adds them to the current board) using free space beside each connector. The vehicle's
sensor wiring (senders, speed, tach) now plugs into the sensor card, not this board: see
[`SensorCard/README.md`](../SensorCard/README.md).

## Board

- **Layers:** F signal, In1 solid GND, In2 solid +5 V, B signal. Every SMD GND and +5 V pad has its own via to its plane.
  The F and B ground pours are stitched to In1.
- **Sides:** every SMD part is on the back, so the board is assembled from one side. Only the three screen headers
  (J1, J4, J5) are on the front.
- **Rules:** 0.2 mm tracks and 0.13 mm clearance by default. 0.4 mm for 3.3 / 1.8 V, 0.8 mm for the 12 V nets, 1.5 mm
  for the buck's switch node, 1.0 mm with 0.3 mm clearance for the AUX 12 V path (about 3 A), 0.25 mm with 0.2 mm clearance for the video input. Vias 0.6 / 0.3 mm (0.8 / 0.4 on the
  wide nets). These are standard 4-layer rules at JLCPCB / PCBWay.
- **Placement:**
  - The six slots in a row at the left (sockets centred at y 53, x 20 … 147, 25.4 mm apart). Under each card's envelope (y 13 … 93) only parts under about 7 mm: the tall ones (electrolytics, fuse
    holder, inductor) are kept out, and the placer prints a "check:" line for any through-hole part it finds there.
  - J27 (sensor serial in) above slot 4 on the top edge, outside the card envelopes. The top-right area the sensor
    pack used to take is empty.
  - The screen transceivers and video decoder in the lower band.
  - East of the cards, the power section: the 5 V buck (U2, L1, D6, its caps), the 12 V TVS D5 and the switched-12 V
    FET Q5. These are low parts, so the housing can step down from the card shell over them.
  - At the right end, the rear connector group, every cable connector vertical with 5–8 mm between plugs. The top row
    holds trunk, serial and cable port 4. The second row holds vehicle power J7 and cable ports 1–3. The third row
    holds Q2 (J7's reverse FET), the RCA jack and J9. The bottom row holds the AUX input: Q6, J13, F1. The video input
    chain sits between Q2 and the RCA jack. Its terminated signal runs on F.Cu along y 37.1 and over the top of
    slot 6's socket to the decoder, about 140 mm.

## Status

**Placed and fully routed, single-sided assembly** (2026-10-20). That covers:
- the screen headers' new spacing, 12 mm higher for the housing, with the board grown to 329 × 113 mm for the screen
  holes and the housing's four M3 posts
- the slot sockets renumbered, so each card pin meets its own pad
- every cable connector made vertical and gathered at the right end, with the power section between it and the cards
- AUX sized for about 3 A (1 mm, 5 A fuse)

Every SMD part is on the back; on the front are only the three screen headers (J1, J4, J5) and the twelve screen holes
(H5–H16). This route is **one Freerouting run of 100 passes** (`FR_PASSES=100`) plus the finisher, with no hand edits.
The 120- and 150-pass runs each left one link open near the video decoder, which is tightly packed between slots 5
and 6. Net ties (NT1, NT2) get a small no-track area over their copper bridge, because Freerouting does not see it.

After any re-route, check DRC and the route's "narrow power links" report: the finisher joins leftovers at 0.2–0.3 mm
whatever the net's class. If a run leaves a link open near U8, try another `FR_PASSES` before hand-routing.

DRC (`generate/drc.py`, with the schematic parity check): **no errors, nothing unconnected, parity clean.** What is
left: 10 silkscreen warnings, and the 7 µm dangling sliver where the pre-drawn `VID_AIP1A` route meets the routed track
(physically nothing; trimming it exposes the pre-drawn route, so it stays). 1985 track segments and 1740 vias (1586 of
them GND). Fab outputs are in `fab/` (`python3 ../tools/fab_export.py DigiDash2`): 176 placed parts, the through-hole
connectors, slot sockets and F1's holder included (the assembler fits them, since 2026-10-23). The not-fitted parts
(C42, C43) and the screen holes are left out of the placement files. (Run in a container
without KiCad's global library table, DRC also lists "library not in the configuration" notes; they are about the
environment, not the board.)

The rev-1-outline version (309.2 × 103.7 mm, rev 1's screen positions), routed and DRC-clean, is at commit `f5028d7`.
The two-sided version (69 parts on the front), routed and DRC-clean, is at commit `af4628e`.

How it got there, in case a re-run differs:
- **Sensor pack removed, slots widened.** The first route after the sensor pack left (slots still at 20.32 mm) left
  five links open around the video decoder. With the pitch at 25.4 mm, U11 (3.3 V LDO), J11 (RCA), J16 and D2 moved
  east of slot 6, and the next run routed completely.
- **Video review (2026-10-02).** The video support parts are fixed by description (`FIXED_DESCR`), and the input
  (`VID_ATT`, `VID_AIP1A`) and the pixel clock's first 2 mm are drawn and locked before routing (`PREROUTE`). Left to
  itself, Freerouting took `VID_ATT` 80–150 mm round J1. The post-route checks now keep each net class's own clearance.
  YOUT4 / YOUT5 also leave the pin row as a pre-drawn pair, and the RESETB pull-up (R39) is fixed on the back. In one
  run the two data lines boxed each other in, with R39 on the front right under the pins.
- **Single-sided (2026-10-05).** Every SMD part moved to the back. U8 (TVP5150) is mirrored there (analog side east, data
  pins toward J1), and the video input chain sits between J1's east end and the RCA jack. The center screen's
  sensor-serial divider is fixed under J1 pin 15: left to the placer it was walled in between slots 4 and 5.
- **U8 (TVP5150) is at x 132,** on the back between slot 5's and slot 6's socket pins. A fixed part's spot is not
  checked against the other side's through-hole pins, so keep that in mind when moving anything near the slots.

## Screen headers and screen holes

J5 / J1 / J4 are at the spacing measured from the screens (2026-10-19), all on one 2.54 mm grid (`SCREENS` in
`gen_pcb.py`):

- **Along the board:** 28 empty pin positions between neighbouring headers, so pin 1 to pin 1 is 48 pitches
  (121.92 mm). Pin 1 of J5, J1 and J4 is at x 8.196, 130.116 and 252.036 (board mm, from the top-left corner).
- **Up and down:** J5 and J4 have their pin-1 row at y 84.1, which is rev 1's height moved 12 mm up for the housing.
  J1 is higher, with one empty pin row between its rows and theirs: shifted 3 pitches (7.62 mm), pin-1 row at y 76.48.

**Screen holes H5–H16** (board-only M4 clearance holes, 4.3 mm, no copper; not in the schematic or BOM). Each screen
(4C at the sides, 3.4C in the center) has four M4 threads on its back, a 75 mm square round the display's centre.
From Waveshare's drawings (ESP32-P4-WIFI6-TOUCH-LCD-4C / -3_4C DXF): the carrier and its header sit the same on both
screens, and seen from the board's front the display centre is **34.384 mm east and 25.745 mm north of header pin 1**
(pin 1 is the carrier's 5 V corner, which matches J1's nets). The screens clear each other by about 1.7 mm (centres
122.16 mm apart; the 4C is Ø126, the 3.4C Ø115).

| Screen | Centre | Holes (x, y) |
| --- | --- | --- |
| Left (J5) | 42.58, 58.355 | (5.08, 20.855), (80.08, 20.855), (5.08, 95.855), (80.08, 95.855) |
| Center (J1) | 164.5, 50.735 | (127, 13.235), (202, 13.235), (127, 88.235), (202, 88.235) |
| Right (J4) | 286.42, 58.355 | (248.92, 20.855), (323.92, 20.855), (248.92, 95.855), (323.92, 95.855) |

The outline grew to 329 × 113 mm to take all twelve, with the screens (and so their holes) centred across the board.
The screw heads are on the back (4.5 mm keep-out round each hole); H5, H6, H9 and H11 are under card envelopes, below
the cards' 8.5 mm bottom edge. The standoff length (display back to this board's front) still has to be measured on
the bench. The housing's view of all this is in [`housing_envelope.md`](../docs/hardware/housing_envelope.md).

**Board mounting holes H1–H4** (M3, plated, GND; in the schematic) take the housing's four posts: (110.5, 5.25),
(218.5, 5.25), (124.5, 107.75) and (204.5, 107.75), in the gaps between the screens above and below where they meet,
each pair mirrored about the board's centre line. They keep 7 mm clear on both sides: the post on the front, the M3
screw head on the back.

Moving the headers and growing the board moved these too:
- J1 crossed the old video corner. U12 (the decoder's 1.8 V LDO) went above U8, J16 (CAN tap) moved up out of J1's
  way, and the center CAN transceiver (U9) went to J1's west end. The center screen's sensor-serial divider sits
  under J1 pin 15 again.
- The RCA jack (J11) went into the rear connector group (pin 1 at x 165, y 36). The input chain sits between slot 6's
  socket and the jack, under slot 6's card (all low parts). The terminated signal (`VID_ATT`) leaves the termination
  through a via onto F.Cu and takes its pre-drawn route: west above the top of slot 6's socket (y 29.6), then south
  down x 143 to the decoder's coupling cap.

## Video review

The TVP5150AM1 circuit was checked line by line against TI SLES209E (2026-10-02):

- **Matches the datasheet:** the pinout; the I2C address strap (YOUT7 10k down: 0xB8 / 7-bit 0x5C); the INTREQ 10k pull-down that TI
  requires when the pin is disabled; the 14.31818 MHz crystal and 100k across it (load caps 33 pF since 2026-10-26, for the YXC X32251431818MSB4SI's 20 pF CL; 27 pF before that, for the Abracon ABM8's 18 pF); the 1 µF REFP / REFM / REFP–REFM caps;
  the 37.4 Ω + 37.4 Ω termination with 0.1 µF coupling (and AIP1B to ground through 0.1 µF); PDN held high; the supplies
  (3.3 V I/O, 1.8 V core through a ferrite for the analog side) with a 0.1 µF at every supply pin. The center firmware's
  register writes (composite on AIP1A, auto standard, BT.656 8-bit with embedded syncs, outputs on) and its chip-ID check
  (0x51 / 0x50 at 0x80 / 0x81) fit the part.
- **Changed in this review:**
  - The ESD clamp and the termination now sit at the RCA jack (the clamp had been placed across the board, which made the
    unterminated input about 178 mm long).
  - The crystal and its load caps sit on the back, right under XTAL1 / XTAL2. The 22 Ω pixel-clock damper sits under SCLK.
  - The input nets get their own net class (`Video`, 0.25 mm track, 0.2 mm clearance) and a hand-drawn path. The jack to the termination is 5.8 mm; the terminated signal runs 66 mm to the coupling cap, mostly on B.Cu under J1, with 2 vias. The cap to AIP1A is 2.3 mm and SCLK to its damper is 3 mm.
  - RESETB: the 100k / 1 µF became 10k / 2.2 µF, with 1k from GPIO52. The old 100k could have been held under the
    0.7 × IO_DVDD threshold by a weak default pull-down on GPIO52, which would leave the decoder in reset.
- **Anti-aliasing filter: footprints only (DNP).** TI's note F calls it "highly recommended for best video quality". The
  filter sits between the ESD clamp and the termination: C42 (220 pF, VIDEO_IN to GND), R53, and C43 (220 pF, VID_AAF to GND).
  It is a 3rd-order Butterworth C-L-C at 75 Ω with a 9 MHz cutoff: about 0.1 dB down at 5 MHz and about 24 dB down at
  22.5 MHz, which would otherwise fold back into the picture at the 27 MHz sample rate. **As delivered:** R53 is a 0 Ω
  (0805) and C42 / C43 are empty, so the circuit is TI's figure 6-1 without the filter. **To fit it:** replace R53 with a
  2.7 µH 0805 inductor (self-resonance well above 50 MHz) and fit C42 and C43 with 220 pF C0G 0603.
- **Not checked here:** the center module's header-pin-to-GPIO map (data on GPIO20–22 / 28–32, PCLK 49, VSYNC 50, RESETB
  52, cluster I2C 47 / 48). It is rev 1's wiring for the plug-in module; check it against Waveshare's
  ESP32-P4 pinout once more before ordering.

## Check before ordering

- The TPS54560B values against its datasheet (figure 32), copied from TI's typical application.
- The power stage by eye: the input loop (C2–C5, U2, D6) should be tight, and the +5 V plane is fed through the output
  capacitors' vias. The 12 V and AUX paths' widths are set by net class; check the copper around Q2, Q5 and Q6 for
  the heat at full load.
- The parts on the back against the space behind the dash. The tallest are the 10 mm electrolytics, the fuse holder
  and the vertical connectors.
- Mechanical: the slot pitch (25.4 mm) and the cards' 80 × 60 mm envelope against the case, and the height of every
  main-board part under a card (under about 7 mm; the card's bottom edge sits about 8.5 mm up).
- The slot socket footprint is our own (`DigiDash2.pretty/Slot_Socket_2x15_P2.54mm_Vertical`, numbered to mate with the
  card's right-angle header). Check pin 1 against a card in the 3D viewer before ordering.

## Firmware that has to follow (not done yet)

The sensor pack's firmware now targets the sensor card: see [`SensorCard/README.md`](../SensorCard/README.md) for its
pin map. The screens take sensor frames from CAN (node 0x04, `0x100`–`0x104`) with the UART (through J27, when the
jumper wire is fitted) as a fallback. The center stops re-sending when it hears `0x100` from another node.
`can_bus.md` and `sensor_uart.md` need the matching updates.

## Regenerating

KiCad 10, numpy in KiCad's python (`$KIPY -m pip install --user numpy`), Freerouting **1.9.0** on Java 17+:

```bash
KIPY=/Applications/KiCad/KiCad.app/Contents/Frameworks/Python.framework/Versions/Current/bin/python3
python3 generate/gen_footprints.py && python3 generate/gen_sch.py   # also writes generate/refs.json
JAVA=/opt/homebrew/opt/openjdk@17/bin/java FR_PASSES=100 $KIPY generate/gen_pcb.py --route generate/freerouting-1.9.0.jar
python3 generate/drc.py
```

`gen_pcb.py` places everything, then (with `--route`):
1. gives each SMD GND / +5 V pad a via to its plane
2. runs Freerouting once
3. joins any leftover piece of a net
4. stitches the ground pours
5. fills the zones

`--from-ses` repeats steps 3–5 from the last Freerouting result. `--finish`, `--stitch`, `--fill` and `--labels` redo only
those steps. The finisher joins leftovers with straight, L-shaped, 45° and via paths, then a grid maze router.
`DIGIDASH_RIPUP=1` also lets it rip up nearby segments to get a stuck link through. That is off by default because at
this density it cascades. Freerouting's result changes with any placement change, so the leftovers differ from run
to run.
