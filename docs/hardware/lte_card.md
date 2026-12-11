# LTE gateway card

**Status: rev B drawn (2026-12-09), not ordered.** Schematic and 2-layer board in [`LTECard/`](../../LTECard/README.md),
made by generator scripts. Rev B uses the real core board, the **SIMCom A7670G-LABE core board**, in place of rev A's
guessed one. It rests on assumptions about that board (VDD is its supply, logic at VDD level, pin 1 at VDD) listed in
`LTECard/README.md`: check them on the bench before ordering.

**Rev C, [`LTECard2/`](../../LTECard2/README.md)** (2026-12-11), is the alternative for other LTE boards: a 12-pin header
for an A7670G mini board, a SIM7600 breakout or another board with a UART, with solder jumpers for the supply
(3.3 / 3.8 / 5.0 V) and the I/O level, and level translators; 4 layers. Its spec: [`lte_card2.md`](lte_card2.md).

A slot card that gives the dash internet. An **ESP32-S3** talks to an **LTE Cat-1 core board** (a ready-made
breakout, plugged in on pin headers) and **does the dash's online work itself**: street name, weather, time zone,
incoming SMS. It broadcasts only the results on CAN (the ONLINE channel, `docs/protocols/can_channels.md`), so the
screens never need Wi-Fi for these. A Wi-Fi access point is there too, **off by default**: turned on from the menu for
a phone in the car or a bulk download (screen firmware), and the center can then join it on its own (NET gateway).

```
                                                          ┌── CAN: ONLINE (place, weather, time zone, messages, status),
 LTE antenna ── IPEX ── LTE core board ══ cable, UART (PPP) ══ ESP32-S3    NET (ANNOUNCE, GATEWAY STATUS, WIFI OFFER)
                                                          │      ◄── CAN: GPS position (0x222) from the GPS card
                                                          └── Wi-Fi access point (optional) ── phone, bulk downloads
```

## The LTE core board

**SIMCom A7670G-LABE core board** (LTE Cat-1, global bands, 2G fallback, voice): about 32 × 32 mm, the A7670G on its
underside, and on top a nano-SIM slot, IPEX antenna sockets and two 1.25 mm wire-to-board connectors (MX1.25 /
PicoBlade type). The same PCB is sold with SIM7000 / SIM7070 / SIM7670 modules, so not every socket is used:

| Connector | What | Use on this card |
| --- | --- | --- |
| **TO MCU**, 7 pins | SLEEP, STATUS, power switch (L off, H on), MCU_TX, MCU_RX, GND, VDD (+1.2 to 4.2 V) | Its cable (MX1.25 to single Dupont sockets, supplied with the board) to **J2**, a 1 × 7 2.54 mm right-angle header. **VDD = the board's supply, 3.8 V** from the card's buck; GND = AUX_GND; UART through two 74LVC1T45 whose directions the ESP32 sets; power switch and SLEEP through 1k, STATUS through 10k |
| **USB**, 4 pins | 5 V, D−, D+, GND (assumed order) | Not used (it could flash the module's own firmware from a PC) |
| SIM | nano-SIM slot | The SIM, on the board |
| IPEX "4G" | Main LTE antenna | Pigtail to an SMA bulkhead on the case, external antenna |
| IPEX "CAT1 BT" | The A7670's Bluetooth | Not used (optional second pigtail) |
| IPEX "CAT1 GPS" | GNSS, on module versions that have it | Not used: the GPS card does that job |
| IPEX "NB GPS" | For the SIM7000 / 7070 versions | Not used |

**Decided 2026-12-09: VDD is taken as the board's supply** (its 4.2 V top is the A7670's battery range), and its
logic pins as following VDD. Both are bench checks before ordering (`LTECard/README.md`). There is **no RTS / CTS, RI
or reset** on the connector: PPP runs without flow control, and a stuck module is reset by switching its power off and
on with the power-switch pin.

## Parts

| Part | Choice | Why |
| --- | --- | --- |
| MCU | **ESP32-S3-WROOM-1-N16R8** (16 MB flash, 8 MB PSRAM) | Wi-Fi access point and routing (NAT) in one chip, PSRAM for the network buffers, native USB for programming. Its PCB antenna sits at the card's top-left corner with a keep-out. Option: the **-1U** variant with an IPEX lead to a Wi-Fi antenna on the case panel, if the case is metal |
| LTE | The A7670G-LABE core board on foam tape, its own MX1.25-to-Dupont cable to J2 (1 × 7 2.54 mm right-angle header) | Removable. Ready-made board with the SIM slot and antenna sockets; no RF design on the card |
| CAN transceiver | MCP2562 (VDD 5 V, VIO 3.3 V, STBY low) | As every other node. No termination |
| 3.3 V | AP7361C-33 (1 A) from the slot's 5 V | The ESP32-S3 peaks at about 500 mA with Wi-Fi transmitting |
| LTE supply | **TPS54560B buck** (the main board's 5 V circuit, smaller inductor) set to **3.8 V** from **AUX 12 V** (slot pins 25–30), plus 470 µF bulk at J2 | LTE and 2G transmit bursts reach about 2 A. That would trip the slot's 0.5 A 5 V fuse, so the LTE side runs from AUX |
| UART level shifters | Two **SN74LVC1T45**, 3.3 V ↔ LTE_VDD, direction pins on the ESP32 | Which pin is the board's TX is not documented: the firmware sets each line's direction |
| Programming | **USB-C, mid-mount, on the card's left edge**, to the ESP32-S3's native USB, with BOOT and RESET buttons beside it | Required: the ESP32 comes from assembly blank. Reachable with the card in its slot. USB-C also gives a serial console |
| Debug serial | 1 × 3, 2.54 mm, right angle, beside the USB-C: GND, TX0, RX0 | Second way to flash and log |
| Indicators | Two LEDs: LTE (off / searching / data up), Wi-Fi (access point on, blinks with clients) | |

**Slot pins used:** 1 / 2 (+5 V), GND, 5 / 6 (CAN), 11 (slot ID), 25–30 (AUX 12 V / AUX GND). Everything else is left
unconnected.

### ESP32-S3 pins

| Function | Signals |
| --- | --- |
| LTE UART (UART1) | GPIO41 / GPIO42 through U6 / U7 (directions GPIO39 / GPIO40); TX and RX chosen by the firmware |
| LTE control | power switch GPIO11, SLEEP GPIO38 (outputs through 1k, 100k pull-downs); STATUS GPIO13 (input through 10k) |
| CAN (TWAI) | TX GPIO9, RX GPIO10 |
| Slot ID | GPIO4 (ADC1) with 10k to 3.3 V |
| LEDs | GPIO1, GPIO2 |
| LTE power | BUCK_ON (GPIO14): high turns the LTE buck on |
| AUX present | GPIO5 (ADC1), 220k / 47k from AUX 12 V, the buck's input (tells "no AUX power" from "no signal", before the buck is on) |

No pull-ups on the LTE UART lines on this card: the core board's level shifter may not like them.

## Power

- **ESP32 and CAN:** from the slot's 5 V, so the card always reports on CAN, even without AUX.
- **LTE:** from AUX 12 V through the card's own buck to 3.8 V on the core board's VDD.
- **AUX is constant** (J13 on an unswitched fuse), so the card switches the LTE side itself, with the AI card's
  circuit: GPIO14 (BUCK_ON) turns on a P-FET (Q1, through an N-FET, Q2) that feeds the buck's EN divider. With the key
  off the slot's 5 V is off, so the ESP32 is off, Q1 is off, the buck is disabled and the core board has no power. That
  also keeps a powered core board from feeding current into the unpowered ESP32's pins. Key-off draw from AUX: the
  AUX-present divider (about 55 µA) and the buck's shutdown current (a few µA).
- **With the key off, later:** uploads would need the ESP32 awake (it holds WAKE, which keeps the dash's 5 V on) and
  BUCK_ON high for the upload, then both released. Version 1 does nothing with the key off.

## Board

- **80 × 60 mm**, any slot. Parts side up to 20 mm. The core board lying module side down on foam tape is well under that (check with the board in hand).
- **Placement (parts side):** the core board in the upper right on foam tape, J2 to its left (pins pointing up, the Dupont sockets lying on them), its SIM
  slot facing out (swapping the SIM means pulling the card); the ESP32-S3 module in the upper left with its antenna end on the top edge, away from the LTE antenna lead;
  the buck, regulator and CAN transceiver along the bottom, by the slot header; the USB-C and buttons on the left edge.
- **Antenna:** a short IPEX-to-SMA bulkhead pigtail from the core board to the case panel, then an external LTE antenna
  (roof, windshield or under the dash plastic). Nothing RF on the card itself.
- **Layers:** 2 for rev B (rev A was 4). The buck's input loop tight, its ground into the AUX return.

## Firmware

ESP-IDF (or Arduino-ESP32 3.x, which wraps the same parts):

1. **LTE up:** check AUX present (GPIO5), raise BUCK_ON (GPIO14), wait about 100 ms, power switch high, wait for STATUS, then find the UART direction (GPIO41 as TX with U6 toward the
   board; no `OK` to `AT` at 115200 → GPIO42 as TX with U7 toward the board). Raise the baud rate (921600 at most: no flow control), check the SIM and registration,
   set the APN (a setting, kept in NVS). A module that stops answering is power-cycled with the power switch.
2. **Data:** PPP over the UART (the `esp_modem` component) with **CMUX**, so AT status queries keep working while data
   flows.
3. **Online services, results on CAN (ONLINE channel):** it listens to the GPS card's position on CAN and, when the
   car has moved 50 m and 10 s have passed, looks up the street (OpenStreetMap Nominatim) and broadcasts PLACE. Weather
   and the time zone (Open-Meteo) every 15 minutes. Incoming SMS (AT+CMGR) as MESSAGE. ONLINE STATUS once a second.
   HTTPS keeps one connection open per service, so each lookup costs about 1 KB, not a new TLS handshake.
4. **CAN (node from the slot, `0x14 + (slot − 1)`; product `0x0006`):** heartbeat `0x700 + node` (node type 7); NET ANNOUNCE with the slot; GATEWAY
   STATUS once a second (signal from AT+CSQ, registration from AT+CEREG, data used from the PPP byte counts); act on
   GATEWAY CMD, REFRESH and MESSAGE READ.
5. **Wi-Fi (optional, off by default):** an access point with a random password made on first boot (kept in NVS),
   turned on by GATEWAY CMD or the menu. lwIP NAT (NAPT) routes its clients out through PPP; DHCP gives them the card's
   address as their DNS, and it forwards DNS. Answers WIFI QUERY with WIFI OFFER while it is on.
6. **Later:** upload GPS tracks and trip summaries.

**Data use:** with the access point off, about 1–2 MB per hour of driving (mostly street lookups) and almost nothing
parked.

**Throughput:** Cat-1 offers about 10 Mbit/s down. The UART link to the ESP32 is the real limit (a few Mbit/s at the
highest baud rates the module accepts). That is plenty for maps, weather, updates and telemetry, not for video.
