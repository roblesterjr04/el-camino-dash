#ifndef PIC_BOOT_H
#define PIC_BOOT_H

// The CAN bootloader of the PIC18F26Q83 slot cards (firmware/pic_boot), and what an app needs to hand over to it.
//
// Flash: the bootloader owns 0x0000-0x3FFF; the app is linked at 0x4000 (XC8 -mcodeoffset=0x4000) and runs to the
// end of flash (0xFFFF). The bootloader's interrupt vectors jump to the app's (0x4008, 0x4018).
// EEPROM: the bootloader owns 0x3F0-0x3FF (the app's settings start at 0):
//   0x3F0..0x3F1  "app valid" marker (0x5A 0xA5): written after the whole image is in flash and its CRC matched,
//                 cleared before the first page of a new image is erased
//   0x3F2..0x3F5  image size u32, 0x3F6..0x3F9 image CRC-32 u32 (for consoles; not checked at boot)
//   0x3FF         0xA5 = "start in the bootloader and take an update" (the app sets it, the bootloader clears it)
//
// The update itself is the firmware profile of BULK (docs/protocols/can_channels.md): an .elcfw file whose image is
// the app's flash from 0x4000 (tools/pic_fw.py makes it). The app does not take the image: when it hears a WRITE of
// its own product and build, it sets the request and restarts; the writer sends the WRITE again 0.6 s later and the
// bootloader, by then on the bus as the same node, takes it.
#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define PIC_BOOT_APP_BASE 0x4000UL
#define PIC_BOOT_FLASH_END 0x10000UL
#define PIC_BOOT_PAGE 256u
#define PIC_BOOT_CAPACITY (PIC_BOOT_FLASH_END - PIC_BOOT_APP_BASE)

#define PIC_BOOT_EE_MARK 0x3F0u
#define PIC_BOOT_EE_SIZE 0x3F2u
#define PIC_BOOT_EE_CRC 0x3F6u
#define PIC_BOOT_EE_REQUEST 0x3FFu
#define PIC_BOOT_MARK0 0x5Au
#define PIC_BOOT_MARK1 0xA5u
#define PIC_BOOT_REQUEST 0xA5u

#define ELC_CH_BULK 0x320u
#define ELC_CH_BULK_DATA 0x340u
#define ELC_BULK_INFO 0x01u
#define ELC_BULK_WRITE 0x82u
#define ELC_BULK_WANT 0x83u
#define ELC_BULK_END 0x84u
#define ELC_BULK_KIND_FIRMWARE 2u

/** In the app's on_transfer: true when this is a firmware WRITE for this card (its product, and its build or none
 *  named). listens must include ELC_CH_BIT(ELC_CH_BULK), and ELC_RX_KEEP must hold the WRITE (52). */
bool pic_boot_is_update(uint16_t base, const uint8_t *p, uint8_t n, uint16_t product, const char *variant);
/** Sets the request and restarts into the bootloader (PIC only). */
void pic_boot_enter(void);

#ifdef __cplusplus
}
#endif
#endif
