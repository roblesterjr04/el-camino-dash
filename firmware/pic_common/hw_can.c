// The PIC18F26Q83's CAN module (datasheet DS40002253 ch. 38): classic CAN 2.0B only (the Q83 has no FD), 500 kbit/s,
// RB2 = CANTX, RB3 = CANRX to the MCP2562.
//
// Message RAM: the module keeps its FIFOs in the system RAM at C1FIFOBA (see below). Layout (no TXQ, no TEF): FIFO1
// (transmit, 8 objects of 16 bytes) then FIFO2 (receive, 8 objects of 16 bytes, no timestamps) = 256 bytes.
// Transmit: frames go into a software ring (hw_can_free counts it) and are moved into FIFO1 while it has room, so a
// multi-frame transfer is accepted whole or not at all. A transmit FIFO, not the TXQ: the TXQ sends by priority and
// does not keep the order of frames with the same ID, and a multi-frame transfer must arrive in order (the receivers
// check the toggle bit). Seen on a radio card: the ANNOUNCE's 4th and 5th frames swapped, so no ESP32 ever took it. Unlimited attempts (RTXAT=0), as CAN intends: a frame is
// resent until a node ACKs it. A limit (3, before) dropped frames that lost arbitration on a busy bus, and the
// ANNOUNCE answering a QUERY (sent while every node answers) was the one most often lost. Alone on a bench bus the
// card just stays error-passive and retrying, which disturbs nothing.
//
// Checked on a GPS card with the Snap debugger (2026-12-11):
//  - CAN_RAM_ADDR: the module reads and writes its message objects only in the "system" RAM (0x2500-0x2DFF on the
//    26Q83; MCC uses the second bank of it, 0x3800, on the Q84). In ordinary data RAM (0x2000 before) it read the
//    transmit objects as zeros and wrote nothing back: every frame went out as ID 0x000 with no data. 0x2600 works
//    (loopback returns ID, DLC and data); 0x2500 does not.
//  - the receive object's DLC byte: 4 (as MCC's Q84 driver).
//  - CAN_CLOCK_FOSC: both clocks give 500 kbit/s (measured: 2.00 us per bit on CANRX).
#include <xc.h>
#include <string.h>

#include "pic_hw.h"

#ifndef CAN_CLOCK_FOSC
#define CAN_CLOCK_FOSC 1
#endif
#ifndef CAN_RAM_ADDR
#define CAN_RAM_ADDR 0x2600  /* system RAM: see above */
#endif
#ifndef CAN_RX_DLC_BYTE
#define CAN_RX_DLC_BYTE 4
#endif

#define TX_DEPTH 8
#define RX_DEPTH 8
#define OBJ_SIZE 16
static volatile uint8_t can_ram[(TX_DEPTH + RX_DEPTH) * OBJ_SIZE] __at(CAN_RAM_ADDR);

#ifndef CAN_TX_RING
#define CAN_TX_RING 32  /* frames; the radio card sends 32-frame UI items and builds with 48 */
#endif
#define RING CAN_TX_RING
static elc_frame ring[RING];
static uint8_t r_head, r_tail, r_count;
static bool running;

static bool set_mode(uint8_t mode) {
  uint16_t spin;
  C1CONTbits.REQOP = mode;
  for (spin = 0; spin < 60000u; spin++)
    if (C1CONUbits.OPMOD == mode) return true;
  return false;
}

static volatile uint8_t *ua(volatile uint8_t *lo, volatile uint8_t *hi) {
  return (volatile uint8_t *)(uint16_t)(*lo | ((uint16_t)*hi << 8));
}

bool hw_can_begin(void) {
  // pins: CANTX on RB2 (output), CANRX from RB3 (input), both digital
  ANSELBbits.ANSELB2 = 0;
  ANSELBbits.ANSELB3 = 0;
  LATBbits.LATB2 = 1;  // recessive until the module drives it
  TRISBbits.TRISB2 = 0;
  TRISBbits.TRISB3 = 1;
  RB2PPS = 0x46;     // CANTX
  CANRXPPS = 0x0B;   // RB3

  C1CONHbits.ON = 1;
  if (!set_mode(4)) return false;  // Configuration
#if CAN_CLOCK_FOSC
  C1CONLbits.CLKSEL0 = 0;  // 64 MHz: BRP 4, 32 TQ of 62.5 ns = 1 + 24 + 7, sample point 78 %
  C1NBTCFGT = 0x03;
  C1NBTCFGU = 0x17;
  C1NBTCFGH = 0x06;
  C1NBTCFGL = 0x06;
#else
  C1CONLbits.CLKSEL0 = 1;  // 16 MHz crystal: BRP 1, 32 TQ = 1 + 25 + 6, sample point 81 %
  C1NBTCFGT = 0x00;
  C1NBTCFGU = 0x18;
  C1NBTCFGH = 0x05;
  C1NBTCFGL = 0x05;
#endif
  C1CONUbits.TXQEN = 0;  // no TXQ: it does not keep the order (see above)
  C1CONUbits.STEF = 0;   // no transmit event FIFO
  C1CONUbits.RTXAT = 0;  // unlimited attempts (TXAT ignored)

  memset((void *)can_ram, 0, sizeof(can_ram));
  C1FIFOBA = (uint32_t)(uint16_t)can_ram;

  // FIFO1: transmit, 8 objects, 8-byte payload, unlimited attempts, priority 0
  C1FIFOCON1L = 0x80;  // TXEN
  C1FIFOCON1H = 0x00;
  C1FIFOCON1U = 0x60;  // TXAT = 11 (unlimited) as well
  C1FIFOCON1T = (uint8_t)(TX_DEPTH - 1);  // PLSIZE 000 = 8 bytes
  // FIFO2: receive, 8 objects, 8-byte payload, no timestamps
  C1FIFOCON2L = 0x00;
  C1FIFOCON2H = 0x00;
  C1FIFOCON2U = 0x00;
  C1FIFOCON2T = (uint8_t)(RX_DEPTH - 1);
  // filter 0: every standard frame into FIFO2 (extended ones are not ours)
  C1FLTCON0L = 0x00;
  C1FLTOBJ0L = C1FLTOBJ0H = C1FLTOBJ0U = C1FLTOBJ0T = 0;
  C1MASK0L = C1MASK0H = C1MASK0U = 0;
  C1MASK0T = 0x40;  // MIDE: match only the IDE bit of the filter (0 = standard)
  C1FLTCON0L = 0x82;  // enabled, to FIFO2

  r_head = r_tail = r_count = 0;
  running = set_mode(6);  // Normal CAN 2.0
  return running;
}

/** Ring -> FIFO1 while it has room. */
static void pump(void) {
  volatile uint8_t *o;
  const elc_frame *f;
  uint8_t i;
  uint16_t spin;
  // Safety net (with unlimited attempts it should not happen): a frame that used up its attempts clears TXREQ and
  // halts the FIFO; nothing would restart it once it is full. Flush it rather than stay silent for good.
  if (running && C1FIFOSTA1Lbits.TXATIF) {
    C1FIFOCON1Hbits.FRESET = 1;
    for (spin = 0; spin < 10000u && C1FIFOCON1Hbits.FRESET; spin++) {
    }
    C1FIFOSTA1Lbits.TXATIF = 0;
  }
  while (running && r_count && C1FIFOSTA1Lbits.TFNRFNIF) {  // not full
    f = &ring[r_tail];
    o = ua(&C1FIFOUA1L, &C1FIFOUA1H);
    o[0] = (uint8_t)f->id;
    o[1] = (uint8_t)((f->id >> 8) & 0x07);
    o[2] = 0;
    o[3] = 0;
    o[4] = (uint8_t)(f->len & 0x0F);  // IDE 0, RTR 0
    o[5] = o[6] = o[7] = 0;
    for (i = 0; i < 8; i++) o[8 + i] = f->data[i];
    C1FIFOCON1H |= 0x03;  // UINC | TXREQ
    r_tail = (uint8_t)((r_tail + 1) % RING);
    r_count--;
  }
}

bool hw_can_send(const elc_frame *f) {
  if (!running || r_count >= RING) return false;
  ring[r_head] = *f;
  if (ring[r_head].len > 8) ring[r_head].len = 8;
  r_head = (uint8_t)((r_head + 1) % RING);
  r_count++;
  pump();
  return true;
}

uint8_t hw_can_free(void) { return running ? (uint8_t)(RING - r_count) : 0; }

bool hw_can_receive(elc_frame *f) {
  volatile uint8_t *o;
  uint8_t i;
  pump();
  if (!running) return false;
  if (C1FIFOSTA2Lbits.RXOVIF) C1FIFOSTA2Lbits.RXOVIF = 0;  // frames were lost; carry on
  if (!C1FIFOSTA2Lbits.TFNRFNIF) return false;
  o = ua(&C1FIFOUA2L, &C1FIFOUA2H);
  f->id = (uint16_t)(o[0] | ((uint16_t)(o[1] & 0x07) << 8));
  f->len = o[CAN_RX_DLC_BYTE] & 0x0F;
  if (f->len > 8) f->len = 8;
  for (i = 0; i < 8; i++) f->data[i] = o[8 + i];
  i = o[CAN_RX_DLC_BYTE] & 0x10;  // IDE: an extended frame is not ours
  C1FIFOCON2H |= 0x01;            // UINC
  if (i) return false;
  return true;
}
