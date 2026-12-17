// The app's side of the CAN bootloader (pic_boot.h): recognise an update and hand over.
#include "pic_boot.h"

#include <string.h>

#include "elc_can.h"

bool pic_boot_is_update(uint16_t base, const uint8_t *p, uint8_t n, uint16_t product, const char *variant) {
  uint8_t vlen, i;
  // WRITE: op, dest, tag, kind, object u16, size u32, crc u32, session, fw u16, build text (to the end)
  if (base != ELC_CH_BULK || n < 15 || p[0] != ELC_BULK_WRITE || p[3] != ELC_BULK_KIND_FIRMWARE) return false;
  if (elc_get16(p + 4) != product) return false;
  if (n <= 17) return true;  // no build named
  vlen = (uint8_t)(n - 17);
  for (i = 0; i < vlen; i++) {
    if (p[17 + i] == 0) break;
    if (!variant[i] || variant[i] != (char)p[17 + i]) return false;
  }
  return variant[i] == 0;
}

#ifdef __XC8
#include "pic_hw.h"

void pic_boot_enter(void) {
  hw_ee_write(PIC_BOOT_EE_REQUEST, PIC_BOOT_REQUEST);
  hw_restart();
}
#endif
