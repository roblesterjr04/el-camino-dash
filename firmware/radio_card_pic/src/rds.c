#include "rds.h"

#include <string.h>

static char clean(uint8_t c) { return (c < 0x20 || c > 0x7E) ? ' ' : (char)c; }

/** Copy n characters, cut trailing spaces, mark changed if different. */
static void publish(rds_state *r, char *dst, uint8_t cap, const char *src, uint8_t n) {
  char tmp[65];
  if (n > cap) n = cap;
  memcpy(tmp, src, n);
  while (n && tmp[n - 1] == ' ') n--;
  tmp[n] = 0;
  if (strcmp(tmp, dst)) {
    memcpy(dst, tmp, (size_t)n + 1);
    r->changed = true;
  }
}

void rds_reset(rds_state *r) {
  const bool had = r->ps[0] || r->rt[0];
  memset(r, 0, sizeof(*r));
  memset(r->ps_work, ' ', sizeof(r->ps_work));
  memset(r->rt_work, ' ', sizeof(r->rt_work));
  r->rt_end = 0xFF;
  r->rt_ab = 0xFF;
  r->changed = had;
}

static void rt_new(rds_state *r, uint8_t ab, bool b) {
  memset(r->rt_work, ' ', sizeof(r->rt_work));
  r->rt_mask = 0;
  r->rt_end = 0xFF;
  r->rt_ab = ab;
  r->rt_b = b;
}

static void rt_char(rds_state *r, uint8_t pos, uint8_t c) {
  if (c == 0x0D) {
    if (pos < r->rt_end) r->rt_end = pos;
    return;
  }
  r->rt_work[pos] = clean(c);
}

static void rt_check(rds_state *r) {
  const uint8_t per = r->rt_b ? 2 : 4, max = r->rt_b ? 32 : 64;
  const uint8_t len = r->rt_end != 0xFF ? r->rt_end : max;
  const uint8_t segs = (uint8_t)((len + per - 1) / per);
  const uint16_t need = segs >= 16 ? 0xFFFFu : (uint16_t)((1u << segs) - 1u);
  if (!len || (r->rt_mask & need) != need) return;
  publish(r, r->rt, 64, r->rt_work, len);
}

void rds_group(rds_state *r, const uint16_t *blk, uint8_t ble) {
  const uint8_t eb = (uint8_t)((ble >> 4) & 3), ec = (uint8_t)((ble >> 2) & 3), ed = (uint8_t)(ble & 3);
  const uint8_t type = (uint8_t)(blk[1] >> 12), version_b = (uint8_t)((blk[1] >> 11) & 1);
  uint8_t seg, ab;
  if (eb == 3) return;  // B says what the group is: no use without it
  if (type == 0) {      // 0A / 0B: the PS name, 2 characters in D
    if (ed == 3) return;
    seg = (uint8_t)(blk[1] & 3);
    r->ps_work[seg * 2] = clean((uint8_t)(blk[3] >> 8));
    r->ps_work[seg * 2 + 1] = clean((uint8_t)blk[3]);
    r->ps_mask |= (uint8_t)(1u << seg);
    if (r->ps_mask == 0x0F) {
      publish(r, r->ps, 8, r->ps_work, 8);
      r->ps_mask = 0;
    }
  } else if (type == 2) {  // radiotext
    ab = (uint8_t)((blk[1] >> 4) & 1);
    seg = (uint8_t)(blk[1] & 15);
    if (ab != r->rt_ab || (version_b != 0) != r->rt_b) rt_new(r, ab, version_b != 0);
    if (!version_b) {  // 2A: 4 characters in C and D
      if (ec == 3 || ed == 3) return;
      rt_char(r, (uint8_t)(seg * 4), (uint8_t)(blk[2] >> 8));
      rt_char(r, (uint8_t)(seg * 4 + 1), (uint8_t)blk[2]);
      rt_char(r, (uint8_t)(seg * 4 + 2), (uint8_t)(blk[3] >> 8));
      rt_char(r, (uint8_t)(seg * 4 + 3), (uint8_t)blk[3]);
    } else {  // 2B: 2 characters in D
      if (ed == 3) return;
      rt_char(r, (uint8_t)(seg * 2), (uint8_t)(blk[3] >> 8));
      rt_char(r, (uint8_t)(seg * 2 + 1), (uint8_t)blk[3]);
    }
    r->rt_mask |= (uint16_t)(1u << seg);
    rt_check(r);
  }
}

bool rds_take_changed(rds_state *r) {
  const bool c = r->changed;
  r->changed = false;
  return c;
}
