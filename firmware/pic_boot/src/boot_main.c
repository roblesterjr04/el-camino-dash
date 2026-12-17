// The CAN bootloader of the PIC18F26Q83 slot cards (GPSCard2, RadioCard2): 0x0000-0x3FFF (16 KB), no interrupts.
//
// At reset: if the EEPROM marker says a whole app is in flash and the app did not ask for an update, it jumps to the
// app at 0x4000 straight away (nothing initialised: the app starts as from a reset). Otherwise it joins the bus as
// the card's own node (the slot it sits in), says ANNOUNCE with firmware version 0 and sends its heartbeat, and
// takes a firmware WRITE (boot_core.c). After a good update, or 10 s with nothing to do while the old app is still
// whole, it restarts into the app. With no whole app it waits for an update for as long as it takes.
//
// The chip side is the app's (pic_base.c, hw_can.c), minus the interrupt: Timer0 runs free and is read for the time.
// Flash: one page (128 words, 256 bytes) is erased, written a word at a time and read back. Word writes, not the
// page write from the NVM buffer RAM: in the MPLAB simulator (make sim-test) the page write did not give back what was
// put in the buffer, while erase + word writes did, every time; ~128 x 75 us more per page is nothing here.
#include <xc.h>
#include <string.h>

#include "boot_core.h"
#include "pic_hw.h"
#include "pic_config.h"

#ifndef BOOT_PRODUCT
#error "build with the Makefile: BOOT_PRODUCT, BOOT_VARIANT, BOOT_TYPE and BOOT_NAME come from CARD="
#endif

#define IDLE_BACK_MS 10000u  // the old app is whole and nobody updates it: back to it

// The app's interrupt vectors (MVECEN = OFF: the legacy high / low vectors), moved up with it.
asm("PSECT bootvec,class=CODE,abs,delta=1");
asm("ORG 0x8");
asm("goto 0x4008");
asm("ORG 0x18");
asm("goto 0x4018");

#ifdef BOOT_SIM_NVM_TEST
void sim_pass(void);
void sim_fail(void);
void sim_fail_erase(void);
void sim_fail_write(void);
void sim_fail_verify(void);
#define SIM_FAIL(f) f()
#else
#define SIM_FAIL(f)
#endif

// ---- NVM

static void nvm_addr(uint32_t addr) {
  NVMADRU = (uint8_t)(addr >> 16);
  NVMADRH = (uint8_t)(addr >> 8);
  NVMADRL = (uint8_t)addr;
}

static uint16_t nvm_read(uint32_t addr) {
  nvm_addr(addr);
  NVMCON1bits.CMD = 0;
  NVMCON0bits.GO = 1;
  while (NVMCON0bits.GO) {
  }
  return (uint16_t)(NVMDATL | ((uint16_t)NVMDATH << 8));
}

static void nvm_go(uint8_t cmd) {
  NVMCON1bits.CMD = cmd;
  NVMLOCK = 0x55;  // the unlock sequence, nothing in between (no interrupts are on)
  NVMLOCK = 0xAA;
  NVMCON0bits.GO = 1;
  while (NVMCON0bits.GO) {
  }
  NVMCON1bits.CMD = 0;
}

#define EE_BASE 0x380000UL
uint8_t hw_ee_read(uint16_t addr) { return (uint8_t)nvm_read(EE_BASE + (addr & 0x3FF)); }

void hw_ee_write(uint16_t addr, uint8_t v) {
  if (hw_ee_read(addr) == v) return;
  nvm_addr(EE_BASE + (addr & 0x3FF));
  NVMDATL = v;
  nvm_go(3);  // write byte
}

static bool page_write(uint32_t addr, const uint8_t *p) {
  uint16_t i, w;
  if (addr < PIC_BOOT_APP_BASE || (addr & (PIC_BOOT_PAGE - 1u)) || addr >= PIC_BOOT_FLASH_END) return false;
  asm("CLRWDT");
  nvm_addr(addr);
  nvm_go(6);  // page erase
  if (NVMCON1bits.WRERR) {
    NVMCON1bits.WRERR = 0;
    SIM_FAIL(sim_fail_erase);
    return false;
  }
  for (i = 0; i < PIC_BOOT_PAGE; i += 2) {
    if (p[i] == 0xFF && p[i + 1] == 0xFF) continue;  // erased already
    nvm_addr(addr + i);
    NVMDATL = p[i];
    NVMDATH = p[i + 1];
    nvm_go(3);  // word write
    if (NVMCON1bits.WRERR) {
      NVMCON1bits.WRERR = 0;
      SIM_FAIL(sim_fail_write);
      return false;
    }
  }
  for (i = 0; i < PIC_BOOT_PAGE; i += 2) {
    w = nvm_read(addr + i);
    if ((uint8_t)w != p[i] || (uint8_t)(w >> 8) != p[i + 1]) {
      SIM_FAIL(sim_fail_verify);
      return false;
    }
  }
  return true;
}

static bool g_app_valid;

static void mark(bool valid, uint32_t size, uint32_t crc) {
  uint8_t i;
  if (!valid) {
    hw_ee_write(PIC_BOOT_EE_MARK, 0xFF);
    hw_ee_write(PIC_BOOT_EE_MARK + 1u, 0xFF);
    g_app_valid = false;
    return;
  }
  for (i = 0; i < 4; i++) {
    hw_ee_write(PIC_BOOT_EE_SIZE + i, (uint8_t)(size >> (8u * i)));
    hw_ee_write(PIC_BOOT_EE_CRC + i, (uint8_t)(crc >> (8u * i)));
  }
  hw_ee_write(PIC_BOOT_EE_MARK, PIC_BOOT_MARK0);
  hw_ee_write(PIC_BOOT_EE_MARK + 1u, PIC_BOOT_MARK1);
  g_app_valid = true;
}

static bool app_valid(void) {
  return hw_ee_read(PIC_BOOT_EE_MARK) == PIC_BOOT_MARK0 && hw_ee_read(PIC_BOOT_EE_MARK + 1u) == PIC_BOOT_MARK1;
}

uint32_t hw_uid(void) {
  uint32_t h = 2166136261UL;  // as pic_base.c, so the ANNOUNCE uid is the app's
  uint8_t i;
  for (i = 0; i < 9; i++) {
    h ^= nvm_read(0x2C0000UL + 2u * i);
    h *= 16777619UL;
  }
  return h;
}

// ---- time: Timer0, 16 bits at 250 kHz, read (it wraps every 262 ms; a page write takes a few)

static uint16_t t_last;
static uint32_t t_ms, t_frac;

uint32_t hw_millis(void) {
  uint16_t t = TMR0L;
  t |= (uint16_t)TMR0H << 8;  // latched by the read of TMR0L
  t_frac += (uint16_t)(t - t_last);
  t_last = t;
  t_ms += t_frac / 250u;
  t_frac %= 250u;
  return t_ms;
}

void hw_wdt_clear(void) { asm("CLRWDT"); }
void hw_restart(void) { asm("RESET"); }

static void run_app(void) { asm("goto 0x4000"); }

// ---- start

static void clock_init(void) {
  uint16_t spin;
  OSCFRQ = 0x08;
  OSCCON1 = 0x20;  // EXTOSC with 4x PLL, as the app
  for (spin = 0; spin < 50000u; spin++)
    if (OSCCON3bits.ORDY) break;
}

uint16_t hw_slot_mv(void) {
  uint32_t sum = 0;
  uint8_t i;
  ADREF = 0x00;
  ADPCH = 0x01;  // RA1
  ADACQL = 5;
  ADACQH = 0;
  ANSELAbits.ANSELA1 = 1;
  TRISAbits.TRISA1 = 1;
  ADCON0 = 0x94;
  for (i = 0; i < 8; i++) {
    ADCON0bits.GO = 1;
    while (ADCON0bits.GO) {
    }
    sum += (uint16_t)(ADRESL | ((uint16_t)ADRESH << 8));
  }
  ADCON0 = 0;
  return (uint16_t)((sum * 3300u / 8u + 2047u) / 4095u);
}

static bool tx(const elc_frame *f) { return hw_can_send(f); }

#ifdef BOOT_SIM_NVM_TEST
void sim_pass(void) {
  for (;;) asm("CLRWDT");
}
void sim_fail(void) {
  for (;;) asm("CLRWDT");
}
void sim_fail_erase(void) {}
void sim_fail_write(void) {}
void sim_fail_verify(void) {}
#endif

void main(void) {
  uint32_t now, last_hb = 0, idle_since = 0;
  uint8_t slot, node, budget;
  elc_frame f;
  boot_cfg c;
  const bool request = hw_ee_read(PIC_BOOT_EE_REQUEST) == PIC_BOOT_REQUEST;

#ifdef BOOT_SIM_NVM_TEST
  {  // MPLAB simulator check of the NVM side (make sim-test): a page written and read back, the marker set
    static uint8_t pat[PIC_BOOT_PAGE];
    uint16_t i;
    for (i = 0; i < PIC_BOOT_PAGE; i++) pat[i] = (uint8_t)(i * 7u + 3u);
    mark(false, 0, 0);
    if (app_valid()) sim_fail();  // the EEPROM
    if (!page_write(PIC_BOOT_APP_BASE + 0x100u, pat)) sim_fail();
    for (i = 0; i < PIC_BOOT_PAGE; i++) pat[i] = (uint8_t)(255u - i);
    if (!page_write(PIC_BOOT_APP_BASE + 0x100u, pat)) sim_fail();  // the same page again
    mark(true, 256, 0x1234);
    if (!app_valid() || hw_ee_read(PIC_BOOT_EE_CRC) != 0x34) sim_fail();
    sim_pass();
  }
#endif
  g_app_valid = app_valid();
  if (g_app_valid && !request) run_app();

  WDTCON1 = 0x07;
  clock_init();
  T0CON1 = 0x46;  // FOSC/4, 1:64 = 250 kHz
  T0CON0 = 0x90;  // on, 16 bits
  if (request) hw_ee_write(PIC_BOOT_EE_REQUEST, 0xFF);

  slot = elc_slot_from_mv(hw_slot_mv());
  node = elc_node_for_slot(slot);
  if (!node || !hw_can_begin()) {
    if (g_app_valid) run_app();
    for (now = hw_millis(); hw_millis() - now < 1000u;) asm("CLRWDT");  // no bus: look again in a second
    hw_restart();
  }

  memset(&c, 0, sizeof(c));
  c.product = BOOT_PRODUCT;
  c.variant = BOOT_VARIANT;
  c.type = BOOT_TYPE;
  c.name = BOOT_NAME;
  c.uid = hw_uid();
  c.slot = slot;
  c.tx = tx;
  c.tx_free = hw_can_free;
  c.page_write = page_write;
  c.mark = mark;
  boot_begin(node, &c);

  for (;;) {
    asm("CLRWDT");
    now = hw_millis();
    for (budget = 16; budget && hw_can_receive(&f); budget--) boot_feed(&f, now);
    boot_poll(now);
    if (!last_hb || now - last_hb >= 1000u) {
      last_hb = now ? now : 1;
      elc_heartbeat(node, BOOT_TYPE, 0, now / 1000u, &f);
      hw_can_send(&f);
    }
    if (boot_restart_due(now)) hw_restart();
    if (boot_busy()) idle_since = now;
    if (g_app_valid && !boot_busy() && now - idle_since >= IDLE_BACK_MS) hw_restart();
  }
}
