#ifndef STM32_BOOT_H
#define STM32_BOOT_H

// The CAN bootloader of the STM32G0B1KBU6 sensor card (firmware/stm32_boot), and what the app needs to hand over.
//
// Flash (128 KB, 2 KB pages):
//   0x08000000-0x08003FFF  the bootloader (pages 0-7)
//   0x08004000-0x0801F7FF  the app (110 KB), linked there by board_build.flash_offset (sensor_card_stm32/platformio.ini)
//   0x0801F800-0x0801FFFF  the "app valid" record (page 63): magic, image size, image CRC-32, ~magic. Zeroed before
//                          the first block of a new image is written, written after its CRC matched. Left erased
//                          (all 0xFF) the app counts as valid if its vectors look right: an app flashed alone over SWD.
// RAM 0x20000000-0x20000007: the request (STM32_BOOT_REQUEST, then its complement). The app writes it and resets;
// the bootloader reads and clears it before anything else (its own RAM starts at 0x20000010).
//
// The update is the firmware profile of BULK (docs/protocols/can_channels.md): an .elcfw whose image is the app's
// flash from 0x08004000 (tools/stm32_fw.py makes it from the app's firmware.bin). As on the PIC cards, the app does
// not take the image: on a WRITE of its own product and build it sets the request and resets, and the bootloader,
// on the bus as the same node by then, takes the writer's next WRITE (0.6 s later).
#define STM32_BOOT_APP_BASE 0x08004000UL
#define STM32_BOOT_MARK_ADDR 0x0801F800UL
#define STM32_BOOT_CAPACITY (STM32_BOOT_MARK_ADDR - STM32_BOOT_APP_BASE)
#define STM32_BOOT_MAGIC 0x21505041UL      // "APP!"
#define STM32_BOOT_REQ_ADDR 0x20000000UL
#define STM32_BOOT_REQUEST 0xB0075747UL    // "stay in the bootloader and take an update"

#endif
