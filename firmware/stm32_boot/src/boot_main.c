// The sensor card's CAN bootloader (STM32G0B1KBU6): the chip side of ../pic_boot/src/boot_core.c. Layout and the
// handover from the app: stm32_boot.h. Docs: ../README.md.
//
// Registers only (CMSIS headers, no HAL, no interrupts), so it stays small and owes nothing to the app's framework:
//   clock   the 8 MHz oscillator on PC14 (HSE bypass) as SYSCLK when it runs, else the 16 MHz HSI; no PLL
//   time    TIM2 counts milliseconds, free running (a flash erase stalls the CPU ~22 ms: no tick is lost)
//   CAN     FDCAN1 on PA11/PA12, 500 kbit/s, 16 quanta at 75 % (the app's timing); polled RX FIFO 0 and TX FIFO
//   flash   2 KB page erase when a page's first block comes, double-word programming, read back
//   IWDG    4 s, fed by the loop
// It starts the app at once when the "app valid" record is there and no request is, before touching anything.
#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#include "boot_core.h"
#include "stm32_boot.h"
#include "stm32g0xx.h"

#ifndef BOOT_PRODUCT
#error "the Makefile sets BOOT_PRODUCT, BOOT_VARIANT, BOOT_TYPE and BOOT_NAME"
#endif

#define NODE 0x04u            // the sensor card is node 0x04 in any slot (sensor_card_stm32/src/card_state.h)
#define IDLE_BACK_MS 10000u   // no update for this long with a valid app: restart into it
#define PAGE 2048u
#define BOOT_PAGES 8u         // pages 0-7 are the bootloader's: never erased from here
#define FLASH_ERRS (FLASH_SR_OPERR | FLASH_SR_PROGERR | FLASH_SR_WRPERR | FLASH_SR_PGAERR | FLASH_SR_SIZERR | \
                    FLASH_SR_PGSERR | FLASH_SR_MISERR | FLASH_SR_FASTERR)

// FDCAN1 message RAM (the G0's fixed layout, as the HAL has it): RX FIFO 0 at 0x0B0, TX FIFO at 0x278, 72-byte elements
#define CAN_RAM_WORDS (0x350u / 4u)
#define CAN_RF0 (SRAMCAN_BASE + 0x0B0u)
#define CAN_TXB (SRAMCAN_BASE + 0x278u)
#define CAN_ELEM 72u

extern uint32_t _sidata, _sdata, _edata, _sbss, _ebss, _estack;
int main(void);

// ---------------------------------------------------------------- start-up

void Reset_Handler(void) {
  uint32_t *s = &_sidata, *d = &_sdata;
  while (d < &_edata) *d++ = *s++;
  for (d = &_sbss; d < &_ebss;) *d++ = 0;
  main();
  NVIC_SystemReset();
}

static void Fault_Handler(void) { NVIC_SystemReset(); }

__attribute__((section(".isr_vector"), used)) static void (*const s_vectors[16])(void) = {
    (void (*)(void))(&_estack), Reset_Handler, Fault_Handler, Fault_Handler,  // SP, reset, NMI, hard fault
};

// ---------------------------------------------------------------- the app

/** The record says the image is whole, or the record page was never written (the app went in over SWD alone,
 *  `pio run -t upload`) and the app's vectors look right. An update in progress leaves zeros there: not valid. */
static bool app_valid(void) {
  const volatile uint32_t *m = (const volatile uint32_t *)STM32_BOOT_MARK_ADDR;
  const uint32_t sp = *(const volatile uint32_t *)STM32_BOOT_APP_BASE;
  const uint32_t pc = *(const volatile uint32_t *)(STM32_BOOT_APP_BASE + 4u);
  const bool record = m[0] == STM32_BOOT_MAGIC && m[3] == ~STM32_BOOT_MAGIC && m[1] && m[1] <= STM32_BOOT_CAPACITY;
  const bool blank = (m[0] & m[1] & m[2] & m[3]) == 0xFFFFFFFFUL;
  if (!record && !blank) return false;
  return sp > 0x20000000UL && sp <= 0x20024000UL && pc >= STM32_BOOT_APP_BASE && pc < STM32_BOOT_MARK_ADDR;
}

static void run_app(void) {
  const uint32_t sp = *(const volatile uint32_t *)STM32_BOOT_APP_BASE;
  const uint32_t pc = *(const volatile uint32_t *)(STM32_BOOT_APP_BASE + 4u);
  SCB->VTOR = STM32_BOOT_APP_BASE;  // the app's SystemInit sets it again (VECT_TAB_OFFSET)
  __set_MSP(sp);
  ((void (*)(void))pc)();
  for (;;) {
  }
}

// ---------------------------------------------------------------- time, watchdog, LED

static uint32_t millis(void) { return TIM2->CNT; }
static void feed(void) { IWDG->KR = 0xAAAAu; }

static void timer_begin(uint32_t hz) {
  RCC->APBENR1 |= RCC_APBENR1_TIM2EN;
  TIM2->PSC = hz / 1000u - 1u;
  TIM2->ARR = 0xFFFFFFFFUL;
  TIM2->EGR = TIM_EGR_UG;  // load the prescaler
  TIM2->CNT = 0;
  TIM2->CR1 = TIM_CR1_CEN;
}

static void watchdog_begin(void) {
  uint32_t n;
  IWDG->KR = 0xCCCCu;  // start (the LSI comes up with it)
  IWDG->KR = 0x5555u;  // unlock PR / RLR
  IWDG->PR = 4u;       // 32 kHz / 64
  IWDG->RLR = 2000u;   // 4 s
  for (n = 0; n < 200000u && IWDG->SR; n++) {
  }
  feed();
}

static void led(bool on) { GPIOB->BSRR = on ? (1u << 5) : (1u << (5 + 16)); }

// ---------------------------------------------------------------- clock

/** SYSCLK from the 8 MHz oscillator if it runs, else the HSI. Returns the clock in Hz. */
static uint32_t clock_begin(void) {
  uint32_t n;
  RCC->CR |= RCC_CR_HSEBYP;
  RCC->CR |= RCC_CR_HSEON;
  for (n = 0; n < 100000u && !(RCC->CR & RCC_CR_HSERDY); n++) {
  }
  if (RCC->CR & RCC_CR_HSERDY) {
    RCC->CFGR = (RCC->CFGR & ~RCC_CFGR_SW) | RCC_CFGR_SW_0;  // HSE
    for (n = 0; n < 100000u && (RCC->CFGR & RCC_CFGR_SWS) != RCC_CFGR_SWS_0; n++) {
    }
    if ((RCC->CFGR & RCC_CFGR_SWS) == RCC_CFGR_SWS_0) return 8000000UL;
    RCC->CFGR &= ~RCC_CFGR_SW;
  }
  RCC->CR &= ~RCC_CR_HSEON;
  return 16000000UL;  // HSISYS, HSIDIV 1 (the reset state)
}

// ---------------------------------------------------------------- CAN

static bool can_begin(uint32_t hz) {
  uint32_t n, brp;
  volatile uint32_t *ram = (volatile uint32_t *)SRAMCAN_BASE;
  RCC->CCIPR2 &= ~RCC_CCIPR2_FDCANSEL;  // kernel clock = PCLK = SYSCLK
  RCC->APBENR1 |= RCC_APBENR1_FDCANEN;
  // PA11 = FDCAN1_RX, PA12 = FDCAN1_TX: AF3
  GPIOA->AFR[1] = (GPIOA->AFR[1] & ~(0xFFu << 12)) | (3u << 12) | (3u << 16);
  GPIOA->OSPEEDR |= (2u << 22) | (2u << 24);
  GPIOA->MODER = (GPIOA->MODER & ~((3u << 22) | (3u << 24))) | (2u << 22) | (2u << 24);

  FDCAN1->CCCR |= FDCAN_CCCR_INIT;
  for (n = 0; n < 100000u && !(FDCAN1->CCCR & FDCAN_CCCR_INIT); n++) {
  }
  if (!(FDCAN1->CCCR & FDCAN_CCCR_INIT)) return false;
  FDCAN1->CCCR |= FDCAN_CCCR_CCE;
  for (n = 0; n < CAN_RAM_WORDS; n++) ram[n] = 0;
  // classic CAN, automatic retransmission, protocol exception off (as the app's HAL setup)
  FDCAN1->CCCR = (FDCAN1->CCCR & ~(FDCAN_CCCR_FDOE | FDCAN_CCCR_BRSE | FDCAN_CCCR_DAR | FDCAN_CCCR_TEST |
                                   FDCAN_CCCR_MON | FDCAN_CCCR_ASM)) |
                 FDCAN_CCCR_PXHD;
  brp = hz / (16u * 1000u * ELC_CAN_BITRATE_KBPS);  // 16 quanta: sync 1 + seg1 11 + seg2 4, SJW 2
  FDCAN1->NBTP = ((2u - 1u) << FDCAN_NBTP_NSJW_Pos) | ((brp - 1u) << FDCAN_NBTP_NBRP_Pos) |
                 ((11u - 1u) << FDCAN_NBTP_NTSEG1_Pos) | ((4u - 1u) << FDCAN_NBTP_NTSEG2_Pos);
  // no filters: every 11-bit data frame into FIFO 0; extended and remote frames rejected
  FDCAN1->RXGFC = (2u << FDCAN_RXGFC_ANFE_Pos) | FDCAN_RXGFC_RRFS | FDCAN_RXGFC_RRFE;
  FDCAN1->TXBC = 0;  // TX FIFO: frames leave in the order queued
  FDCAN1->CCCR &= ~FDCAN_CCCR_INIT;
  for (n = 0; n < 1000000u && (FDCAN1->CCCR & FDCAN_CCCR_INIT); n++) {
  }
  return !(FDCAN1->CCCR & FDCAN_CCCR_INIT);
}

static bool can_receive(elc_frame *f) {
  uint32_t gi, w0, w1, d0, d1;
  const volatile uint32_t *e;
  while (FDCAN1->RXF0S & FDCAN_RXF0S_F0FL) {
    gi = (FDCAN1->RXF0S & FDCAN_RXF0S_F0GI) >> FDCAN_RXF0S_F0GI_Pos;
    e = (const volatile uint32_t *)(CAN_RF0 + gi * CAN_ELEM);
    w0 = e[0];
    w1 = e[1];
    d0 = e[2];
    d1 = e[3];
    FDCAN1->RXF0A = gi;
    if (w0 & ((1UL << 30) | (1UL << 29))) continue;  // extended or remote
    f->id = (uint16_t)((w0 >> 18) & 0x7FFu);
    f->len = (uint8_t)((w1 >> 16) & 0xFu);
    if (f->len > 8) f->len = 8;
    memcpy(f->data, &d0, 4);
    memcpy(f->data + 4, &d1, 4);
    return true;
  }
  return false;
}

static uint8_t can_free(void) { return (uint8_t)(FDCAN1->TXFQS & FDCAN_TXFQS_TFFL); }

static bool can_send(const elc_frame *f) {
  uint32_t pi, d[2] = {0, 0};
  volatile uint32_t *e;
  if (FDCAN1->CCCR & FDCAN_CCCR_INIT) return false;
  if (FDCAN1->TXFQS & FDCAN_TXFQS_TFQF) return false;
  pi = (FDCAN1->TXFQS & FDCAN_TXFQS_TFQPI) >> FDCAN_TXFQS_TFQPI_Pos;
  e = (volatile uint32_t *)(CAN_TXB + pi * CAN_ELEM);
  memcpy(d, f->data, f->len > 8 ? 8 : f->len);
  e[0] = (uint32_t)(f->id & 0x7FFu) << 18;
  e[1] = (uint32_t)(f->len > 8 ? 8 : f->len) << 16;
  e[2] = d[0];
  e[3] = d[1];
  FDCAN1->TXBAR = 1UL << pi;
  return true;
}

/** Bus-off sets INIT: start again (the controller waits out 128 x 11 recessive bits by itself). */
static void can_service(void) {
  if ((FDCAN1->CCCR & FDCAN_CCCR_INIT) && (FDCAN1->PSR & FDCAN_PSR_BO)) FDCAN1->CCCR &= ~FDCAN_CCCR_INIT;
}

static bool tx(const elc_frame *f) { return can_send(f); }

// ---------------------------------------------------------------- flash

static void flash_wait(void) {
  while (FLASH->SR & (FLASH_SR_BSY1 | FLASH_SR_CFGBSY)) {
  }
}

static void flash_unlock(void) {
  flash_wait();
  if (FLASH->CR & FLASH_CR_LOCK) {
    FLASH->KEYR = 0x45670123UL;
    FLASH->KEYR = 0xCDEF89ABUL;
  }
}

static bool dual_bank(void) {
  // as the HAL's FLASH_BANK_NB: one bank unless the part's sales type and the DUAL_BANK option say two
  const uint32_t sales = (*(const volatile uint32_t *)PACKAGE_BASE) & (3UL << 24);
  return !(sales == 0 || (sales == (1UL << 24) && !(FLASH->OPTR & FLASH_OPTR_DUAL_BANK)));
}

static bool flash_erase(uint32_t addr) {
  const uint32_t page = (addr - FLASH_BASE) / PAGE;
  uint32_t cr;
  if (page < BOOT_PAGES || addr >= FLASH_BASE + 0x20000UL) return false;
  flash_unlock();
  FLASH->SR = FLASH_ERRS | FLASH_SR_EOP;
  cr = FLASH->CR & ~(FLASH_CR_PNB | FLASH_CR_BKER | FLASH_CR_PER | FLASH_CR_PG);
  if (dual_bank() && page >= 32u) cr |= FLASH_CR_BKER;  // a 128 KB part with two banks: 64 KB each
  FLASH->CR = cr | FLASH_CR_PER | (page << FLASH_CR_PNB_Pos) | FLASH_CR_STRT;
  flash_wait();
  FLASH->CR &= ~FLASH_CR_PER;
  feed();
  return !(FLASH->SR & FLASH_ERRS);
}

static bool flash_dword(uint32_t addr, uint32_t w0, uint32_t w1) {
  bool ok;
  if (w0 == 0xFFFFFFFFUL && w1 == 0xFFFFFFFFUL) return true;  // erased already
  flash_wait();
  FLASH->SR = FLASH_ERRS | FLASH_SR_EOP;
  FLASH->CR |= FLASH_CR_PG;
  *(volatile uint32_t *)addr = w0;
  __ISB();
  *(volatile uint32_t *)(addr + 4u) = w1;
  flash_wait();
  ok = !(FLASH->SR & FLASH_ERRS);
  FLASH->CR &= ~FLASH_CR_PG;
  return ok;
}

static bool page_write(uint32_t addr, const uint8_t *p) {
  uint32_t i, w[2];
  if (addr < STM32_BOOT_APP_BASE || addr + BOOT_BLOCK > STM32_BOOT_MARK_ADDR || (addr % BOOT_BLOCK)) return false;
  if (addr % PAGE == 0 && !flash_erase(addr)) return false;
  flash_unlock();
  for (i = 0; i < BOOT_BLOCK; i += 8u) {
    memcpy(w, p + i, 8);
    if (!flash_dword(addr + i, w[0], w[1])) return false;
  }
  FLASH->CR |= FLASH_CR_LOCK;
  return memcmp((const void *)addr, p, BOOT_BLOCK) == 0;
}

/** Cleared = zeros (an update is under way: the app is not whole, whatever its vectors look like). */
static void mark(bool valid, uint32_t size, uint32_t crc) {
  flash_erase(STM32_BOOT_MARK_ADDR);
  flash_unlock();
  if (valid) {
    flash_dword(STM32_BOOT_MARK_ADDR, STM32_BOOT_MAGIC, size);
    flash_dword(STM32_BOOT_MARK_ADDR + 8u, crc, ~STM32_BOOT_MAGIC);
  } else {
    flash_dword(STM32_BOOT_MARK_ADDR, 0, 0);
  }
  FLASH->CR |= FLASH_CR_LOCK;
}

// ---------------------------------------------------------------- main

static uint32_t uid(void) {  // as the app's sys_unique_id()
  const uint32_t w0 = *(const volatile uint32_t *)UID_BASE, w1 = *(const volatile uint32_t *)(UID_BASE + 4u),
                 w2 = *(const volatile uint32_t *)(UID_BASE + 8u);
  uint32_t x = w0 ^ (w1 * 0x9E3779B1u) ^ ((w2 << 7) | (w2 >> 25));
  x ^= x >> 16;
  x *= 0x85EBCA6Bu;
  x ^= x >> 13;
  return x ? x : 0xA5C3F00Du;
}

int main(void) {
  volatile uint32_t *req = (volatile uint32_t *)STM32_BOOT_REQ_ADDR;
  const bool request = req[0] == STM32_BOOT_REQUEST && req[1] == ~STM32_BOOT_REQUEST;
  const bool valid = app_valid();
  uint32_t hz, now, last_hb = 0, idle_since = 0, last_led = 0;
  uint8_t budget;
  bool led_on = false;
  elc_frame f;
  boot_cfg c;

  req[0] = 0;
  req[1] = 0;
  if (valid && !request) run_app();

  RCC->IOPENR |= RCC_IOPENR_GPIOAEN | RCC_IOPENR_GPIOBEN;
  GPIOA->BSRR = 1u << 15;  // PA15 holds the main board's rail (WAKE), as the app does from its first line
  GPIOA->MODER = (GPIOA->MODER & ~(3u << 30)) | (1u << 30);
  GPIOB->MODER = (GPIOB->MODER & ~(3u << 10)) | (1u << 10);  // PB5: the LED
  led(true);
  watchdog_begin();
  hz = clock_begin();
  timer_begin(hz);
  if (!can_begin(hz)) {
    if (valid) NVIC_SystemReset();  // no request now: the app
    for (now = millis(); millis() - now < 1000u;) feed();
    NVIC_SystemReset();
  }

  memset(&c, 0, sizeof(c));
  c.product = BOOT_PRODUCT;
  c.variant = BOOT_VARIANT;
  c.type = BOOT_TYPE;
  c.name = BOOT_NAME;
  c.uid = uid();
  c.slot = 0;
  c.tx = tx;
  c.tx_free = can_free;
  c.page_write = page_write;
  c.mark = mark;
  boot_begin(NODE, &c);

  for (;;) {
    feed();
    can_service();
    now = millis();
    for (budget = 16; budget && can_receive(&f); budget--) boot_feed(&f, now);
    boot_poll(now);
    if (!last_hb || now - last_hb >= 1000u) {
      last_hb = now ? now : 1;
      elc_heartbeat(NODE, BOOT_TYPE, 0, now / 1000u, &f);
      can_send(&f);
    }
    if (now - last_led >= (boot_busy() ? 60u : 500u)) {  // slow blink waiting, fast while an image comes in
      last_led = now;
      led_on = !led_on;
      led(led_on);
    }
    if (boot_restart_due(now)) NVIC_SystemReset();
    if (boot_busy()) idle_since = now;
    if (valid && !boot_busy() && now - idle_since >= IDLE_BACK_MS) NVIC_SystemReset();
  }
}
