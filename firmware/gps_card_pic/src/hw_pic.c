// The GPS card's own pins (the rest is pic_common/pic_base.c and hw_can.c): UART1 to the puck, the LED.
#include <xc.h>

#include "hw.h"

#define PUCK_RING 256u  // a power of two: the index wraps by itself as uint8_t
static volatile uint8_t puck_ring[PUCK_RING];
static volatile uint8_t puck_head;
static uint8_t puck_tail;

void card_isr(void) {
  while (PIR4bits.U1RXIF) {  // stays set while the receive FIFO holds bytes
    const uint8_t b = U1RXB;
    if ((uint8_t)(puck_head + 1u) != puck_tail) puck_ring[puck_head++] = b;
  }
  if (U1ERRIRbits.RXFOIF) U1ERRIRbits.RXFOIF = 0;
}

void hw_led(bool on) { LATCbits.LATC2 = on ? 1 : 0; }

void hw_puck_baud(uint32_t baud) {
  const uint16_t brg = (uint16_t)((16000000UL + baud / 2u) / baud - 1u);  // BRGS = 1: FOSC / (4 (BRG + 1))
  U1CON1bits.ON = 0;
  U1BRGH = (uint8_t)(brg >> 8);
  U1BRGL = (uint8_t)brg;
  U1FIFObits.RXBE = 1;  // flush
  U1CON1bits.ON = 1;
  INTCON0bits.GIE = 0;
  puck_tail = puck_head;  // bytes at the old rate are noise
  INTCON0bits.GIE = 1;
}

int16_t hw_puck_read(void) {
  uint8_t b;
  if (puck_tail == puck_head) return -1;
  b = puck_ring[puck_tail];
  puck_tail++;
  return b;
}

void hw_init(void) {
  pic_base_init();
  ANSELCbits.ANSELC2 = 0;  // LED
  LATCbits.LATC2 = 0;
  TRISCbits.TRISC2 = 0;
  ANSELCbits.ANSELC6 = 0;  // U1TX
  ANSELCbits.ANSELC7 = 0;  // U1RX
  LATCbits.LATC6 = 1;
  TRISCbits.TRISC6 = 0;
  TRISCbits.TRISC7 = 1;
  WPUCbits.WPUC7 = 1;  // no puck: RX idles high, not floating
  RC6PPS = 0x20;       // U1TX
  U1RXPPS = 0x17;      // RC7
  // UART1: async 8N1, BRGS = 1
  U1CON0 = 0xB0;  // BRGS, TXEN, RXEN, mode 0000
  U1CON2 = 0x80;  // RUNOVF: keep in sync through an overflow
  hw_puck_baud(9600);
  PIE4bits.U1RXIE = 1;
}
