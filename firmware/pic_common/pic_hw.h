#ifndef PIC_HW_H
#define PIC_HW_H

// What every PIC18F26Q83 slot card has (GPSCard2, RadioCard2): the 16 MHz crystal x4 PLL, Timer0 milliseconds, the
// watchdog, the unique ID, the slot ID on RA1, the EEPROM, and CAN on RB2 / RB3 (hw_can.c). pic_base.c holds the
// configuration bits and the one interrupt vector, which calls the card's card_isr().
#include <stdbool.h>
#include <stdint.h>

#include "elc_can.h"

/** Clock, Timer0, ADC on RA1, every pin analog until the card claims it, interrupts on. Call first. */
void pic_base_init(void);
/** The card's part of the interrupt (UART receive and so on), called from the vector after the timer. */
void card_isr(void);

/** Milliseconds since start (Timer0, 1 ms interrupt). */
uint32_t hw_millis(void);
void hw_wdt_clear(void);
void hw_restart(void);
/** True when the 16 MHz crystal runs the PLL (false: the fail-safe monitor fell back to the internal oscillator). */
bool hw_clock_ok(void);
/** 32 bits from the chip's unique ID (for ANNOUNCE). */
uint32_t hw_uid(void);
/** The slot ID pin in mV (8 samples, VDD = 3.3 V reference). */
uint16_t hw_slot_mv(void);

/** EEPROM (1024 bytes). A write waits for each byte (about 4 ms each, the watchdog is cleared meanwhile). */
uint8_t hw_ee_read(uint16_t addr);
void hw_ee_write(uint16_t addr, uint8_t v);

/** CAN 2.0 at 500 kbit/s (hw_can.c). False if the module did not start. */
bool hw_can_begin(void);
bool hw_can_send(const elc_frame *f);
/** Frames the transmit queue still takes. */
uint8_t hw_can_free(void);
bool hw_can_receive(elc_frame *f);

#endif
