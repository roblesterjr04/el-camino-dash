# Accessory ports and carrier boards

## Rev 2 (`DigiDash2/`): card slots

Rev 2 of the DigiDash board (`docs/hardware/digidash_rev2_plan.md`) has **six card slots** instead of bays. A card is
a board that **stands on edge** in a 2×15 socket on the back of the main board, like a PC expansion card. It brings its
own connectors out on its top edge, where the case puts them. The cable ports and the trunk port stay as below.

### At a glance

| Item | Rev 2 |
| --- | --- |
| Slots | **Six**, J31–J36 = slot 1–6, in a row on the back at the left, **25.4 mm apart** (x 20 … 147 in board coordinates; 20.32 mm in the first drawing), sockets centred at y 53 |
| Socket | 2×15 female, 2.54 mm, vertical, 8.5 mm insulator: Sullins **PPTC152LFBN-RC** or equal. Footprint `DigiDash2:Slot_Socket_2x15_P2.54mm_Vertical` (see [Numbering](#numbering)) |
| Card | **80 × 60 mm**: the 80 mm edge goes in the slot (along the main board, top to bottom), and the card stands 60 mm tall, so its top edge is about 68.5 mm off the main board's back (the socket adds 8.5 mm). 1.6 mm thick. A right-angle 2×15 male header (2.54 mm, KiCad `PinHeader_2x15_P2.54mm_Horizontal`) centred on its bottom edge, the header's plastic body on the edge, so the pins stand 6 mm past it |
| Parts side | Every card's parts face the same way, toward slot 1 (−x). Up to **20 mm** tall (the pitch less the board, the 2.5 mm back side and a margin). **Slot 1** is at the end of the row and faces off it: no limit, so it is the slot for a card with tall parts (the audio card's RCA block is 28.5 mm) |
| Back side | Up to **2.5 mm** including solder tails (it faces the next card's parts) |
| Under the cards | The main board keeps parts under about 7 mm in each card's envelope (the card's bottom edge sits about 8.5 mm up). `gen_pcb.py` keeps the tall parts out |
| Links | **Neighbour pairs**: slots 1–2 share link set A, 3–4 set B, 5–6 set C. Nothing else on the main board touches them |
| AUX 12 V | From J13 (own fuse at the fuse box) and the board's 5 A fuse, on pins 25–30 of every slot. **Constant**: on with the key off, so a card switches its own AUX load (the LTE and AI cards switch their buck from their ESP32). Sized for about 3 A, all slots together. The old bay power plugs (J14 / J15) are gone |
| Cable ports | **Four**: J17, J22, J23, J24 (JST PH 4-pin, pinout below), vertical on the back in the rear connector group |
| Trunk port | **J25**, a 4-pin Micro-Fit 3.0, vertical in the rear connector group, that extends the bus itself to the rear of the car: 1 CANH, 2 CANL (twisted pair), 3 switched 12 V (1.1 A PTC), 4 GND, with its own ESD clamp. The right-end 120 Ω is switched by SW1-1: turn it off when a trunk cable is fitted, and fit 120 Ω at the far end of that cable |
| Switched 12 V | Pin 8 of every slot, the trunk port and the camera come from a P-FET switched by the ignition |
| Sensor card | The sensor pack is a card ([`SensorCard/`](../../SensorCard)): fixed CAN node `0x04`, any slot but slot 1. Its optional serial fallback reaches the screens through a jumper wire from its J8 to the main board's **J27** (top edge, above slot 4), which fans it out to the three screens |

### Slot pinout

| Pins | Odd | Even |
| --- | --- | --- |
| 1 / 2 | +5 V | +5 V |
| 3 / 4 | GND | GND |
| 5 / 6 | CANH | CANL |
| 7 / 8 | GND | switched 12 V |
| 9 / 10 | +3.3 V | constant 12 V |
| 11 / 12 | slot ID | WAKE |
| 13 / 14 | LAMP (dash-light level) | REV (reverse) |
| 15 / 16 | I2S BCK | I2S WS |
| 17 / 18 | I2S MIC | I2S RET |
| 19 / 20 | GND | GND |
| 21 / 22 | AUDIO L | AUDIO R |
| 23 / 24 | AUDIO GND | I2S MCLK |
| 25 / 26 | AUX 12 V | AUX 12 V |
| 27 / 28 | AUX 12 V | AUX GND |
| 29 / 30 | AUX GND | AUX GND |

| Signal | On the main board | What a card does with it |
| --- | --- | --- |
| **+5 V** (1, 2) | 0.5 A PTC per slot | Main logic supply. Two pins share the current |
| **CANH / CANL** (5, 6) | The board's bus, ground on both sides of the pair | One MCP2562 (5 V VDD, 3.3 V VIO). **Never terminate** |
| **Switched 12 V** (8) | 0.5 A PTC per slot, on with the key | "Key on", relay coils, small 12 V loads |
| **+3.3 V** (9) | 0.1 A PTC per slot, from the board's 1 A LDO | Small cards (an ID chip, a sensor) can skip their own regulator. Not for an ESP32 with its radio on |
| **Constant 12 V** (10) | 0.2 A PTC per slot, from the battery after the reverse-polarity FET | Key-off jobs (GPS hot start, a clock alarm, logging after shutdown; the AI card runs from it through its own latch to finish its compute module's shutdown, `ai_card.md`). A card that uses it sleeps below about 1 mA with the key off |
| **Slot ID** (11) | A resistor to GND per slot: 1k, 3.3k, 6.8k, 12k, 22k, 47k (slot 1 … 6) | 10k pull-up to the card's 3.3 V, read on an ADC: about 0.30, 0.82, 1.34, 1.80, 2.27, 2.72 V. The card knows its slot and **takes its CAN node number from it: `0x14 + (slot − 1)`** (see [Node numbers](#node-numbers-and-can-ids)) |
| **WAKE** (12) | Shared by all slots, 100k to GND. It lifts the 5 V buck's EN through a diode | To start (or keep) the dash running with the key off, drive it **high (about 3.3 V) through a diode**; never drive it low. The sensor card holds it this way after key-off to finish its shutdown work, and reads it (through 47k, on its ATmega2560's ADC9 / PCINT17) to see that another card woke the dash |
| **LAMP** (13) | J7 pin 6 (the dash-light feed, a rheostat voltage) through 100k / 27k, clamped: 0–3.1 V | Dim LEDs or a display with the dash lights (ADC) |
| **REV** (14) | J9 pin 1 (reverse lamp) through 100k / 27k, clamped: high = in reverse | Parking sensors, a rear camera, a beeper |
| **I2S rail** (15–18, 24) | Five bare traces bused to all six slots: BCK, WS, MIC, RET, MCLK | Digital audio between cards. The audio card is the only clock master; any card listens; one card at a time talks back on RET. See [I2S rail rules](#i2s-rail-rules) |
| **AUDIO L / R** (21, 22) | Shared by all slots, bare | Line level. One card drives it (the audio card), any card listens |
| **AUDIO GND** (23) | Shared; joins GND only at net tie NT2 | The reference for AUDIO L / R. The driving card ties it to its ground through about 10 Ω; listeners use it as their input reference |
| **AUX 12 V / GND** (25–30) | Three pins each, from the AUX input (5 A board fuse, no per-slot fuse). AUX GND meets GND only at NT1 | Loads too big for the 0.5 A slot 12 V: the LTE card's modem buck (about 1 A peak from 12 V). **About 3 A for all slots together** (1 mm tracks, 5 A fuse; since 2026-10-19, was 10 A). A card needing more, such as an amplifier, brings its own power connector on its top edge: a 2.54 mm header pin carries about 3 A at most |

### I2S rail rules

Pins 15–18 and 24 are one I2S bus shared by every slot, for digital audio between cards (a voice assistant, a phone
or intercom card, a recorder). Anything else between two cards goes over CAN, or, for a one-off direct serial link, a
jumper wire between the cards' debug-serial headers.

| Pin | Signal | Driven by | Use |
| --- | --- | --- | --- |
| 15 | **BCK** | the audio card only | Bit clock, 64 fS |
| 16 | **WS** | the audio card only | Word select (fS: 44.1 or 48 kHz, the audio card's choice) |
| 17 | **MIC** | the audio card only | The microphone / aux input (PCM1808 data), for any card to hear |
| 18 | **RET** | **one card at a time**, granted by the audio card | Audio back to the audio card, which mixes it into the outputs (and ducks the music) |
| 24 | **MCLK** | the audio card only | 256 fS master clock, for a card with its own codec. Most cards leave it unconnected |

- **One clock master.** Only the audio card drives BCK, WS, MIC and MCLK. Every other card is an I2S slave and only
  ever reads them. The rail is idle (no clocks) until the audio card enables its link buffer.
- **RET has one owner.** A card asks the audio card for it over CAN (NET RAIL, `can_channels.md`) and drives RET only
  after the grant, and stops when it releases it or the grant is withdrawn. A card that loses the audio card's
  heartbeat releases RET at once. There is no TDM: if two cards ever need to talk at once, the one holding RET mixes
  the other in.
- **Off at power-up.** Every driver on the rail sits behind a 3-state buffer whose enable is pulled to "off", so a
  blank, crashed or unpowered card never drives it. The audio card's 74LVC125 already works this way.
- Drivers put about 33 Ω in series at the pin. A card's RET input (only the audio card has one) has a 100k pull-down,
  so an idle rail reads silence.
- **Signal integrity:** the rail is about 100 mm long (slot 1 to slot 6) with six short stubs. BCK (about 3 MHz) and
  the data lines are comfortable. MCLK (12.288 MHz) is the fastest edge on it: keep a card's MCLK stub short and leave
  it unconnected when the card doesn't need it.
- **The audio card stays in slot 1** (its RCA block needs the open end); a card that talks or listens on the rail can
  be in any slot.

### Programming (every card)

**Every card must have a way to flash its MCU on the board.** Assume the chips arrive from assembly completely blank:
no bootloader beyond what is in the chip's ROM, no firmware. A card without a programming header cannot be brought up.

- A **programming header** on every card, wired for the MCU's native method:

  | MCU | Header | Pins |
  | --- | --- | --- |
  | STM32 | SWD, 1 × 5, 2.54 mm | 3V3 (target sense, not a supply), SWDIO, SWCLK, NRST, GND |
  | ESP32 (classic) | UART, 1 × 5, 2.54 mm, plus BOOT and RESET buttons | GND, TX0, RX0, IO0, EN |
  | ESP32-S3 / C3 / C6 | Native USB (USB-C, or a 1 × 4 header with D+ / D−), or the UART header above | |
  | AVR | ISP, 2 × 3, 2.54 mm | MISO, 5V, SCK, MOSI, RST, GND (the standard 6-pin AVR ISP; the sensor card's J6) |

- **Reachable with the card in its slot:** a card's parts side faces the next card about 25 mm away, so use a
  **right-angle header on a side edge** (slot 1's card faces off the end of the row and can use a vertical one).
- **Powered from the slot while flashing.** The programmer's supply pin is a reference only, so a card is never
  powered from both at once.
- A **debug serial** header (GND, TX, RX, 3.3 V logic) beside it is strongly recommended: log output, and a second way
  to flash through the chip's ROM bootloader.
- Firmware updates over CAN (BULK, `can_channels.md`) may come later, but they need firmware on the card to receive
  them. The header is still needed for the first flash and for recovery.

### Numbering

The slot socket is numbered as **KiCad's stock female socket** (pad 2 at −2.54 mm from pad 1, the pads counting down
the rows). The footprint is `DigiDash2:Slot_Socket_2x15_P2.54mm_Vertical`, generated by
`DigiDash2/generate/gen_footprints.py`. On the main board's back, `gen_pcb.py` turns it so that **pin 1 is at the top**
of the row and the even row is toward +x. Each socket pad then **meets the same-numbered pin** of a card's
`PinHeader_2x15_P2.54mm_Horizontal`. On the card, that header has its pins off the bottom edge, pad 2 below pad 1 and
pad 3 to the left of pad 1: seen from the card's parts side with the top edge up, pin 1 is at the right.

Why it works out that way, with the card standing in the slot and its parts side toward −x:
- The card's right end, seen from its parts side, is the main board's **top**, so the card's pin 1 is at the top.
- The header's pad-2 row is nearer the card's edge, so its pins form the lower row, nearer the card. That row lies on
  the card's +x side of the pin pair.

`AudioCarrier/generate/gen_pcb.py` places the card's header, and both generators check the orientation from the pads
and stop if it is wrong. BenchBoard's slots (top side, parts side north) use KiCad's stock socket, turned so that pin 1
is west and pad 2 south. They were checked the same way and mate pin for pin.

**Fixed on 2026-10-19.** Until then the footprint was numbered the other way (pad 2 at +2.54 mm) with pin 1 at the
bottom. A card's pin 1 would have met pad 29, which puts the slot's 5 V on the card's AUX GND and AUX 12 V on its
GND and CAN pins.

### Parts

| Part | On | Example part number | Notes |
| --- | --- | --- | --- |
| 2×15 female socket, 2.54 mm, vertical, 8.5 mm insulator | main board (`Slot_Socket_2x15_P2.54mm_Vertical`, back) | Sullins **PPTC152LFBN-RC** | 3 A per contact |
| 2×15 male header, 2.54 mm, right angle, dual row | card's bottom edge (`PinHeader_2x15_P2.54mm_Horizontal`) | any with 6 mm mating pins | The plastic body sits on the card's edge |

The rest of this document describes rev 1 (`DigiDash/`) and its 2×5 header positions, which rev 2 no longer has.

## Rev 1 (`DigiDash/`)

**Status: in the DigiDash schematic and PCB, placed and autorouted (Freerouting 2.1, 45° traces, no 90° corners away from pads).** The three ESP32-DevKitC slots (U3 / U11 / U12),
their transceivers and the amplifier sockets J14 / J15 are gone. On the board now:

| Part | What | Placed at (back, mm) |
| --- | --- | --- |
| J18, J19, J20, J21 | header positions 1–4 (`DigiDash_Accessory:Port_Header_2x05`) | (−74, 28.5), (−16, 28.5), (−84, 74), (−84.7, 97.3) |
| J17, J22 | cable ports 1–2 (JST PH S4B-PH-K, through-hole) | (45.65, 17.95), (65.65, 17.95), top edge |
| F1–F8 | 0.5 A PTCs (MF-R050): +5 V and +12 V for each header position | beside their position |
| F9, F10 | 0.5 A PTCs: +5 V for each cable port | beside J17 / J22 on the top edge |
| D2 | NUP2105L CAN ESD clamp (SOT-23) | (34.5, 59.7) |

Everything is placed from the old slot areas outward, clear of other parts' courtyards and of existing copper, and with
a 50 × 26 mm carrier envelope kept free of back-side parts at each header position. The cable ports sit on the top edge (side entry, the socket overhangs the edge by about 1.3 mm), each with its PTC beside it and silkscreen pin labels (5V, H = CANH, L = CANL, G = GND) and a name (CONSOLE, SPARE) on the back. The screen headers will move once
the screens are laid out with the bezel, so expect to re-route then: run **Update PCB from Schematic**, refill the
zones (**B**) and re-run the autorouter. All tracks were ripped up and rerouted from scratch when the cable ports moved.

Accessories no longer plug into slots shaped for one module. The DigiDash board offers **ports**, and every
accessory is a **carrier board** with its own MCU and CAN transceiver, in whatever shape suits it. A port carries only
power and the CAN bus, so the main board never needs to know what is plugged in.

There are two kinds of port with the same bus on them:

| Port | Connector on the DigiDash board | For |
| --- | --- | --- |
| **Header position** | 2×5 shrouded header, 2.54 mm, plus two M3 standoff holes | A carrier stacked on the board, or connected by a short ribbon |
| **Cable port** | JST PH 4-pin through-hole, side entry, on the board edge | Off-board devices on a thin cable (the console) |

## Header position

### Where they go

The front of the DigiDash board belongs to the three screens (they plug face down onto J5 / J1 / J4), so **carriers
mount on the back**, flat, with their parts facing away from the board into the dash cavity. The back already carries
other plug-in boards that are **not** accessory ports and stay as they are: the TVP5150 video module (J13, parallel video
straight into the center's camera pins) and the FRAM board (FRAM1, on the ATmega). They, and the tall or
cable-bearing parts, are keep-outs for carrier positions:

| Area on the back (board coordinates, mm) | First revision | Now |
| --- | --- | --- |
| x −97…−51, y 16…41 | U11 DevKit (slot 1) | header position J18 |
| x −39…7, y 16…41 | U12 DevKit (slot 2) | header position J19 |
| x −112…−55, y 62…112 | U3 DevKit (slot 0, audio) and the J14 / J15 amplifier sockets | header positions J20, J21 |
| x ≈112…125, y 71…94 and toward the right edge | J13 TVP5150 video module | keep-out |
| x ≈132…138, y 22…39 | FRAM board | keep-out |
| x 16…34, y 80…110 | LM2576 (TO-220, standing), L1, C3 | keep-out (tall) |
| x 60…89, y 60…66 | PTC thermistors TH1–TH4 (standing, ~17 mm) | keep-out (tall) |
| bottom edge, y ≈ 111 | J6 / J7 / J9 / J10 harness connectors | keep clear for the plugs and cables |
| left edge | J11 / J12 RCA jacks | keep clear for the plugs |
| x 142…155, y 22…41 | J2 AVR ISP, J3 sensors | keep reachable |

**Depth**: the DevKits in their sockets already stand about 20 mm off the back, as do the regulator and thermistors.
A flat carrier (about 11 mm stack plus ordinary parts) fits in that same depth, so carriers add nothing to what the
board already needs behind the dash. Standing (perpendicular) carriers are not part of the standard; if one is ever
needed it can use a right-angle socket and an L-bracket on the same two M3 holes.

### Pinout

Looking at the back of the DigiDash board (and at a carrier's component side, which faces the same way):

| Pin | Signal | | Pin | Signal |
| --- | --- | --- | --- | --- |
| 1 | +5 V | | 2 | +5 V |
| 3 | GND | | 4 | GND |
| 5 | CANH | | 6 | CANL |
| 7 | GND | | 8 | +12 V switched |
| 9 | reserved (no connect) | | 10 | reserved (no connect) |

- **+5 V**: from the DigiDash 5 V rail through a resettable fuse per position (0.5 A hold). Two pins share the current.
- **+12 V switched**: the ignition feed after the board's input protection, through its own 0.5 A resettable fuse per
  position. It is there for carriers that switch relays or need more power than 0.5 A at 5 V (they regulate it down
  themselves). It is on whenever the key is on, like everything else.
- **CANH / CANL**: the board's bus, side by side and next to ground (the best a ribbon can do for a pair).
- **9 / 10**: reserved. Carriers leave them unconnected, so they can be given a job later without breaking anything.
- Nothing else is on the header: no I2S, SPI or UART. Anything a carrier needs beyond CAN stays on the carrier.

### Mechanical

Footprints: [`DigiDash/DigiDash_Accessory.pretty`](../../DigiDash/DigiDash_Accessory.pretty)
(`Port_Header_2x05` on the DigiDash board, `Carrier_Header_2x05` on a carrier).

- The DigiDash board has a **shrouded (boxed) 2×5 header**. It takes either a carrier's 2×5 **female header**
  (fitted on the carrier's underside) or a **keyed IDC ribbon plug**.
- Coordinates are relative to pin 1; pin 2 is at +2.54 mm X, and pins 3, 5, 7, 9 run down +Y in 2.54 mm steps.
  The header's centre is at (1.27, 5.08).
- **Two M3 holes** (3.2 mm, plated, tied to GND on both boards):
  - **H1** at (1.27, −15.24): 20.32 mm from the header centre, beyond pin 1.
  - **H2** at (8.89, 25.40): 20.32 mm the other way, **offset 7.62 mm toward the even-pin side**.

  The pattern is deliberately not symmetric. A shrouded header takes a plain female header either way round, and
  turned 180° a carrier would put +12 V on its ground pin. With these holes it cannot be screwed down turned around.
- **Standoffs**: M3, carrier behind the DigiDash board with its component side facing away from it and its female
  header on the side facing the board. Seen from behind, pin 1 is in the same place on both. In KiCad the
  `Port_Header_2x05` footprint is placed on the back layer (it flips; the asymmetric holes still stop a turned carrier)
  and `Carrier_Header_2x05` goes on the carrier as drawn (socket on the carrier's bottom side). The board-to-board height follows from the parts: a boxed header and an 8.5 mm female
  header give about 11 mm. Check it against the parts on hand before ordering standoffs.
- **Envelope**: a carrier may be any shape that clears the neighbouring positions. The space per position and the
  height limit under the enclosure are set when the board is laid out against the bezel.

### Ribbon

A carrier can also sit elsewhere on a 10-way IDC ribbon from a header position. Same pinout, keyed plugs both ends.
Keep it under 30 cm (it is a stub on the bus, see below).

## Cable port

JST PH 4-pin, side entry (S4B-PH-K), through-hole so it hand-solders, on the board edge. It is not locking. The pin
order is the DroneCAN / Pixhawk one (1 +5 V, 2 CANH, 3 CANL, 4 GND), but the PH connector is not GH-compatible, so
the cable is a PH-to-PH one you make up:

| PH pin | Signal |
| --- | --- |
| 1 | +5 V (0.5 A resettable fuse) |
| 2 | CANH |
| 3 | CANL |
| 4 | GND |

The **console** (ESP32-S3, SSD1322 OLED, encoders; `docs/protocols/can_bus.md`) uses a cable port. It is not
special: any off-board device can use one, and the console would also work from a header position on a ribbon.
The board has two cable ports, J17 (the console) and J22 (spare). J17 was a JST PH with 1 +5 V, 2 GND, 3 CANL, 4 CANH
on the first revision; the pin order changed when it became a GH and stayed changed when it went back to PH.

A device that needs more than 0.5 A, or +12 V, uses a header position instead (or a ribbon from one).

## The bus

- **500 kbit/s**, termination (120 Ω) only at the two ends of the bus **on the DigiDash board**. Carriers and cable
  devices never terminate, so any of them can be unplugged and the bus keeps working.
- Every port is a stub off the board's bus. Keep each stub (ribbon or cable) **under about 30 cm**. A device that has
  to be farther away either gets two connectors so the bus passes through it (it then sits on the bus instead of on
  a stub), or the whole bus runs at 250 kbit/s (`ELC_CAN_BITRATE_KBPS=250` on every node), which doubles what it
  tolerates.
- One CAN ESD protection diode on the DigiDash board. Carriers fit their own if they have long cables.

## Power budget

The DigiDash 5 V rail (LM2576T-5, 3 A) also feeds the three displays. Budget about **1 A in total at 5 V for all
ports** until the displays' draw is measured; the per-port fuses stop one carrier from taking the dash down.
Carriers that need more (audio amplifiers) take +12 V from their header position and regulate it themselves.

## Node numbers and CAN IDs

What a carrier says on the bus to use the dash's alerts, sensors, menu, input and sounds is the channel protocol:
[`docs/protocols/can_channels.md`](../protocols/can_channels.md). The ranges below are each node's private IDs.

**A slot card's node number comes from its slot, never from its firmware or a jumper** (one exception, the sensor
card, below):

> **node = `0x14` + (slot − 1)**, slot 1 … 6 → `0x14` … `0x19`, read from the slot ID pin (11) at boot.

No card kind has a node number of its own (not the audio card, not GPS, not LTE), so cards never need configuring,
two identical cards in different slots never clash, and moving a card to another slot just changes its number. Nobody
addresses a service by node number anyway: the center and the other cards find the audio sink, the gateway, the GPS
source and so on from each node's NET ANNOUNCE (node type, product, produces / consumes;
[`can_channels.md`](../protocols/can_channels.md)). Every node heartbeats on `0x700 + node` once a second, so the
center sees what is on the bus.

| Node | Message range | Who |
| --- | --- | --- |
| `0x10`–`0x12` | `0x400`–`0x4BF` | rev 1 carriers only (the audio bridge's GPIO13 / GPIO23 straps: open = `0x10`, a jumper to GND picks `0x11` / `0x12`) |
| `0x13` | `0x4C0`–`0x4FF` | **the console** (`ELC_CAN_NODE_CONSOLE`, on a cable port). The one fixed accessory number |
| `0x14`–`0x19` | `0x500`–`0x67F` (`0x400 + 0x40·(node − 0x10)`) | **slot cards**, by slot (slot 1 = `0x14` … slot 6 = `0x19`) |
| `0x1A`–`0x1B` | `0x680`–`0x6FF` | other cable-port devices (set in their own configuration) |

- **Reading the slot.** A card that reads no valid slot (the pin floats near 3.3 V: on the bench, or a rev 1 carrier)
  does not guess: it stays off the bus and logs the reason on its debug serial, unless its debug console gives it a
  node for the bench. The audio card is the exception: with no slot it takes slot 1's node (`0x14`) at runtime, so
  the shipped image runs on the bench with no main board.
- **Fixed message IDs are not node numbers.** A card may still send fixed, documented message IDs (the GPS card's
  `0x222`–`0x226`); those identify the data, not the sender, so a bus has one card of that kind.
- The screens (`0x01`–`0x03`, from their position strap) and the sensor pack (`0x04`) are part of the dash itself.
  The sensor pack now lives on a slot card ([`SensorCard/`](../../SensorCard)), but it **keeps the fixed node `0x04`**
  whatever slot it is in: the screens and the center treat `0x04` as the sensor pack, and there is only ever one. It
  does not read the slot ID pin. It may go in any slot but slot 1 (kept for the audio card's tall parts).

The private ranges are the same formula as the first revision's (`0x400` for `0x10`, `0x4C0` for the console).

## Choosing the MCU for a carrier

| Carrier | MCU | Why |
| --- | --- | --- |
| Small sensor or relay nodes | ESP32-C3 or C6 | CAN controller (TWAI) built in, cheap, small |
| Anything with a UI | ESP32-S3 | More pins and RAM, USB; the console |
| Bluetooth audio | classic ESP32 with PSRAM (ESP32-DevKitC-VE / WROVER-E, or the carrier's PICO-MINI-02-N8R2) | The only one with Bluetooth Classic (A2DP / AVRCP). PSRAM: with a phone streaming, a PSRAM-less ESP32 has ~32 KB of RAM left, too little for the album-art copies |
| Avoid | RP2040 | No CAN controller: needs an MCP2515 or software CAN |

Each carrier has one CAN transceiver: MCP2562 (5 V VDD, 3.3 V VIO, STBY low), as on the DigiDash board today.

## Example: the audio carrier (rev 1)

Rev 2's audio card (`AudioCarrier/`, slot 1) is described in [`AudioCarrier/README.md`](../../AudioCarrier/README.md).
What slot 0 did on rev 1, as a carrier on a header position:

- ESP32-DevKitC-VE (ESP32-WROVER-E, 8 MB PSRAM; same outline and 2×19 pinout as the DevKitC-32, which it replaces) in
  2×19 sockets, MCP2562 on GPIO32 (TX) / GPIO33 (RX, through 1 kΩ). GPIO16 / 17 go to the PSRAM.
- The two MAX98357A amplifiers (today's J14 / J15), with the speaker terminals on the carrier.
- A 12 V → 5 V buck for the amplifiers from the header's +12 V: at full volume they draw more than the 0.5 A port
  fuse allows at 5 V. The DevKit runs from the port's +5 V (its own 3.3 V regulator; its 3V3 pin stays unconnected).
- Node `0x10`.
