# CAN bootloader, PIC slot cards (PIC18F26Q83)

Every module takes its firmware updates over CAN, whatever chip it uses. The programmer is needed only once per card,
to put this bootloader in. After that, updates go over the bus like the screens' do.

This folder builds the bootloader for the GPS card and the radio card (rev B). The STM32 sensor card has its own
chip side in [../stm32_boot](../stm32_boot/README.md) and shares the transfer logic, `src/boot_core.c`.

## Flash layout

| Where | What |
| --- | --- |
| `0x0000-0x3FFF` | the bootloader (about 12.4 KB of 16 KB). Its interrupt vectors jump to the app's (`0x4008`, `0x4018`). |
| `0x4000-0xFFFF` | the app (48 KB), linked with `-mcodeoffset=0x4000`. `tools/pic_fw.py` moves its vector instructions up there. |
| EEPROM `0x3F0-0x3F1` | "app valid" marker (`5A A5`). Cleared before the first page of a new image is erased, written after its CRC matched. |
| EEPROM `0x3F2-0x3F9` | image size and CRC-32 (for reading back; not checked at boot) |
| EEPROM `0x3FF` | `A5` = start in the bootloader and take an update (the app sets it, the bootloader clears it) |

At reset, if the marker is set and no update was asked for, the bootloader jumps to the app straight away.
Otherwise it joins the bus as the card's own node, with firmware version 0 in its heartbeat and ANNOUNCE.
It waits for an update. If none comes within 10 s and the old app is still whole, it restarts into the app.

## How an update goes

1. The writer (`tools/fw_update.py`, through the console's USB or a USB-CAN adapter) sends a firmware WRITE for the
   card's product and build.
2. The running app sees it is for itself, saves what it must (the radio saves its station), sets the request byte and resets.
3. The writer repeats the WRITE 1 s later. The bootloader is on the bus by then, as the same node, and takes it.
4. Then a page at a time: the bootloader grants the chunks of one 256-byte page and collects them in any order.
   A lost frame is asked for again on its own. When the page is whole, it erases, writes and reads it back.
   - The header is checked before anything is erased: product, build, size and CRC.
   - The marker is cleared before the first page is written.
5. After the last page it compares the CRC of the whole image. If it matches, it writes the marker, sends END ok and
   restarts into the new app 1.5 s later.

If the transfer fails, the marker stays cleared and the card stays in the bootloader, ready for another try.
The failure can be a CRC mismatch, the writer giving up, or a power cut.
The bootloader itself is never written over CAN, so a card can always be reached again.

48 KB takes about 13 s on the bench simulation.

## Build

From each card's folder, `make` builds everything:

| File | For |
| --- | --- |
| `build/<card>-full.hex` | the programmer, once: bootloader + app + config bits + the marker |
| `build/<card>.elcfw` | every update after that, over CAN |

`make` here builds only the bootloaders (`build/gps-card-boot.hex`, `build/radio-card-boot.hex`; `CARD=gps` for one).

## Flash a card the first time

With a PICkit 4, PICkit 5 or MPLAB Snap on J3 (6-pin ICSP, pin 1 = MCLR, the arrow):

1. Put the card in a main board slot, or power it from 3.3 V. **Do not let the programmer power it.**
2. Connect the programmer to J3.
3. From the card's folder (add `TOOL=PK5` for a PICkit 5):

   ```bash
   make flash
   ```

   This writes `build/<card>-full.hex` and erases the whole chip first, EEPROM included.
   That clears the radio's saved stations and settings.

With MPLAB IPE instead: Device `PIC18F26Q83`, your tool, browse to `build/<card>-full.hex`, Program.

## Update a card over CAN

```bash
python3 tools/fw_update.py --usb /dev/cu.usbmodem1101 firmware/radio_card_pic/build/radio-card.elcfw
```

Through the console's USB port (or `--can` with a USB-CAN adapter on J16). Every card of that product and build on
the bus takes it.

## Tests

- `make test`: host tests (no XC8 needed).
  - `test_app.c` checks which WRITEs make an app hand over.
  - `tools/fw_update.py --test` runs the real writer against `boot_core.c` with lost frames, another card on the bus,
    another build, an image too big, and a corrupt image.
- `make sim-test`: the NVM side (`page_write`, the marker) in the MPLAB simulator.
  - It found that the simulator does not give back a page written from the NVM buffer RAM.
  - So the bootloader erases the page and writes it a word at a time (read back after each page). That passes.

## Known gaps

- **Not run on a card yet.** Everything above is host- and simulator-tested only.
- No "only while parked" check: the screens refuse an update while the car moves, but the cards' bootloaders don't.
- The boot block's hardware write protection (`WRTB`) is off, so a bug in an app could still erase it.
- Config bits are shared by the bootloader and the app (`pic_common/pic_config.h`), and an update cannot change them.
