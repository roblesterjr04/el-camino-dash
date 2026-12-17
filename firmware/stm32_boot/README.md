# CAN bootloader, sensor card rev B (STM32G0B1KBU6)

The sensor card takes its firmware updates over CAN, like every other module. The ST-Link on J6 is needed only once
per card, to put this bootloader in.

The transfer logic is the PIC cards' (`../pic_boot/src/boot_core.c`, host-tested there). This folder is the chip side,
`src/boot_main.c`. It uses registers only (CMSIS headers, no HAL, no interrupts), about 6.9 KB.

## Flash layout

| Where | What |
| --- | --- |
| `0x08000000-0x08003FFF` | the bootloader (pages 0-7), never erased over CAN |
| `0x08004000-0x0801F7FF` | the app (110 KB), linked there by `board_build.flash_offset` in `../sensor_card_stm32/platformio.ini` |
| `0x0801F800` (page 63) | "app valid" record: magic, image size, CRC-32, ~magic |
| RAM `0x20000000-07` | the app's request to stay in the bootloader (a magic word and its complement) |

At reset the bootloader checks the record and the request before touching any hardware.
If the app is valid and no update was asked for, it jumps to the app.

The app counts as valid in either of these cases, as long as its vectors point into the app area:

- the record is written, or
- the record page is still erased. That happens when the app went in alone over SWD with `pio run -t upload`.

During an update the record holds zeros, so a half-written app never starts.

## Hardware it uses

| | |
| --- | --- |
| Clock | the 8 MHz oscillator on PC14 (HSE bypass) as SYSCLK, else the 16 MHz HSI; no PLL |
| CAN | FDCAN1 on PA11/PA12, 500 kbit/s, the app's timing (16 quanta, 75 %), node `0x04`, heartbeat firmware version 0 |
| Time | TIM2 counting milliseconds; a flash erase stalls the CPU about 22 ms and no tick is lost |
| Flash | each 2 KB page erased when its first 256-byte block comes, written as double-words, read back |
| Other | IWDG 4 s. PA15 high (holds the main board's rail, as the app does). LED PB5: slow blink waiting, fast while receiving. |

## Update steps

The same steps as the PIC cards ([../pic_boot/README.md](../pic_boot/README.md#how-an-update-goes)):

1. The app hears a firmware WRITE for product 8, build `sensor-card-b`.
2. It flushes the FRAM (calibration, the odometer's fraction), sets the request and resets.
3. The bootloader takes the writer's next WRITE.

A whole 110 KB app takes about 28 s on the bench simulation.

## Build and flash

From `../sensor_card_stm32`, `make` builds the app with PlatformIO, this bootloader and both files:

| File | For |
| --- | --- |
| `build/sensor-card-b-full.hex` | the ST-Link, once: bootloader + app + record |
| `build/sensor-card-b.elcfw` | every update after that, over CAN |

To flash a card the first time, with an ST-Link on J6 and the card powered from its slot:

```bash
make flash
```

This runs OpenOCD from PlatformIO's packages. `make flash` in this folder writes the bootloader alone.

To update over CAN:

```bash
python3 tools/fw_update.py --usb /dev/cu.usbmodem1101 firmware/sensor_card_stm32/build/sensor-card-b.elcfw
```

## Known gaps

- **Not run on a card yet**; the core is host-tested (`tools/fw_update.py --test`, "stm32 card"), the chip side is not.
- The FDCAN, flash and clock code is written from the reference manual and the HAL's layout. The first card on the
  bench is its test.
- If the 8 MHz oscillator is missing, the 16 MHz HSI runs CAN. Its tolerance is fine on the bench but marginal hot or cold.
- No "only while parked" check, and the boot pages are not write-protected (`WRP` option bytes left as they are).
