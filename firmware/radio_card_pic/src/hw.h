#ifndef HW_H
#define HW_H

// The radio card's pins (RadioCard2/README.md); the common part (clock, timer, slot ID, EEPROM, CAN) is
// pic_common/pic_hw.h.
//   RA1  ANA1   slot ID
//   RA2  out    tuner RST (100k pull-down: held in reset until the firmware lets go)
//   RA4  out    RET buffer OE, active low (10k pull-up: off until the firmware drives it)
//   RB0  in     tuner GPO2 / INT (active low)
//   RC1  LED    TUNED, high = on
//   RC2  LED    STEREO / RDS, high = on
//   RC3  SCL, RC4 SDA   the tuner's I2C (bit-banged, open drain; the Si4737 breakout has the 10k pull-ups)
//   RB2  CANTX, RB3 CANRX   the MCP2562
//   RB4 / RB5   U2 on J4: not used by this firmware (left as inputs)
#include "pic_hw.h"
#include "si47xx.h"

/** pic_base_init, then the card's pins: tuner in reset, RET off, LEDs off, I2C released. */
void hw_init(void);
void hw_led_tuned(bool on);
void hw_led_stereo(bool on);
void hw_ret_enable(bool on);
/** The settings in EEPROM at 0. */
void hw_settings_load(uint8_t *b, uint8_t n);
void hw_settings_save(const uint8_t *b, uint8_t n);

#endif
