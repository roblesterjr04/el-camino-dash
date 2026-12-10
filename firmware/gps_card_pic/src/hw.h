#ifndef HW_H
#define HW_H

// The GPS card's pins (GPSCard2/README.md); the common part (clock, timer, slot ID, CAN) is pic_common/pic_hw.h.
//   RA1  ANA1   slot ID
//   RC2  LED    high = on
//   RC6  U1TX   to the puck (J2 pin 2), RC7 U1RX from the puck (J2 pin 3, weak pull-up)
//   RB2  CANTX, RB3 CANRX   the MCP2562
//   RB4 / RB5   U2 on J4: not used by this firmware (left as inputs)
#include "pic_hw.h"

/** pic_base_init, then the card's pins and UART1 at 9600. */
void hw_init(void);
void hw_led(bool on);
/** UART1 (the puck) at a new rate. */
void hw_puck_baud(uint32_t baud);
/** A byte from the puck, or -1. Received by interrupt into a ring. */
int16_t hw_puck_read(void);

#endif
