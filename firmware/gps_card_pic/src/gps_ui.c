#include "gps_ui.h"

#include <string.h>

#include "elc_can.h"
#include "gps_out.h"

#define I_STATUS 0u
#define I_SATS 1u
#define I_LAT 2u
#define I_LON 3u
#define ITEMS 4u
#define ALL ((uint8_t)((1u << ITEMS) - 1u))
#define VIEW_MS 3000u
#define LIVE_MS 1000u

static struct {
  uint8_t items_next;  // next ITEM to send; ITEMS = none
  uint8_t dirty;       // values to send, a bit per item
  uint8_t status;      // the last status sent (0xFF = none yet)
  uint8_t view_group;
  uint32_t view_at, live_at;
  uint8_t result_item, result_to;  // a READONLY answer to send (result_to 0 = none)
} u = {ITEMS, 0, 0xFF, ELC_UI_TOP, 0, 0, 0, 0};

static uint8_t status_now(uint32_t now) {
  const uint8_t t = gps_out_fix_type(now);
  if (t) return t;  // 2 or 3
  return puck_heard(now) ? 1u : 0u;
}

static const char *status_text(uint8_t s) {
  switch (s) {
    case 1: return "Searching";
    case 2: return "2D fix";
    case 3: return "3D fix";
    default: return "No puck";
  }
}

static bool send_item(uint8_t n) {
  elc_writer w;
  elc_ui_item it;
  memset(&it, 0, sizeof(it));
  it.item = n;
  it.parent = ELC_UI_TOP;
  it.flags = ELC_F_RO | ELC_F_LIVE;
  switch (n) {
    case I_STATUS: it.kind = ELC_K_TEXT; it.label = "GPS status"; break;
    case I_SATS: it.kind = ELC_K_READOUT; it.label = "Satellites"; it.hi = 99; it.step = 1; break;
    default:
      it.kind = ELC_K_READOUT;
      it.label = n == I_LAT ? "Latitude" : "Longitude";
      it.unit = "deg";
      it.exp = -5;
      it.lo = n == I_LAT ? -9000000L : -18000000L;
      it.hi = n == I_LAT ? 9000000L : 18000000L;
      it.step = 1;
      break;
  }
  elc_w_init(&w);
  elc_ui_encode_item(&it, 0, &w);
  return elc_net_send(ELC_CH_UI, &w);
}

static int32_t deg_e5(int32_t e7) { return e7 >= 0 ? (e7 + 50) / 100 : -((-e7 + 50) / 100); }

static bool send_value(uint8_t n, uint32_t now) {
  elc_writer w;
  const gps_fix *f = gps_out_last();
  const bool valid = gps_out_fix_valid(now);
  elc_w_init(&w);
  switch (n) {
    case I_STATUS: elc_ui_encode_text(n, status_text(status_now(now)), &w); break;
    case I_SATS: elc_ui_encode_value(n, puck_heard(now) ? f->sats_used : 0, &w); break;
    case I_LAT: elc_ui_encode_value(n, valid ? deg_e5(f->lat_e7) : 0, &w); break;
    default: elc_ui_encode_value(n, valid ? deg_e5(f->lon_e7) : 0, &w); break;
  }
  return elc_net_send(ELC_CH_UI, &w);
}

void gps_ui_describe(uint8_t what) {
  if (what & ELC_NET_Q_ITEMS) {
    u.items_next = 0;
    u.dirty = ALL;
  }
}

void gps_ui_transfer(uint16_t base, uint8_t src, const uint8_t *p, uint8_t n, uint8_t total, uint32_t now) {
  (void)total;
  if (base != ELC_CH_UI || n < 3) return;
  if (p[0] == ELC_UI_VIEW) {
    u.view_group = p[2];
    u.view_at = now;
  } else if (p[0] == ELC_UI_SET) {  // every line is read-only
    u.result_item = p[2];
    u.result_to = src;
  }
}

void gps_ui_poll(uint32_t now) {
  elc_writer w;
  uint8_t k, s;
  if (u.result_to) {
    elc_w_init(&w);
    elc_ui_encode_result(u.result_item, ELC_UI_READONLY, u.result_to, &w);
    if (!elc_net_send(ELC_CH_UI, &w)) return;
    u.result_to = 0;
  }
  while (u.items_next < ITEMS) {
    if (!send_item(u.items_next)) return;
    u.items_next++;
  }
  s = status_now(now);
  if (s != u.status) u.dirty |= 1u << I_STATUS;
  if (u.view_group != ELC_UI_TOP && now - u.view_at < VIEW_MS && now - u.live_at >= LIVE_MS) {
    u.live_at = now;
    u.dirty = ALL;
  }
  for (k = 0; k < ITEMS; k++) {
    if (!(u.dirty & (1u << k))) continue;
    if (!send_value(k, now)) return;  // the queue is full: again next pass
    u.dirty &= (uint8_t)~(1u << k);
    if (k == I_STATUS) u.status = s;
  }
}
