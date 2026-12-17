// DigiDash GPS card, rev B (GPSCard2/: PIC18F26Q83, CAN node 0x14 + slot - 1).
//
// Reads NMEA from a GPS puck on UART1 (9600 / 38400 / 115200, found by itself) and sends position, motion, quality,
// time and status on 0x222-0x226 (docs/hardware/gps_card.md), the heartbeat 0x700 + node, and the channel protocol's
// ANNOUNCE (product 0x0005), four SENSOR values (speed, heading, altitude, satellites) so the center shows them, and a
// read-only menu page (gps_ui.c: status, satellites, latitude, longitude).
// The logic is in gps_out.c / nmea.c / elc_can.c (host-tested); this file is the wiring; hw_pic.c is the chip.
#include "elc_can.h"
#include "gps_out.h"
#include "gps_ui.h"
#include "hw.h"
#include "pic_boot.h"

#define FW_VERSION 2u
#define FW_VARIANT "gps-card"  // the build, as the CAN bootloader and the .elcfw know it

static uint8_t g_slot;
static uint32_t g_identify_until;

static bool tx(const elc_frame *f) { return hw_can_send(f); }

static void describe(uint8_t what) {
  gps_out_describe(what);
  gps_ui_describe(what);
}

static void net_cmd(uint8_t op, uint8_t arg) {
  if (op == ELC_NET_IDENTIFY) {
    g_identify_until = arg ? hw_millis() + (uint32_t)arg * 1000u : 0;
  } else if (op == ELC_NET_RESTART && arg == ELC_NET_RESTART_MAGIC) {
    hw_restart();
  }
}

/** Everything the card is sent; a firmware update for it hands over to the CAN bootloader (firmware/pic_boot). */
static void on_transfer(uint16_t base, uint8_t src, const uint8_t *p, uint8_t n, uint8_t total, uint32_t now) {
  if (pic_boot_is_update(base, p, n, ELC_PRODUCT_GPS, FW_VARIANT)) pic_boot_enter();
  gps_ui_transfer(base, src, p, n, total, now);
}

static void join(uint8_t slot) {
  elc_net_cfg c;
  c.type = ELC_TYPE_SENSOR;
  c.product = ELC_PRODUCT_GPS;
  c.fw = FW_VERSION;
  c.uid = hw_uid();
  c.produces = ELC_CH_BIT(ELC_CH_SENSOR);
  c.consumes = 0;
  c.listens = ELC_CH_BIT(ELC_CH_UI) | ELC_CH_BIT(ELC_CH_BULK);  // the menu page: VIEW, SET; an update
  c.on_transfer = on_transfer;
  c.slot = slot;
  c.name = "GPS card";
  c.tx = tx;
  c.tx_free = hw_can_free;
  c.describe = describe;
  c.net_cmd = net_cmd;
  if (!hw_can_begin()) return;  // stays off the bus; the LED still shows the puck
  elc_net_begin(elc_node_for_slot(slot), &c);
  elc_net_set_desc(GPS_UI_GENERATION, false);
  gps_out_set_slot(slot);
  g_slot = slot;
}

void main(void) {
  uint32_t now, last_hb = 0;
  elc_frame f;
  int16_t b;
  uint8_t budget;
  bool ident;

  hw_init();
  now = hw_millis();
  gps_out_init(FW_VERSION, tx, now);
  puck_init(hw_puck_baud, now);

  // The slot: the main board's resistor against our 10k. No valid slot (no main board): stay off the bus, as
  // accessory_ports.md asks.
  {
    const uint8_t slot = elc_slot_from_mv(hw_slot_mv());
    if (slot) join(slot);
  }

  for (;;) {
    hw_wdt_clear();
    now = hw_millis();

    for (budget = 16; budget && hw_can_receive(&f); budget--) {
      if (g_slot) elc_net_feed(&f, now);
    }
    for (budget = 255; budget && (b = hw_puck_read()) >= 0; budget--) puck_rx((uint8_t)b, now);
    puck_poll(now);

    if (g_slot) {
      elc_net_poll(now);
      gps_out_poll(now);
      gps_ui_poll(now);
      if (!last_hb || now - last_hb >= 1000u) {
        last_hb = now ? now : 1;
        elc_heartbeat(elc_net_node(), ELC_TYPE_SENSOR, FW_VERSION, now / 1000u, &f);
        hw_can_send(&f);
      }
    }

    ident = g_identify_until && (int32_t)(g_identify_until - now) > 0;
    if (!ident) g_identify_until = 0;
    hw_led(gps_led(puck_heard(now), gps_out_fix_type(now) == 3, ident, now));
  }
}
