#ifndef BOOT_CORE_H
#define BOOT_CORE_H

// The CAN bootloader's logic, without the chip (host-tested: test/host, and tools/fw_update.py --test).
//
// It takes one firmware WRITE (docs/protocols/can_channels.md, BULK, the firmware profile) as the receiving side,
// a block of flash at a time: it grants the writer exactly the chunks that cover the next block (BOOT_BLOCK, 256 bytes), puts every
// chunk straight into the page buffer whatever order it comes in (a lost frame is asked for alone), and once the page
// is whole erases and writes it while the writer waits. The writer has nothing in flight while the CPU is stalled by
// the flash, so the 8-frame receive FIFO is enough.
// The 64-byte .elcfw header arrives with the first page and is checked (product, build, size, CRC) before anything is
// erased. The "app valid" marker is cleared before the first erase and written after the CRC matched.
#include <stdbool.h>
#include <stdint.h>

#include "elc_can.h"
#include "pic_boot.h"

// The chip's flash, as the core sees it: the image goes to BOOT_APP_BASE and up, BOOT_BLOCK bytes at a time, and
// may be at most BOOT_CAPACITY bytes. The PIC cards' values unless the build says otherwise (the STM32 sensor card:
// firmware/stm32_boot/Makefile).
#ifndef BOOT_APP_BASE
#define BOOT_APP_BASE PIC_BOOT_APP_BASE
#endif
#ifndef BOOT_BLOCK
#define BOOT_BLOCK PIC_BOOT_PAGE
#endif
#ifndef BOOT_CAPACITY
#define BOOT_CAPACITY PIC_BOOT_CAPACITY
#endif

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
  uint16_t product;
  const char *variant;  // the build, as in the .elcfw header ("radio-card")
  uint8_t type;         // heartbeat / ANNOUNCE type
  const char *name;     // ANNOUNCE name
  uint32_t uid;
  uint8_t slot;
  elc_tx_fn tx;
  elc_free_fn tx_free;
  /** Writes the BOOT_BLOCK bytes at addr (BOOT_APP_BASE and up, in order) and reads them back: erases first
   *  (the PIC: each 256-byte page; the STM32: each 2 KB page when its first block comes). */
  bool (*page_write)(uint32_t addr, const uint8_t *p);
  /** The "app valid" marker: cleared (valid false) or written with the image's size and CRC. */
  void (*mark)(bool valid, uint32_t size, uint32_t crc);
} boot_cfg;

typedef enum { BOOT_IDLE, BOOT_RECEIVING, BOOT_DONE, BOOT_FAILED } boot_phase;

/** Joins the bus as `node` (ANNOUNCE firmware version 0: the bootloader). */
void boot_begin(uint8_t node, const boot_cfg *cfg);
void boot_feed(const elc_frame *f, uint32_t now_ms);
void boot_poll(uint32_t now_ms);
boot_phase boot_get_phase(void);
/** True once, 1.5 s after the image went in: restart (into the new app). */
bool boot_restart_due(uint32_t now_ms);
/** Bytes of the image written so far. */
uint32_t boot_written(void);
/** True while a WRITE has been accepted and not finished (to keep the bootloader from handing back to the app). */
bool boot_busy(void);
/** True once any WRITE was accepted since boot_begin. */
bool boot_ever_accepted(void);

uint32_t boot_crc32(const uint8_t *p, uint16_t n, uint32_t crc);

#ifdef __cplusplus
}
#endif
#endif
