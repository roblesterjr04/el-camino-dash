#include "elc_can.h"

#include <string.h>

#if ELC_CH_MAX_PAYLOAD > 240
#error "ELC_CH_MAX_PAYLOAD: at most 240 (lengths are uint8_t)"
#endif

uint8_t elc_node_for_slot(uint8_t slot) { return (slot >= 1 && slot <= 6) ? (uint8_t)(0x14 + slot - 1) : 0; }

uint8_t elc_slot_from_mv(uint16_t mv) {
  // 1k, 3.3k, 6.8k, 12k, 22k, 47k to GND against 10k to 3.3 V: about 300, 819, 1336, 1800, 2269, 2717 mV;
  // the limits are the midpoints
  static const uint16_t upper[6] = {560, 1078, 1568, 2035, 2493, 2950};
  uint8_t i;
  for (i = 0; i < 6; i++) {
    if (mv < upper[i]) return (uint8_t)(i + 1);
  }
  return 0;
}

void elc_put16(uint8_t *p, uint16_t v) {
  p[0] = (uint8_t)v;
  p[1] = (uint8_t)(v >> 8);
}

void elc_put32(uint8_t *p, uint32_t v) {
  p[0] = (uint8_t)v;
  p[1] = (uint8_t)(v >> 8);
  p[2] = (uint8_t)(v >> 16);
  p[3] = (uint8_t)(v >> 24);
}

uint16_t elc_get16(const uint8_t *p) { return (uint16_t)(p[0] | ((uint16_t)p[1] << 8)); }
uint32_t elc_get32(const uint8_t *p) { return (uint32_t)elc_get16(p) | ((uint32_t)elc_get16(p + 2) << 16); }

void elc_heartbeat(uint8_t node, uint8_t type, uint16_t fw, uint32_t uptime_s, elc_frame *out) {
  out->id = (uint16_t)(ELC_ID_HEARTBEAT + (node & 0x7F));
  out->len = 8;
  out->data[0] = type;
  elc_put16(out->data + 1, fw);
  elc_put32(out->data + 3, uptime_s);
  out->data[7] = 0x01;  // speaks the channel protocol
}

// ---- transfers

uint16_t elc_ch_crc16_step(uint16_t c, uint8_t v) {
  uint8_t b;
  c ^= (uint16_t)v << 8;
  for (b = 0; b < 8; b++) c = (c & 0x8000) ? (uint16_t)((c << 1) ^ 0x1021) : (uint16_t)(c << 1);
  return c;
}

uint16_t elc_ch_crc16(const uint8_t *p, uint8_t n) {
  uint16_t c = 0xFFFF;  // CRC-16/CCITT-FALSE
  uint8_t i;
  for (i = 0; i < n; i++) c = elc_ch_crc16_step(c, p[i]);
  return c;
}

uint8_t elc_frames_for(uint8_t n) { return n <= 7 ? 1 : (uint8_t)((n + 2u + 6u) / 7u); }

uint8_t elc_ch_frames(uint16_t id, const uint8_t *payload, uint8_t len, uint8_t tid, elc_frame *out) {
  uint8_t total, frames, k, n, i;
  uint16_t crc;
  if (len < 1 || len > ELC_CH_MAX_PAYLOAD) return 0;
  tid &= 0x1F;
  if (len <= 7) {  // single frame: the payload, then the tail (start + end)
    out[0].id = id;
    memcpy(out[0].data, payload, len);
    out[0].data[len] = (uint8_t)(0xC0 | tid);
    out[0].len = (uint8_t)(len + 1);
    return 1;
  }
  // multi-frame: CRC (little-endian) then the payload, 7 bytes a frame, each with a tail (start, end, toggle, tid)
  total = (uint8_t)(len + 2);
  frames = elc_frames_for(len);
  crc = elc_ch_crc16(payload, len);
  for (k = 0; k < frames; k++) {
    elc_frame *f = &out[k];
    f->id = id;
    n = 0;
    for (i = (uint8_t)(k * 7); i < total && n < 7; i++, n++) {
      f->data[n] = i == 0 ? (uint8_t)(crc & 0xFF) : i == 1 ? (uint8_t)(crc >> 8) : payload[i - 2];
    }
    f->data[n] = (uint8_t)((k == 0 ? 0x80 : 0) | (k + 1 == frames ? 0x40 : 0) | ((k & 1) << 5) | tid);
    f->len = (uint8_t)(n + 1);
  }
  return frames;
}

void elc_w_init(elc_writer *w) {
  w->n = 0;
  w->over = false;
}

void elc_w_u8(elc_writer *w, uint8_t v) {
  if (w->n < ELC_CH_MAX_PAYLOAD) w->b[w->n++] = v;
  else w->over = true;
}

void elc_w_u16(elc_writer *w, uint16_t v) {
  elc_w_u8(w, (uint8_t)v);
  elc_w_u8(w, (uint8_t)(v >> 8));
}

void elc_w_u32(elc_writer *w, uint32_t v) {
  elc_w_u16(w, (uint16_t)v);
  elc_w_u16(w, (uint16_t)(v >> 16));
}

void elc_w_text(elc_writer *w, const char *s, uint8_t max) {
  uint8_t i;
  for (i = 0; s && s[i] && i < max; i++) elc_w_u8(w, (uint8_t)s[i]);
}

void elc_sensor_encode_define(const elc_sensor_define *d, elc_writer *w) {
  const uint32_t none = 0x80000000UL;  // no caution / warning limits
  elc_w_u8(w, ELC_SENSOR_DEFINE);
  elc_w_u8(w, d->sensor);
  elc_w_u8(w, d->quantity);
  elc_w_u8(w, (uint8_t)d->exponent);
  elc_w_u8(w, d->flags);
  elc_w_u16(w, d->period_ms);
  elc_w_u32(w, (uint32_t)d->disp_min);
  elc_w_u32(w, (uint32_t)d->disp_max);
  elc_w_u32(w, none);  // caution low, caution high, warning low, warning high
  elc_w_u32(w, none);
  elc_w_u32(w, none);
  elc_w_u32(w, none);
  elc_w_text(w, d->name, 20);
}

void elc_sensor_encode_value(uint8_t sensor, int32_t value, uint8_t status, elc_writer *w) {
  elc_w_u8(w, ELC_SENSOR_VALUE);
  elc_w_u8(w, sensor);
  elc_w_u32(w, (uint32_t)value);
  elc_w_u8(w, status);
}

// ---- UI

void elc_ui_encode_item(const elc_ui_item *it, void (*options)(elc_writer *w), elc_writer *w) {
  const bool unit = it->unit && it->unit[0];
  elc_w_u8(w, ELC_UI_ITEM);
  elc_w_u8(w, it->item);
  elc_w_u8(w, it->parent);
  elc_w_u8(w, it->kind);
  elc_w_u8(w, it->flags);
  elc_w_u8(w, (uint8_t)it->exp);
  elc_w_u32(w, (uint32_t)it->lo);
  elc_w_u32(w, (uint32_t)it->hi);
  elc_w_u32(w, (uint32_t)it->step);
  elc_w_text(w, it->label, 32);
  if (unit || options) {
    elc_w_u8(w, 0);
    elc_w_text(w, it->unit, 8);
  }
  if (options) {
    elc_w_u8(w, 0);
    options(w);  // at most 159 bytes
  }
}

void elc_ui_encode_value(uint8_t item, int32_t v, elc_writer *w) {
  elc_w_u8(w, ELC_UI_VALUE);
  elc_w_u8(w, item);
  elc_w_u32(w, (uint32_t)v);
}

void elc_ui_encode_text(uint8_t item, const char *s, elc_writer *w) {
  elc_w_u8(w, ELC_UI_TEXT);
  elc_w_u8(w, item);
  elc_w_text(w, s, 64);
}

void elc_ui_encode_result(uint8_t item, uint8_t result, uint8_t asker, elc_writer *w) {
  elc_w_u8(w, ELC_UI_RESULT);
  elc_w_u8(w, item);
  elc_w_u8(w, result);
  elc_w_u8(w, asker);
}

// ---- the card's end of the channels

static uint8_t s_node;
static elc_net_cfg s_cfg;
static uint8_t s_tid[32];
static bool s_booted;
static uint8_t s_pending;
static uint32_t s_pending_at;
static uint8_t s_generation = 1;
static bool s_factory;
static uint32_t s_in, s_out, s_fail;
static elc_frame s_fr[ELC_CH_MAX_FRAMES];

/** A multi-frame transfer being received: one per CAN ID (the receiving rules: toggle, tid, 100 ms gap, CRC). */
typedef struct {
  uint16_t id;  // 0 = free
  uint8_t tid, toggle;
  uint32_t at;
  uint8_t got;       // stream bytes so far (CRC included)
  uint16_t crc_rx;   // the CRC the sender put in front
  uint16_t crc;      // over the payload so far
  uint8_t keep[ELC_RX_KEEP];
} rx_slot;
static rx_slot s_rx[ELC_RX_SLOTS];

void elc_net_begin(uint8_t node, const elc_net_cfg *cfg) {
  s_node = node & 0x1F;
  s_cfg = *cfg;
  s_cfg.produces |= ELC_CH_BIT(ELC_CH_NET);
  s_cfg.consumes |= ELC_CH_BIT(ELC_CH_NET);
  memset(s_tid, 0, sizeof(s_tid));
  memset(s_rx, 0, sizeof(s_rx));
  s_booted = false;
  s_pending = 0;
  s_in = s_out = s_fail = 0;
}

uint8_t elc_net_node(void) { return s_node; }
uint32_t elc_net_in(void) { return s_in; }
uint32_t elc_net_out(void) { return s_out; }
uint32_t elc_net_dropped(void) { return s_fail; }

void elc_net_set_desc(uint8_t generation, bool factory) {
  s_generation = generation ? generation : 1;
  s_factory = factory;
}

bool elc_net_send(uint16_t base, const elc_writer *w) {
  uint8_t n, i;
  uint8_t *tid;
  bool ok = true;
  if (!s_cfg.tx || w->over || w->n < 1) return false;
  if (s_cfg.tx_free && s_cfg.tx_free() < elc_frames_for(w->n)) return false;  // all of it or none
  tid = &s_tid[(base >> 5) & 31];
  n = elc_ch_frames((uint16_t)(base + s_node), w->b, w->n, *tid, s_fr);
  if (!n) return false;
  *tid = (uint8_t)((*tid + 1) & 0x1F);
  for (i = 0; i < n; i++) ok = s_cfg.tx(&s_fr[i]) && ok;
  if (ok) s_out++;
  else s_fail++;
  return ok;
}

static bool announce(void) {
  elc_writer w;
  elc_w_init(&w);
  elc_w_u8(&w, ELC_NET_ANNOUNCE);
  elc_w_u8(&w, 1);  // version
  elc_w_u8(&w, s_cfg.type);
  elc_w_u16(&w, s_cfg.product);
  elc_w_u16(&w, s_cfg.fw);
  elc_w_u32(&w, s_cfg.uid);
  elc_w_u8(&w, s_generation);
  elc_w_u32(&w, s_cfg.produces);
  elc_w_u32(&w, s_cfg.consumes);
  elc_w_u8(&w, (uint8_t)(((s_cfg.slot & 7) << 1) | (s_factory ? 1 : 0)));  // flags: the slot, factory defaults
  elc_w_text(&w, s_cfg.name, 24);
  return elc_net_send(ELC_CH_NET, &w);
}

/** A whole transfer: NET's own opcodes here, the rest to the card. */
static void deliver(uint16_t base, uint8_t src, const uint8_t *p, uint8_t n, uint8_t total, uint32_t now) {
  const uint8_t op = p[0];
  if (op >= 0x80 && (n < 2 || (p[1] != 0 && p[1] != s_node))) return;  // addressed to someone else
  s_in++;
  if (base == ELC_CH_NET) {
    if (op == ELC_NET_QUERY && n >= 3) {  // answer after (node x 8) ms so everyone does not talk at once
      if (!s_pending) s_pending_at = now + (uint32_t)s_node * 8u;
      s_pending |= p[2];
      return;
    }
    if ((op == ELC_NET_IDENTIFY || op == ELC_NET_RESTART) && n >= 3) {
      if (s_cfg.net_cmd) s_cfg.net_cmd(op, p[2]);
      return;
    }
  }
  if (s_cfg.on_transfer) s_cfg.on_transfer(base, src, p, n, total, now);
}

static rx_slot *slot_for(uint16_t id, bool take) {
  uint8_t i;
  rx_slot *free_slot = NULL, *oldest = &s_rx[0];
  for (i = 0; i < ELC_RX_SLOTS; i++) {
    if (s_rx[i].id == id) return &s_rx[i];
    if (!s_rx[i].id && !free_slot) free_slot = &s_rx[i];
    if ((int32_t)(s_rx[i].at - oldest->at) < 0) oldest = &s_rx[i];
  }
  if (!take) return NULL;
  return free_slot ? free_slot : oldest;  // all busy: the stalest gives way
}

void elc_net_feed(const elc_frame *f, uint32_t now) {
  const uint16_t base = (uint16_t)(f->id & ~0x1Fu);
  const uint8_t src = (uint8_t)(f->id & 0x1F);
  uint8_t tail, body, i, b;
  rx_slot *r;
  if (!s_cfg.tx || f->len < 2 || f->len > 8 || src == s_node || f->id >= ELC_ID_HEARTBEAT) return;
  if (base != ELC_CH_NET && !(s_cfg.listens & ELC_CH_BIT(base))) return;
  tail = f->data[f->len - 1];
  body = (uint8_t)(f->len - 1);
  if (tail & 0x80) {  // start of a transfer
    if (tail & 0x20) return;  // the first frame has toggle 0
    if (tail & 0x40) {        // single frame
      deliver(base, src, f->data, body, body, now);
      return;
    }
    if (body < 3) return;
    r = slot_for(f->id, true);
    r->id = f->id;
    r->tid = tail & 0x1F;
    r->toggle = 1;
    r->at = now;
    r->crc_rx = elc_get16(f->data);
    r->crc = 0xFFFF;
    r->got = 2;
    for (i = 2; i < body; i++) {
      b = f->data[i];
      r->crc = elc_ch_crc16_step(r->crc, b);
      if (r->got - 2 < ELC_RX_KEEP) r->keep[r->got - 2] = b;
      r->got++;
    }
    return;
  }
  r = slot_for(f->id, false);
  if (!r) return;
  if (r->tid != (tail & 0x1F) || r->toggle != ((tail >> 5) & 1) || now - r->at > 100u ||
      (uint16_t)r->got + body > 2u + 250u) {
    r->id = 0;  // out of step: drop it
    return;
  }
  for (i = 0; i < body; i++) {
    b = f->data[i];
    r->crc = elc_ch_crc16_step(r->crc, b);
    if (r->got - 2 < ELC_RX_KEEP) r->keep[r->got - 2] = b;
    r->got++;
  }
  r->toggle ^= 1;
  r->at = now;
  if (!(tail & 0x40)) return;
  r->id = 0;
  if (r->crc != r->crc_rx) return;
  {
    const uint8_t total = (uint8_t)(r->got - 2);
    deliver(base, src, r->keep, total < ELC_RX_KEEP ? total : (uint8_t)ELC_RX_KEEP, total, now);
  }
}

void elc_net_poll(uint32_t now) {
  uint8_t what;
  if (!s_cfg.tx) return;
  if (!s_booted) {
    if (!announce()) return;  // the queue is full: again next pass
    s_booted = true;
    if (s_cfg.describe) s_cfg.describe(ELC_NET_Q_SENSORS | ELC_NET_Q_ITEMS);
    return;
  }
  if (s_pending && (int32_t)(now - s_pending_at) >= 0) {
    what = s_pending;
    if ((what & ELC_NET_Q_ANNOUNCE) && !announce()) return;  // try again next pass
    s_pending = 0;
    if ((what & (ELC_NET_Q_SENSORS | ELC_NET_Q_ITEMS)) && s_cfg.describe)
      s_cfg.describe((uint8_t)(what & (ELC_NET_Q_SENSORS | ELC_NET_Q_ITEMS)));
  }
}
