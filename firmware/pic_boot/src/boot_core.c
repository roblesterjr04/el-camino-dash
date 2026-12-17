// The CAN bootloader's logic (boot_core.h). Same rules on the wire as ElcBulkReceiver + ElcFwTarget
// (firmware/elc_can/src/elc_bulk.cpp, elc_fw.cpp); the difference is the window: one flash page at a time.
#include "boot_core.h"

#include <string.h>

#define HEAD 64u
#define CHUNK 5u
#define WIN_MAX 72u        // chunks in a window: the first one covers the header too (320 bytes = 64 chunks)
#define GAP_ASK_MS 20u     // a lost frame: ask for it alone, at most this often
#define QUIET_MS 300u      // no progress: ask again from the first missing chunk
#define GIVE_UP_MS 8000u   // nothing from the writer
#define RESTART_MS 1500u   // after END ok

#define WHY_KIND 1u
#define WHY_TARGET 2u
#define WHY_SIZE 3u
#define WHY_BUSY 4u
#define R_OK 0u
#define R_CRC 1u
#define R_NO_SPACE 2u
#define R_ABORTED 3u
#define R_REJECTED 4u

static boot_cfg C;
static boot_phase s_phase;
static bool s_ever;
static bool s_restart;
static uint32_t s_done_ms;

// the WRITE
static uint8_t s_from, s_tag, s_session;
static uint32_t s_size, s_crc_want, s_chunks;

// the page being filled
static uint8_t s_head[HEAD];
static bool s_head_ok;
static uint32_t s_img;      // image size (from the header)
static uint32_t s_page;     // image offset of the page
static uint8_t s_buf[BOOT_BLOCK];
static uint8_t s_carry[4];  // image bytes past the page from the chunk that straddles its end
static uint32_t s_lo, s_hi; // the window: chunks s_lo..s_hi
static uint8_t s_got[(WIN_MAX + 7u) / 8u];
static uint32_t s_high;     // highest chunk received in the window + 1 (0 = none)
static uint32_t s_granted;  // end (exclusive) of the last WANT
static uint32_t s_repair;   // the chunk last asked for alone
static uint32_t s_crc;      // CRC-32 of the image so far
static uint32_t s_heard_ms, s_progress_ms, s_ask_ms;

// END, said three times
static uint8_t s_end_result, s_end_left;
static uint32_t s_end_ms;

uint32_t boot_crc32(const uint8_t *p, uint16_t n, uint32_t crc) {
  uint16_t i;
  uint8_t b;
  crc = ~crc;
  for (i = 0; i < n; i++) {
    crc ^= p[i];
    for (b = 0; b < 8; b++) crc = (crc & 1u) ? (crc >> 1) ^ 0xEDB88320UL : crc >> 1;
  }
  return ~crc;
}

static void on_transfer(uint16_t base, uint8_t src, const uint8_t *p, uint8_t n, uint8_t total, uint32_t now);
static void net_cmd(uint8_t op, uint8_t arg) {
  if (op == ELC_NET_RESTART && arg == ELC_NET_RESTART_MAGIC && s_phase != BOOT_RECEIVING) s_restart = true;
}

void boot_begin(uint8_t node, const boot_cfg *cfg) {
  elc_net_cfg c;
  C = *cfg;
  s_phase = BOOT_IDLE;
  s_ever = s_restart = false;
  s_end_left = 0;
  memset(&c, 0, sizeof(c));
  c.type = C.type;
  c.product = C.product;
  c.fw = 0;  // the bootloader
  c.uid = C.uid;
  c.produces = ELC_CH_BIT(ELC_CH_BULK);
  c.consumes = ELC_CH_BIT(ELC_CH_BULK);
  c.listens = ELC_CH_BIT(ELC_CH_BULK);
  c.slot = C.slot;
  c.name = C.name;
  c.tx = C.tx;
  c.tx_free = C.tx_free;
  c.net_cmd = net_cmd;
  c.on_transfer = on_transfer;
  elc_net_begin(node, &c);
}

boot_phase boot_get_phase(void) { return s_phase; }
bool boot_busy(void) { return s_phase == BOOT_RECEIVING; }
bool boot_ever_accepted(void) { return s_ever; }
uint32_t boot_written(void) { return s_phase == BOOT_IDLE ? 0 : (s_page < s_img ? s_page : s_img); }

bool boot_restart_due(uint32_t now) {
  if (s_restart) {
    s_restart = false;
    return true;
  }
  if (s_phase == BOOT_DONE && s_done_ms && now - s_done_ms >= RESTART_MS && !s_end_left) {
    s_done_ms = 0;
    return true;
  }
  return false;
}

// ---- messages

static void send_info(uint8_t to, uint8_t tag, uint8_t session, uint32_t size, uint32_t crc, uint8_t why) {
  elc_writer w;
  elc_w_init(&w);
  elc_w_u8(&w, ELC_BULK_INFO);
  elc_w_u8(&w, to);
  elc_w_u8(&w, tag);
  elc_w_u8(&w, session);
  elc_w_u32(&w, size);
  elc_w_u32(&w, crc);
  if (session == 0xFFu) elc_w_u8(&w, why);
  elc_net_send(ELC_CH_BULK, &w);
}

static void send_want(uint32_t first, uint8_t credit, uint32_t now) {
  elc_writer w;
  elc_w_init(&w);
  elc_w_u8(&w, ELC_BULK_WANT);
  elc_w_u8(&w, s_from);
  elc_w_u8(&w, s_session);
  elc_w_u8(&w, (uint8_t)first);
  elc_w_u8(&w, (uint8_t)(first >> 8));
  elc_w_u8(&w, (uint8_t)(first >> 16));
  elc_w_u8(&w, credit);
  elc_net_send(ELC_CH_BULK, &w);
  s_granted = first + credit;
  s_repair = credit == 1u ? first : 0xFFFFFFFFUL;
  s_ask_ms = now ? now : 1;
}

static void send_end(void) {
  elc_writer w;
  elc_w_init(&w);
  elc_w_u8(&w, ELC_BULK_END);
  elc_w_u8(&w, s_from);
  elc_w_u8(&w, s_session);
  elc_w_u8(&w, s_end_result);
  elc_net_send(ELC_CH_BULK, &w);
}

static void finish(uint8_t result, uint32_t now) {
  s_end_result = result;
  s_end_left = 3;
  s_end_ms = now - 100u;  // the first one now
  s_phase = result == R_OK ? BOOT_DONE : BOOT_FAILED;
  if (result == R_OK) s_done_ms = now ? now : 1;
}

// ---- the window

static bool got(uint32_t c) {
  const uint8_t k = (uint8_t)(c - s_lo);
  return (s_got[k >> 3] >> (k & 7u)) & 1u;
}
static void set_got(uint32_t c) {
  const uint8_t k = (uint8_t)(c - s_lo);
  s_got[k >> 3] |= (uint8_t)(1u << (k & 7u));
}

/** First chunk of the window not received (s_hi + 1 when all are). */
static uint32_t first_missing(void) {
  uint32_t c;
  for (c = s_lo; c <= s_hi; c++)
    if (!got(c)) return c;
  return s_hi + 1u;
}

static void open_window(uint32_t now) {
  uint32_t lo_obj, hi_obj, end;
  uint8_t straddle;
  lo_obj = s_page == 0 ? 0 : s_page + HEAD;
  end = s_page + HEAD + BOOT_BLOCK;
  hi_obj = (end < s_size ? end : s_size) - 1u;
  s_lo = lo_obj / CHUNK;
  s_hi = hi_obj / CHUNK;
  memset(s_got, 0, sizeof(s_got));
  memset(s_buf, 0xFF, sizeof(s_buf));
  s_high = 0;
  // the chunk across the page boundary came with the last page: its bytes for this one are in s_carry
  straddle = (uint8_t)(lo_obj % CHUNK);
  if (s_page && straddle) {
    memcpy(s_buf, s_carry, (uint8_t)(CHUNK - straddle));
    set_got(s_lo);
  }
  {
    const uint32_t m = first_missing();
    if (m <= s_hi) send_want(m, (uint8_t)(s_hi + 1u - m), now);
  }
}

static uint8_t check_header(void) {
  uint8_t i;
  const char *v = C.variant;
  if (memcmp(s_head, "ELFW", 4) != 0 || s_head[4] != 1u || s_head[5] != HEAD) return R_REJECTED;
  if (elc_get32(s_head + 60) != boot_crc32(s_head, 60, 0)) return R_REJECTED;
  if (elc_get16(s_head + 6) != C.product) return R_REJECTED;
  for (i = 0; i < 32; i++) {
    if ((char)s_head[24 + i] != v[i]) return R_REJECTED;
    if (!v[i]) break;
  }
  if (i == 32 && v[32]) return R_REJECTED;
  s_img = elc_get32(s_head + 12);
  if (s_img == 0 || s_img > BOOT_CAPACITY || s_img + HEAD != s_size) return R_REJECTED;
  if (elc_get32(s_head + 16) != s_crc_want) return R_REJECTED;
  return R_OK;
}

/** The window is whole: write its page. */
static void page_done(uint32_t now) {
  uint16_t n;
  if (!s_head_ok) {
    const uint8_t r = check_header();
    if (r != R_OK) {
      finish(r, now);
      return;
    }
    s_head_ok = true;
    if (C.mark) C.mark(false, 0, 0);  // from here on the old app is gone until the new one is whole
  }
  n = (uint16_t)(s_img - s_page < BOOT_BLOCK ? s_img - s_page : BOOT_BLOCK);
  s_crc = boot_crc32(s_buf, n, s_crc);
  if (!C.page_write || !C.page_write(BOOT_APP_BASE + s_page, s_buf)) {
    finish(R_NO_SPACE, now);
    return;
  }
  s_page += BOOT_BLOCK;
  s_progress_ms = now;
  if (s_page < s_img) {
    open_window(now);
    return;
  }
  if (s_crc != s_crc_want) {
    finish(R_CRC, now);
    return;
  }
  if (C.mark) C.mark(true, s_img, s_crc);
  finish(R_OK, now);
}

static void store(uint32_t c, const uint8_t *p, uint8_t n) {
  uint8_t j;
  uint32_t o, a;
  for (j = 0; j < n; j++) {
    o = c * CHUNK + j;
    if (o < HEAD) {
      s_head[o] = p[j];
      continue;
    }
    a = o - HEAD;
    if (a >= s_page && a < s_page + BOOT_BLOCK) s_buf[a - s_page] = p[j];
    else if (a >= s_page + BOOT_BLOCK && a < s_page + BOOT_BLOCK + 4u) s_carry[a - s_page - BOOT_BLOCK] = p[j];
  }
}

static void data_frame(const elc_frame *f, uint32_t now) {
  uint32_t h, c, m;
  uint8_t sess, expect;
  if (f->len < 4) return;
  h = (uint32_t)f->data[0] | ((uint32_t)f->data[1] << 8) | ((uint32_t)f->data[2] << 16);
  sess = (uint8_t)(h >> 21);
  c = h & 0x1FFFFFUL;
  if (sess != s_session || c >= s_chunks) return;
  s_heard_ms = now;
  if (c < s_lo || c > s_hi || got(c)) return;  // outside the page or a repeat
  expect = (uint8_t)(s_size - c * CHUNK < CHUNK ? s_size - c * CHUNK : CHUNK);
  if ((uint8_t)(f->len - 3u) < expect) return;
  store(c, f->data + 3, expect);
  set_got(c);
  s_progress_ms = now;
  if (c + 1u > s_high) s_high = c + 1u;
  m = first_missing();
  if (m > s_hi) {
    page_done(now);
    return;
  }
  if (m + 1u < s_high) {  // a frame was lost: ask for it alone
    if (c == s_repair || now - s_ask_ms >= GAP_ASK_MS) send_want(m, 1, now);
  } else if (s_granted <= m) {  // the gaps are filled and the writer has nothing more to send
    send_want(m, (uint8_t)(s_hi + 1u - m), now);
  }
}

// ---- transfers

static void on_transfer(uint16_t base, uint8_t src, const uint8_t *p, uint8_t n, uint8_t total, uint32_t now) {
  uint8_t dest, tag, why = 0, i;
  uint16_t object;
  uint32_t size, crc;
  (void)total;
  if (base != ELC_CH_BULK || n < 1) return;
  if (p[0] == ELC_BULK_WRITE && n >= 15) {
    dest = p[1];
    tag = p[2];
    object = elc_get16(p + 4);
    size = elc_get32(p + 6);
    crc = elc_get32(p + 10);
    if (s_phase == BOOT_RECEIVING) {
      if (src == s_from && tag == s_tag) send_info(src, tag, s_session, size, crc, 0);  // our INFO was lost
      else send_info(src, tag, 0xFFu, size, crc, WHY_BUSY);
      return;
    }
    if (p[3] != ELC_BULK_KIND_FIRMWARE || object != C.product) {
      why = WHY_KIND;
    } else if (n > 17 && p[17]) {  // a build named: it must be ours
      for (i = 0; 17u + i < n && p[17 + i]; i++)
        if ((char)p[17 + i] != C.variant[i]) break;
      if (!(17u + i == n || !p[17 + i]) || C.variant[i]) why = WHY_TARGET;
    }
    if (!why && (size <= HEAD || size - HEAD > BOOT_CAPACITY)) why = WHY_SIZE;
    if (why) {
      // to us by number, or ours but another build or too big: say so (another product's WRITE to all: not ours)
      if (dest != 0 || why != WHY_KIND) send_info(src, tag, 0xFFu, size, crc, why);
      return;
    }
    s_from = src;
    s_tag = tag;
    s_session = (uint8_t)(p[14] & 7u);
    s_size = size;
    s_crc_want = crc;
    s_chunks = (size + CHUNK - 1u) / CHUNK;
    s_head_ok = false;
    s_img = size - HEAD;
    s_page = 0;
    s_crc = 0;
    s_end_left = 0;
    s_done_ms = 0;
    s_phase = BOOT_RECEIVING;
    s_ever = true;
    s_heard_ms = s_progress_ms = now;
    s_ask_ms = 0;
    send_info(src, tag, s_session, size, crc, 0);
    open_window(now);
    return;
  }
  if (p[0] == ELC_BULK_END && n >= 4 && s_phase == BOOT_RECEIVING && src == s_from && (p[1] == 0 || p[1] == elc_net_node()) &&
      (p[2] & 7u) == s_session) {
    s_phase = BOOT_FAILED;  // the writer stopped
    s_end_left = 0;
  }
}

void boot_feed(const elc_frame *f, uint32_t now) {
  if (s_phase == BOOT_RECEIVING && f->id == ELC_CH_BULK_DATA + s_from) {
    data_frame(f, now);
    return;
  }
  elc_net_feed(f, now);
}

void boot_poll(uint32_t now) {
  uint32_t m;
  elc_net_poll(now);
  if (s_end_left && now - s_end_ms >= 100u) {
    s_end_ms = now;
    s_end_left--;
    send_end();
  }
  if (s_phase != BOOT_RECEIVING) return;
  if (now - s_heard_ms >= GIVE_UP_MS) {
    finish(R_ABORTED, now);
    return;
  }
  m = first_missing();
  if (m > s_hi) return;
  if (m + 1u < s_high && now - s_ask_ms >= GAP_ASK_MS * 3u) {
    send_want(m, 1, now);
  } else if (now - s_progress_ms >= QUIET_MS && now - s_ask_ms >= QUIET_MS) {
    send_want(m, (uint8_t)(s_hi + 1u - m), now);
  }
}
