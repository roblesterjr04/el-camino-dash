// The CAN bootloader (PIC cards, and the STM32 sensor card with its BOOT_* values) on a pipe, for tools/fw_update.py --test: boot_core.c + elc_can.c with the flash in memory, the
// same line protocol as firmware/elc_can/test/host/fw_target_pipe.cpp:
//   in:   n <node hex> <product hex> <variant>    set up (once, first)
//         f <id hex> <data hex>                    a frame from the bus
//         t <ms>                                   time moves to <ms>, then poll; answers "." after its frames
//         drop <every>                             lose one in <every> data frames on the way in (0 = none)
//         q                                        print the result and exit
//   out:  f <id hex> <data hex>                    a frame the bootloader sent
//         r <phase> <bytes> <crc32 hex>            on q: 3 done / 4 failed / 1 receiving / 0 idle, then the image the
//                                                  marker says is in flash (0 0 when it says none)
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "boot_core.h"

static uint8_t flash[BOOT_CAPACITY];  // from BOOT_APP_BASE
static bool mark_valid;
static uint32_t mark_size, mark_crc;
static unsigned pages_written;

static bool tx(const elc_frame *f) {
  uint8_t i;
  printf("f %03x ", f->id);
  for (i = 0; i < f->len; i++) printf("%02x", f->data[i]);
  printf("\n");
  return true;
}
static uint8_t tx_free(void) { return 64; }

static bool page_write(uint32_t addr, const uint8_t *p) {
  if (addr < BOOT_APP_BASE || addr % BOOT_BLOCK || addr + BOOT_BLOCK > BOOT_APP_BASE + BOOT_CAPACITY) {
    fprintf(stderr, "boot_pipe: bad page address %lx\n", (unsigned long)addr);
    exit(2);
  }
  memcpy(flash + (addr - BOOT_APP_BASE), p, BOOT_BLOCK);
  pages_written++;
  return true;
}

/** boot_crc32 takes 16-bit lengths (the PIC); the STM32 image is longer. */
static uint32_t crc_all(const uint8_t *p, uint32_t n) {
  uint32_t crc = 0;
  while (n) {
    const uint16_t k = n > 0x8000u ? 0x8000u : (uint16_t)n;
    crc = boot_crc32(p, k, crc);
    p += k;
    n -= k;
  }
  return crc;
}

static void mark(bool valid, uint32_t size, uint32_t crc) {
  mark_valid = valid;
  mark_size = size;
  mark_crc = crc;
}

int main(void) {
  char line[512], variant[40] = {0};
  uint32_t now = 0, drop_every = 0, data_seen = 0;
  boot_cfg c;
  memset(flash, 0xFF, sizeof(flash));
  memset(flash, 0x11, 1000);  // an old app
  mark_valid = true;
  while (fgets(line, sizeof(line), stdin)) {
    if (line[0] == 'n') {
      unsigned node = 0, product = 0;
      if (sscanf(line, "n %x %x %39s", &node, &product, variant) == 3) {
        memset(&c, 0, sizeof(c));
        c.product = (uint16_t)product;
        c.variant = variant;
        c.type = 9;
        c.name = "pipe bootloader";
        c.uid = 0x12345678UL;
        c.slot = 1;
        c.tx = tx;
        c.tx_free = tx_free;
        c.page_write = page_write;
        c.mark = mark;
        boot_begin((uint8_t)node, &c);
      }
    } else if (line[0] == 'f') {
      unsigned id = 0;
      char hex[40] = {0};
      if (sscanf(line, "f %x %39s", &id, hex) >= 1) {
        elc_frame f;
        size_t i, n = strlen(hex) / 2;
        f.id = (uint16_t)id;
        f.len = (uint8_t)(n > 8 ? 8 : n);
        for (i = 0; i < f.len; i++) {
          char b[3] = {hex[2 * i], hex[2 * i + 1], 0};
          f.data[i] = (uint8_t)strtoul(b, NULL, 16);
        }
        if (!((f.id & ~0x1Fu) == ELC_CH_BULK_DATA && drop_every && (++data_seen % drop_every) == 0)) boot_feed(&f, now);
      }
    } else if (line[0] == 't') {
      now = (uint32_t)strtoul(line + 2, NULL, 10);
      boot_poll(now);
      (void)boot_restart_due(now);
      printf(".\n");
    } else if (!strncmp(line, "drop", 4)) {
      drop_every = (uint32_t)strtoul(line + 5, NULL, 10);
    } else if (line[0] == 'q') {
      const boot_phase ph = boot_get_phase();
      const int code = ph == BOOT_DONE ? 3 : ph == BOOT_FAILED ? 4 : ph == BOOT_RECEIVING ? 1 : 0;
      uint32_t crc = mark_valid ? crc_all(flash, mark_size) : 0;
      if (mark_valid && crc != mark_crc) crc ^= 1;  // the marker lies: make it show
      printf("r %d %lu %08lx\n", code, (unsigned long)(mark_valid ? mark_size : 0), (unsigned long)crc);
      fprintf(stderr, "boot_pipe: %u pages written\n", pages_written);
      fflush(stdout);
      return 0;
    }
    fflush(stdout);
  }
  return 0;
}
