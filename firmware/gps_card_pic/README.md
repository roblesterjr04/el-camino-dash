# GPS card firmware, rev B (PIC18F26Q83)

For the GPSCard2 board (`GPSCard2/`): PIC18F26Q83 in a DIP-28 socket, MCP2562 CAN transceiver, 16 MHz crystal.

## What it does

- Reads plain NMEA from any GPS puck on J2 (RMC, GGA, GSA, GSV). It finds the puck's rate by itself: 9600, 38400,
  then 115200 baud. If the puck goes quiet for 3 s, it searches again.
- Sends 0x222–0x226 (position, motion, quality, time, status; see `docs/hardware/gps_card.md`). These go out on each
  fix and at least once a second.
- Sends the heartbeat 0x700 + node once a second.
- Speaks the channel protocol, so the center sees the card. It sends ANNOUNCE (product 0x0005, "GPS card") and four
  SENSOR values: speed, heading, altitude, satellites. It answers QUERY, IDENTIFY (fast LED blink) and RESTART.
- Has a read-only menu page, so it shows in the center's accessories and the console's menu: GPS status (No puck,
  Searching, 2D fix, 3D fix), satellites, latitude and longitude. The values refresh each second while the page is open.
- Takes its node from the slot resistor: 0x14 + slot − 1. With no valid slot (not in a main board), it stays off the
  bus.
- **LED:**
  - off: no puck heard
  - slow blink: puck heard, no 3D fix
  - on: 3D fix
  - fast blink: IDENTIFY

**Not included, by choice:**
- u-blox setup: no 5 Hz and no accuracy figures. NMEA once a second works with every puck.
- The CAN-over-USB link (`can_relay.py`).
- A serial console on J4 and LOG lines.

**Bench testing therefore needs a real CAN bus:** a main board slot, or the card's CAN lines wired to another node
with 120 Ω termination.

## Files

| File | Contents |
|---|---|
| `src/nmea.c` | NMEA parser and epochs (host-tested) |
| `src/gps_out.c` | frames 0x222–0x226, sensors, scheduling, puck baud search, LED (host-tested) |
| `src/gps_ui.c` | the read-only menu page: status, satellites, latitude, longitude (host-tested) |
| `src/main.c` | the wiring |
| `src/hw_pic.c` | the card's own pins: UART1 to the puck, the LED |
| `../pic_common/elc_can.c` | heartbeat, channel framing, ANNOUNCE, QUERY, SENSOR and UI encoding (host-tested against `firmware/elc_can`); shared with the radio card |
| `../pic_common/pic_base.c` | config bits, clock, Timer0, ADC, watchdog, unique ID, EEPROM |
| `../pic_common/hw_can.c` | the CAN module (classic CAN 2.0 only on the Q83) |

## Build

You need **MPLAB XC8** (free licence) and **MPLAB X**, which provides IPE and the PIC18F-Q DFP, both from
microchip.com.

```bash
make
```

That produces `build/gps_card.hex`. The host tests need no XC8:

```bash
make test
```

## Flash

Once per card, with a PICkit 4, PICkit 5 or MPLAB Snap on J3 (6-pin ICSP, pin 1 = MCLR, the arrow). This puts in the
CAN bootloader and the app together; after that, updates go over CAN.

1. Put the card in a main board slot, or power it from 3.3 V. **Do not let the programmer power it.**
2. Connect the programmer to J3.
3. From this folder (add `TOOL=PK5` for a PICkit 5):
   ```bash
   make flash
   ```
   Or MPLAB IPE: Device `PIC18F26Q83`, your tool, browse to `build/gps-card-full.hex`, Program.

LVP stays on, so a Snap can program it.

## Update over CAN

`make` also writes `build/gps-card.elcfw`. Send it through the console's USB port:

```bash
python3 tools/fw_update.py --usb /dev/cu.usbmodem1101 firmware/gps_card_pic/build/gps-card.elcfw
```

The app hands over to its bootloader, which takes the image a page at a time and restarts into it (about 13 s).
How it works and what is still untested: [../pic_boot/README.md](../pic_boot/README.md).

## First bench run: what to check

Nothing here has run on a chip yet, and nothing has been compiled with XC8. These are the open points, most likely
first:

1. **The config pragma names.** These names are taken from the datasheet but unconfirmed in XC8: `VBOR_2P85`,
   `FCMENP`/`FCMENS`, `BPEN`/`BOOTPOR`. If XC8 rejects one, look up the right name in MPLAB X (Window → Target Memory
   Views → Configuration Bits).
2. **CAN silent?**
   - The CAN clock is the 64 MHz system clock. The datasheet recommends 20–40 MHz and gives no maximum. Rebuild with
     the 16 MHz crystal instead:
     ```bash
     make EXTRA=-DCAN_CLOCK_FOSC=0
     ```
   - `CAN_RAM_ADDR` (0x2000) must be in data RAM. If the build complains, pick another address.
3. **Received frames have the wrong length** (the card ignores QUERY): the length byte is 4 on the Q84, but the Q83
   table says 5. Rebuild with:
   ```bash
   make EXTRA=-DCAN_RX_DLC_BYTE=5
   ```
4. **The LED.** It should start blinking slowly within a few seconds of a puck seeing the sky. If it stays dark, check
   the puck's TX goes to J2 pin 3 (RC7).
5. **The heartbeat 0x700 + node** should appear once a second on the bus. If not, check the slot voltage on RA1. The
   card stays silent without a valid slot.
