// The PIC18F26Q83 slot cards' common side: configuration bits, the clock, Timer0 milliseconds, the slot ID ADC, the
// watchdog, the unique ID, the EEPROM. Register facts from DS40002253 (see each card's README).
#include <xc.h>

#include "pic_hw.h"

// ---- configuration bits
// Boots on the internal 64 MHz oscillator (always works), then pic_base_init switches to the crystal x4 PLL; the
// fail-safe monitor falls back to the internal one if the crystal stops.
#pragma config FEXTOSC = HS, RSTOSC = HFINTOSC_64MHZ, CLKOUTEN = OFF, PR1WAY = ON, CSWEN = ON
#pragma config FCMEN = ON, FCMENP = ON, FCMENS = OFF
#pragma config MCLRE = EXTMCLR, PWRTS = PWRT_OFF, MVECEN = OFF, IVT1WAY = ON, LPBOREN = OFF, BOREN = SBORDIS
#pragma config BORV = VBOR_2P85, ZCD = OFF, PPS1WAY = OFF, STVREN = ON, LVP = ON, XINST = OFF
#pragma config WDTCPS = WDTCPS_31, WDTE = ON, WDTCWS = WDTCWS_7, WDTCCS = SC
#pragma config BBEN = OFF, SAFEN = OFF, WRTAPP = OFF, WRTB = OFF, WRTC = OFF, WRTD = OFF, WRTSAF = OFF
#pragma config CP = OFF
// Unprogrammed, JTAG is on and takes RB3 (CANRX, as TDO) and RB5: it must be off.
#pragma config JTAGEN = OFF
#pragma config BPEN = OFF, BOOTPOR = OFF

// ---- time

static volatile uint32_t g_ms;

// One vector (MVECEN = OFF): no IRQ names needed.
void __interrupt() isr(void) {
  if (PIR3bits.TMR0IF) {
    PIR3bits.TMR0IF = 0;
    g_ms++;
  }
  card_isr();
}

uint32_t hw_millis(void) {
  uint32_t t;
  INTCON0bits.GIE = 0;
  t = g_ms;
  INTCON0bits.GIE = 1;
  return t;
}

void hw_wdt_clear(void) { asm("CLRWDT"); }
void hw_restart(void) { asm("RESET"); }

bool hw_clock_ok(void) { return OSCCON2bits.COSC == 0b010; }  // EXTOSC with 4x PLL

// ---- NVM: the unique ID (device information area) and the EEPROM

static void nvm_addr(uint32_t addr) {
  NVMADRU = (uint8_t)(addr >> 16);
  NVMADRH = (uint8_t)(addr >> 8);
  NVMADRL = (uint8_t)addr;
}

static uint16_t nvm_read(uint32_t addr) {
  nvm_addr(addr);
  NVMCON1bits.CMD = 0;  // read (a word from program memory, a byte from EEPROM)
  NVMCON0bits.GO = 1;
  while (NVMCON0bits.GO) {
  }
  return (uint16_t)(NVMDATL | ((uint16_t)NVMDATH << 8));
}

uint32_t hw_uid(void) {
  // MUI0..MUI8 at 0x2C0000: mix them all so two parts differing only in later words still differ
  uint32_t h = 2166136261UL;
  uint8_t i;
  for (i = 0; i < 9; i++) {
    h ^= nvm_read(0x2C0000UL + 2u * i);
    h *= 16777619UL;
  }
  return h;
}

#define EE_BASE 0x380000UL

uint8_t hw_ee_read(uint16_t addr) { return (uint8_t)nvm_read(EE_BASE + (addr & 0x3FF)); }

void hw_ee_write(uint16_t addr, uint8_t v) {
  if (hw_ee_read(addr) == v) return;  // spare the cell
  nvm_addr(EE_BASE + (addr & 0x3FF));
  NVMDATL = v;
  NVMCON1bits.CMD = 3;  // write byte
  INTCON0bits.GIE = 0;
  NVMLOCK = 0x55;  // the unlock sequence, nothing in between
  NVMLOCK = 0xAA;
  NVMCON0bits.GO = 1;
  INTCON0bits.GIE = 1;
  while (NVMCON0bits.GO) asm("CLRWDT");
  NVMCON1bits.CMD = 0;
}

// ---- slot ID

uint16_t hw_slot_mv(void) {
  uint32_t sum = 0;
  uint8_t i;
  for (i = 0; i < 8; i++) {
    ADCON0bits.GO = 1;
    while (ADCON0bits.GO) {
    }
    sum += (uint16_t)(ADRESL | ((uint16_t)ADRESH << 8));
  }
  return (uint16_t)((sum * 3300u / 8u + 2047u) / 4095u);
}

// ---- start

static void clock_init(void) {
  uint16_t spin;
  OSCFRQ = 0x08;   // the internal oscillator at 64 MHz: the fail-safe fallback is known
  OSCCON1 = 0x20;  // NOSC = EXTOSC with 4x PLL, NDIV 1:1
  for (spin = 0; spin < 50000u; spin++)
    if (OSCCON3bits.ORDY) break;  // else: still on HFINTOSC 64 MHz, hw_clock_ok() says so
}

void pic_base_init(void) {
  PCON0 = 0x3F;  // reset causes back to "inactive" for the next start
  PCON1 = 0x07;
  WDTCON1 = 0x07;  // LFINTOSC, window 100 % (period from config: 2 s)
  clock_init();

  // every pin an analog input until the card claims it
  ANSELA = 0xFF;
  ANSELB = 0xFF;
  ANSELC = 0xFF;
  TRISA = 0xFF;
  TRISB = 0xFF;
  TRISC = 0xFF;

  // Timer0: FOSC/4 / 64 = 250 kHz, 8-bit match at 250 = 1 ms
  T0CON1 = 0x46;
  TMR0H = 249;
  TMR0L = 0;
  T0CON0 = 0x80;
  PIR3bits.TMR0IF = 0;
  PIE3bits.TMR0IE = 1;

  // ADC: ADCRC clock, right-justified, VDD reference, channel RA1 (the slot ID)
  ADREF = 0x00;
  ADPCH = 0x01;
  ADACQL = 5;
  ADACQH = 0;
  ADCON0 = 0x94;

  INTCON0bits.GIE = 1;
}
