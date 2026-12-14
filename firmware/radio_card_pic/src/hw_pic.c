// The radio card's own pins (the rest is pic_common/pic_base.c and hw_can.c): the tuner's reset, I2C and interrupt,
// the RET buffer, the LEDs, the settings in EEPROM.
#include <xc.h>

#include "hw.h"

#define _XTAL_FREQ 64000000UL
#ifndef SI_ADDR
#define SI_ADDR 0x11u  // JP1 1-2, SEN low (2-3, SEN high: build with EXTRA=-DSI_ADDR=0x63)
#endif

void card_isr(void) {}  // nothing of the card's own runs from the interrupt

// ---- I2C, bit-banged at about 100 kHz. Open drain: a line is driven low (TRIS = 0, LAT = 0) or let go (TRIS = 1)
// for the pull-up to take it high. The tuner may hold SCL low (clock stretching): waited for, up to 1 ms.

#define SCL_LOW() (TRISCbits.TRISC3 = 0)
#define SCL_LET() (TRISCbits.TRISC3 = 1)
#define SDA_LOW() (TRISCbits.TRISC4 = 0)
#define SDA_LET() (TRISCbits.TRISC4 = 1)
#define SCL_IN() (PORTCbits.RC3)
#define SDA_IN() (PORTCbits.RC4)

static bool scl_high(void) {
  uint16_t n;
  SCL_LET();
  for (n = 0; n < 1000u && !SCL_IN(); n++) __delay_us(1);
  __delay_us(5);
  return SCL_IN() != 0;
}

static bool i2c_start(void) {
  SDA_LET();
  if (!scl_high()) return false;
  if (!SDA_IN()) return false;  // something holds SDA: no start (i2c_recover clears it next time)
  SDA_LOW();
  __delay_us(5);
  SCL_LOW();
  __delay_us(5);
  return true;
}

static void i2c_stop(void) {
  SDA_LOW();
  __delay_us(5);
  (void)scl_high();
  SDA_LET();
  __delay_us(5);
}

/** Nine clocks with SDA let go, then a stop: frees a tuner stuck mid-byte. */
static void i2c_recover(void) {
  uint8_t i;
  SDA_LET();
  for (i = 0; i < 9 && !SDA_IN(); i++) {
    SCL_LOW();
    __delay_us(5);
    (void)scl_high();
  }
  i2c_stop();
}

/** One byte out; true when the tuner acknowledged it. */
static bool i2c_put(uint8_t b) {
  uint8_t i;
  bool ack;
  for (i = 0; i < 8; i++, b <<= 1) {
    if (b & 0x80u) SDA_LET();
    else SDA_LOW();
    __delay_us(2);
    if (!scl_high()) return false;
    SCL_LOW();
    __delay_us(3);
  }
  SDA_LET();
  __delay_us(2);
  if (!scl_high()) return false;
  ack = !SDA_IN();
  SCL_LOW();
  __delay_us(3);
  return ack;
}

static bool i2c_get(uint8_t *out, bool ack) {
  uint8_t i, b = 0;
  SDA_LET();
  for (i = 0; i < 8; i++) {
    __delay_us(2);
    if (!scl_high()) return false;
    b = (uint8_t)((unsigned)b << 1 | (SDA_IN() ? 1u : 0u));
    SCL_LOW();
    __delay_us(3);
  }
  if (ack) SDA_LOW();
  __delay_us(2);
  if (!scl_high()) return false;
  SCL_LOW();
  SDA_LET();
  __delay_us(3);
  *out = b;
  return true;
}

bool si_hw_write(const uint8_t *b, uint8_t n) {
  bool ok;
  uint8_t i;
  if (!i2c_start()) {
    i2c_recover();
    return false;
  }
  ok = i2c_put((uint8_t)(SI_ADDR << 1));
  for (i = 0; ok && i < n; i++) ok = i2c_put(b[i]);
  i2c_stop();
  return ok;
}

bool si_hw_read(uint8_t *b, uint8_t n) {
  bool ok;
  uint8_t i;
  if (!i2c_start()) {
    i2c_recover();
    return false;
  }
  ok = i2c_put((uint8_t)(SI_ADDR << 1 | 1u));
  for (i = 0; ok && i < n; i++) ok = i2c_get(&b[i], i + 1u < n);
  i2c_stop();
  return ok;
}

void si_hw_reset(bool hold) {
  if (!hold) {  // the bus mode is read at the rising edge: SCL / SDA high (let go), GPO2 low (its own pull-down)
    SCL_LET();
    SDA_LET();
  }
  LATAbits.LATA2 = hold ? 0 : 1;
}

bool si_hw_int(void) { return PORTBbits.RB0 == 0; }

void si_hw_delay_us(uint16_t us) {
  while (us--) __delay_us(1);
}

// ---- the rest

void hw_led_tuned(bool on) { LATCbits.LATC1 = on ? 1 : 0; }
void hw_led_stereo(bool on) { LATCbits.LATC2 = on ? 1 : 0; }
void hw_ret_enable(bool on) { LATAbits.LATA4 = on ? 0 : 1; }

void hw_settings_load(uint8_t *b, uint8_t n) {
  uint8_t i;
  for (i = 0; i < n; i++) b[i] = hw_ee_read(i);
}

void hw_settings_save(const uint8_t *b, uint8_t n) {
  uint8_t i;
  for (i = 0; i < n; i++) hw_ee_write(i, b[i]);  // unchanged bytes are skipped (pic_base.c)
}

void hw_init(void) {
  pic_base_init();
  // tuner reset: held
  ANSELAbits.ANSELA2 = 0;
  LATAbits.LATA2 = 0;
  TRISAbits.TRISA2 = 0;
  // RET OE: high = off (the pull-up already holds it there)
  ANSELAbits.ANSELA4 = 0;
  LATAbits.LATA4 = 1;
  TRISAbits.TRISA4 = 0;
  // GPO2 / INT: digital input
  ANSELBbits.ANSELB0 = 0;
  TRISBbits.TRISB0 = 1;
  // LEDs
  ANSELCbits.ANSELC1 = 0;
  ANSELCbits.ANSELC2 = 0;
  LATCbits.LATC1 = 0;
  LATCbits.LATC2 = 0;
  TRISCbits.TRISC1 = 0;
  TRISCbits.TRISC2 = 0;
  // I2C: digital, LAT 0, let go (the pull-ups hold both high)
  ANSELCbits.ANSELC3 = 0;
  ANSELCbits.ANSELC4 = 0;
  LATCbits.LATC3 = 0;
  LATCbits.LATC4 = 0;
  TRISCbits.TRISC3 = 1;
  TRISCbits.TRISC4 = 1;
}
