// pic_boot_is_update: which WRITEs make an app hand over to the bootloader.
#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "elc_can.h"
#include "pic_boot.h"

static uint8_t write_msg(uint8_t *p, uint8_t kind, uint16_t object, const char *variant) {
  uint8_t n = 0;
  p[n++] = ELC_BULK_WRITE;
  p[n++] = 0;     // dest: everyone
  p[n++] = 0x41;  // tag
  p[n++] = kind;
  elc_put16(p + n, object);
  n += 2;
  elc_put32(p + n, 30000);
  n += 4;
  elc_put32(p + n, 0x12345678UL);
  n += 4;
  p[n++] = 3;  // session
  if (kind == ELC_BULK_KIND_FIRMWARE) {
    elc_put16(p + n, 2);
    n += 2;
    memcpy(p + n, variant, strlen(variant));
    n += (uint8_t)strlen(variant);
  }
  return n;
}

int main(void) {
  uint8_t p[64], n;
  n = write_msg(p, 2, 9, "radio-card");
  assert(pic_boot_is_update(ELC_CH_BULK, p, n, 9, "radio-card"));
  assert(!pic_boot_is_update(ELC_CH_UI, p, n, 9, "radio-card"));         // another channel
  assert(!pic_boot_is_update(ELC_CH_BULK, p, n, 5, "radio-card"));       // another product
  assert(!pic_boot_is_update(ELC_CH_BULK, p, n, 9, "radio-card-b"));     // another build (longer)
  assert(!pic_boot_is_update(ELC_CH_BULK, p, n, 9, "radio"));            // another build (shorter)
  n = write_msg(p, 2, 9, "");
  assert(pic_boot_is_update(ELC_CH_BULK, p, n, 9, "radio-card"));        // no build named
  n = write_msg(p, 1, 9, "");
  assert(!pic_boot_is_update(ELC_CH_BULK, p, n, 9, "radio-card"));       // a sound clip, not firmware
  p[0] = ELC_BULK_WANT;
  assert(!pic_boot_is_update(ELC_CH_BULK, p, 7, 9, "radio-card"));
  printf("pic_boot app tests passed\n");
  return 0;
}
