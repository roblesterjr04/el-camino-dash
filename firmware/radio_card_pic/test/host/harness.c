// The radio card (radio.c, elc_can.c) wired as main.c wires it, on a fake bus, with a fake Si4737 (stations, seek,
// RSQ, RDS groups) standing in for si47xx.c.
#include "harness.h"

#include <string.h>

#include "elc_can.h"
#include "radio.h"
#include "si47xx.h"

// ---- the fake tuner

typedef struct {
  uint32_t khz;
  const char *ps, *rt;
  bool stereo;
  uint8_t rssi, snr;
} station;

static const station k_st[] = {
    {88500, "KJZZ 885", "Late Night Jazz - Blue Hour", true, 41, 22},
    {94700, "THE WAVE", "Now: Sea Breeze - Coastline", true, 55, 31},
    {98300, "K-ROCK", "Highway Song - The Drifters Band", true, 52, 29},
    {101100, "CLASSIC", "Summer Nights - The Cruisers (1964)", true, 49, 27},
    {107500, "", "", false, 12, 2},  // too weak for the default seek limits
    {680, "", "", false, 44, 20},
    {1070, "", "", false, 36, 14},
    // the weather band: WX2 the strongest, WX3 usable, WX1 too weak for the default limits, the rest silent
    {162400, "", "", false, 38, 12},
    {162475, "", "", false, 22, 6},
    {162550, "", "", false, 9, 1},
};
#define NST (sizeof(k_st) / sizeof(k_st[0]))

static struct {
  uint8_t st, band, region, rmin, smin;
  uint32_t khz, at, rsq_at, rds_at;
  int8_t seek;
  bool muted;
  int starts, stops;
  bool stop_clocks;
  uint8_t rds_i;
} F;

static const station *at_khz(uint32_t khz) {
  unsigned i;
  for (i = 0; i < NST; i++)
    if (k_st[i].khz == khz) return &k_st[i];
  return NULL;
}

void si_start(uint8_t band, uint8_t region, uint32_t khz, uint8_t rssi_min, uint8_t snr_min, bool muted,
              uint32_t now) {
  F.st = SI_POWERING;
  F.band = band;
  F.region = region;
  F.khz = khz;
  F.rmin = rssi_min;
  F.smin = snr_min;
  F.muted = muted;
  F.at = now;
  F.starts++;
}
void si_stop(bool clocks) {
  if (F.st != SI_OFF) {
    F.stops++;
    F.stop_clocks = clocks;
  }
  F.st = SI_OFF;
}
void si_tune(uint32_t khz, uint32_t now) {
  F.khz = khz;
  if (F.st == SI_READY || F.st == SI_TUNING || F.st == SI_SEEKING) {
    F.st = SI_TUNING;
    F.at = now;
  }
}
void si_seek(bool up, uint32_t now) {
  if (F.st != SI_READY) return;
  F.st = SI_SEEKING;
  F.seek = up ? 1 : -1;
  F.at = now;
}
void si_mute(bool m) { F.muted = m; }
void si_thresholds(uint8_t r, uint8_t s) {
  F.rmin = r;
  F.smin = s;
}
uint8_t si_state(void) { return F.st; }

static uint32_t seek_target(void) {
  // the next station past the limits in the seek direction, wrapping round the band
  uint32_t best = 0, first = 0, k;
  unsigned i;
  for (i = 0; i < NST; i++) {
    k = k_st[i].khz;
    if ((k >= 162000u ? SI_WB : k >= 10000u ? SI_FM : SI_AM) != F.band || k_st[i].rssi < F.rmin || k_st[i].snr < F.smin) continue;
    if (F.seek > 0) {
      if (k > F.khz && (!best || k < best)) best = k;
      if (!first || k < first) first = k;
    } else {
      if (k < F.khz && (!best || k > best)) best = k;
      if (!first || k > first) first = k;
    }
  }
  return best ? best : (first ? first : F.khz);
}

static void tuned(si_event *ev, uint32_t now) {
  const station *s = at_khz(F.khz);
  F.st = SI_READY;
  F.rsq_at = F.rds_at = now;
  F.rds_i = 0;
  ev->what = SI_EV_TUNED;
  ev->khz = F.khz;
  ev->valid = s != NULL;
  ev->rssi = s ? s->rssi : 5;
  ev->snr = s ? s->snr : 0;
}

/** RDS group i of the station: 0-3 the PS name (0A), then radiotext (2A) up to its end mark. */
static bool rds_group_for(const station *s, uint8_t i, uint16_t *b) {
  uint8_t seg, k, len = (uint8_t)strlen(s->rt);
  char c[4];
  if (!s->ps[0]) return false;
  b[0] = 0x1234;
  if (i < 4) {
    const uint8_t a = (uint8_t)(2 * i) < strlen(s->ps) ? (uint8_t)s->ps[2 * i] : ' ';
    const uint8_t z = (uint8_t)(2 * i + 1) < strlen(s->ps) ? (uint8_t)s->ps[2 * i + 1] : ' ';
    b[1] = (uint16_t)(0x0000u | i);
    b[2] = 0;
    b[3] = (uint16_t)(a << 8 | z);
    return true;
  }
  seg = (uint8_t)(i - 4);
  if (seg * 4 > len) return false;
  for (k = 0; k < 4; k++) {
    const uint8_t pos = (uint8_t)(seg * 4 + k);
    c[k] = pos < len ? s->rt[pos] : (pos == len ? 0x0D : ' ');
  }
  b[1] = (uint16_t)(0x2000u | seg);
  b[2] = (uint16_t)((uint8_t)c[0] << 8 | (uint8_t)c[1]);
  b[3] = (uint16_t)((uint8_t)c[2] << 8 | (uint8_t)c[3]);
  return true;
}

bool si_poll(uint32_t now, si_event *ev) {
  const station *s;
  memset(ev, 0, sizeof(*ev));
  switch (F.st) {
    case SI_POWERING:
      if (now - F.at >= 120u) {
        F.st = SI_TUNING;
        F.at = now;
      }
      return false;
    case SI_TUNING:
      if (now - F.at < 50u) return false;
      tuned(ev, now);
      return true;
    case SI_SEEKING:
      if (now - F.at < 300u) return false;
      F.khz = seek_target();
      tuned(ev, now);
      return true;
    case SI_READY:
      s = at_khz(F.khz);
      if (s && F.band == SI_FM && now - F.rds_at >= 40u) {
        F.rds_at = now;
        if (!rds_group_for(s, F.rds_i, ev->blocks)) F.rds_i = 0;
        else {
          F.rds_i++;
          ev->what = SI_EV_RDS;
          return true;
        }
      }
      if (now - F.rsq_at >= 1000u) {
        F.rsq_at = now;
        ev->what = SI_EV_RSQ;
        ev->rssi = s ? s->rssi : 5;
        ev->snr = s ? s->snr : 0;
        ev->stereo = s && s->stereo && F.band == SI_FM;
        return true;
      }
      return false;
    default:
      return false;
  }
}

// ---- the bus

#define QUEUE 48
#define LOG 8192
static elc_frame g_log[LOG];
static int g_n, g_over, g_queued;
static uint32_t g_now;
static uint8_t g_ee[R_SETTINGS_SIZE];
static bool g_ret;
static uint8_t g_node;
static uint8_t g_tid[0x800];

static bool tx(const elc_frame *f) {
  if (g_queued >= QUEUE) {
    g_over++;
    return false;
  }
  g_queued++;
  if (g_n < LOG) g_log[g_n++] = *f;
  return true;
}
static uint8_t tx_free(void) { return (uint8_t)(QUEUE - g_queued); }
static void ee_load(uint8_t *b, uint8_t n) { memcpy(b, g_ee, n); }
static void ee_save(const uint8_t *b, uint8_t n) { memcpy(g_ee, b, n); }
static void ret_enable(bool on) { g_ret = on; }
static void net_cmd(uint8_t op, uint8_t arg) {
  (void)op;
  (void)arg;
}

void h_wipe(void) { memset(g_ee, 0xFF, sizeof(g_ee)); }

void h_boot(uint8_t slot) {
  radio_cfg rc;
  elc_net_cfg c;
  memset(&F, 0, sizeof(F));
  g_n = g_over = g_queued = 0;
  g_ret = false;
  memset(g_tid, 0, sizeof(g_tid));
  rc.load = ee_load;
  rc.save = ee_save;
  rc.ret_enable = ret_enable;
  radio_init(&rc, g_now);
  memset(&c, 0, sizeof(c));
  c.type = ELC_TYPE_RADIO;
  c.product = ELC_PRODUCT_RADIO;
  c.fw = 1;
  c.uid = 0x5D0A0009;
  c.produces = ELC_CH_BIT(ELC_CH_UI);
  c.consumes = ELC_CH_BIT(ELC_CH_INPUT) | ELC_CH_BIT(ELC_CH_SYSTEM);
  c.listens = ELC_CH_BIT(ELC_CH_UI) | ELC_CH_BIT(ELC_CH_INPUT) | ELC_CH_BIT(ELC_CH_AUDIO_CMD) |
              ELC_CH_BIT(ELC_CH_SYSTEM);
  c.slot = slot;
  c.name = "Radio card";
  c.tx = tx;
  c.tx_free = tx_free;
  c.describe = radio_describe;
  c.net_cmd = net_cmd;
  c.on_transfer = radio_transfer;
  g_node = elc_node_for_slot(slot);
  elc_net_begin(g_node, &c);
  radio_set_node(g_node, slot);
}

void h_run(uint32_t ms) {
  while (ms--) {
    g_now++;
    g_queued = g_queued > 4 ? g_queued - 4 : 0;
    elc_net_poll(g_now);
    radio_poll(g_now);
  }
}

uint32_t h_now(void) { return g_now; }

void h_frame(uint16_t id, const uint8_t *data, uint8_t len) {
  elc_frame f;
  f.id = id;
  f.len = len;
  memcpy(f.data, data, len);
  radio_frame(&f, g_now);
  elc_net_feed(&f, g_now);
}

void h_inject(uint16_t id, const uint8_t *p, uint8_t n) {
  elc_frame fr[40];
  uint8_t k, cnt = elc_ch_frames(id, p, n, g_tid[id & 0x7FF], fr);
  g_tid[id & 0x7FF] = (uint8_t)((g_tid[id & 0x7FF] + 1) & 0x1F);
  for (k = 0; k < cnt; k++) {
    radio_frame(&fr[k], g_now);
    elc_net_feed(&fr[k], g_now);
  }
}

int h_count(void) { return g_n; }
void h_get(int i, uint16_t *id, uint8_t *data, uint8_t *len) {
  *id = g_log[i].id;
  *len = g_log[i].len;
  memcpy(data, g_log[i].data, 8);
}
void h_clear(void) { g_n = 0; }
int h_overflows(void) { return g_over; }
bool h_ret(void) { return g_ret; }
uint8_t h_node(void) { return g_node; }
int h_si_starts(void) { return F.starts; }
int h_si_stops(void) { return F.stops; }
bool h_si_stop_clocks(void) { return F.stop_clocks; }
uint8_t h_si_band(void) { return F.band; }
uint8_t h_si_region(void) { return F.region; }
uint32_t h_si_khz(void) { return F.khz; }
bool h_si_muted(void) { return F.muted; }
uint8_t h_si_state(void) { return F.st; }
uint32_t h_khz(void) { return radio_khz(); }
uint8_t h_rail(void) { return radio_rail(); }
bool h_led_tuned(void) { return radio_led_tuned(g_now); }
bool h_led_stereo(void) { return radio_led_stereo(); }
const char *h_ps(void) { return radio_ps(); }
const char *h_rt(void) { return radio_rt(); }
