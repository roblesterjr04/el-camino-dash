// DigiDash radio card, rev B (RadioCard2/: PIC18F26Q83 + Si4737 breakout, CAN node 0x14 + slot - 1).
//
// An FM / AM tuner whose digital audio goes out on the rail to the audio card when the console picks the radio.
// On the bus: the heartbeat 0x700 + node, the channel protocol's ANNOUNCE (product 0x0009), the menu page (UI:
// band, frequency, seek, 12 presets, region, seek limits), the rail request (NET RAIL) and NOW PLAYING (AUDIO_CMD)
// with the RDS station name and radio text. It follows tools/radio_sim.py, which the console and center were built
// against. The logic is in radio.c / si47xx.c / rds.c / elc_can.c (host-tested); this file is the wiring.
#include "elc_can.h"
#include "hw.h"
#include "pic_boot.h"
#include "radio.h"

#define FW_VERSION 2u
#define FW_VARIANT "radio-card"  // the build, as the CAN bootloader and the .elcfw know it

static uint8_t g_slot;
static uint32_t g_identify_until;

static bool tx(const elc_frame *f) { return hw_can_send(f); }

static void net_cmd(uint8_t op, uint8_t arg) {
  if (op == ELC_NET_IDENTIFY) {
    g_identify_until = arg ? hw_millis() + (uint32_t)arg * 1000u : 0;
  } else if (op == ELC_NET_RESTART && arg == ELC_NET_RESTART_MAGIC) {
    radio_save_now();
    hw_restart();
  }
}

/** Everything the card is sent; a firmware update for it hands over to the CAN bootloader (firmware/pic_boot). */
static void on_transfer(uint16_t base, uint8_t src, const uint8_t *p, uint8_t n, uint8_t total, uint32_t now) {
  if (pic_boot_is_update(base, p, n, ELC_PRODUCT_RADIO, FW_VARIANT)) {
    radio_save_now();
    pic_boot_enter();
  }
  radio_transfer(base, src, p, n, total, now);
}

static void join(uint8_t slot) {
  elc_net_cfg c;
  c.type = ELC_TYPE_RADIO;
  c.product = ELC_PRODUCT_RADIO;
  c.fw = FW_VERSION;
  c.uid = hw_uid();
  c.produces = ELC_CH_BIT(ELC_CH_UI);
  c.consumes = ELC_CH_BIT(ELC_CH_INPUT) | ELC_CH_BIT(ELC_CH_SYSTEM);
  c.listens = ELC_CH_BIT(ELC_CH_UI) | ELC_CH_BIT(ELC_CH_INPUT) | ELC_CH_BIT(ELC_CH_AUDIO_CMD) |
              ELC_CH_BIT(ELC_CH_SYSTEM) | ELC_CH_BIT(ELC_CH_BULK);
  c.on_transfer = on_transfer;
  c.slot = slot;
  c.name = "Radio card";
  c.tx = tx;
  c.tx_free = hw_can_free;
  c.describe = radio_describe;
  c.net_cmd = net_cmd;
  if (!hw_can_begin()) return;  // stays off the bus (and so the tuner stays off: no audio card heard)
  elc_net_begin(elc_node_for_slot(slot), &c);
  radio_set_node(elc_node_for_slot(slot), slot);
  g_slot = slot;
}

void main(void) {
  uint32_t now, last_hb = 0;
  elc_frame f;
  uint8_t budget;
  bool ident;
  radio_cfg rc;

  hw_init();
  now = hw_millis();
  rc.load = hw_settings_load;
  rc.save = hw_settings_save;
  rc.ret_enable = hw_ret_enable;
  radio_init(&rc, now);

  // The slot: the main board's resistor against our 10k. No valid slot (no main board): stay off the bus.
  {
    const uint8_t slot = elc_slot_from_mv(hw_slot_mv());
    if (slot) join(slot);
  }

  for (;;) {
    hw_wdt_clear();
    now = hw_millis();

    for (budget = 16; budget && hw_can_receive(&f); budget--) {
      if (!g_slot) continue;
      radio_frame(&f, now);
      elc_net_feed(&f, now);
    }

    if (g_slot) {
      elc_net_poll(now);
      radio_poll(now);
      if (!last_hb || now - last_hb >= 1000u) {
        last_hb = now ? now : 1;
        elc_heartbeat(elc_net_node(), ELC_TYPE_RADIO, FW_VERSION, now / 1000u, &f);
        hw_can_send(&f);
      }
    }

    ident = g_identify_until && (int32_t)(g_identify_until - now) > 0;
    if (!ident) g_identify_until = 0;
    if (ident) {  // both LEDs flash together
      hw_led_tuned((now / 250u) & 1u);
      hw_led_stereo((now / 250u) & 1u);
    } else {
      hw_led_tuned(radio_led_tuned(now));
      hw_led_stereo(radio_led_stereo());
    }
  }
}
