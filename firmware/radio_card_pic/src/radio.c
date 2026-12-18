// The radio card's behaviour: a port of tools/radio_sim.py (which the dash was built against) onto a real tuner.
#include "radio.h"

#include <string.h>

#include "rds.h"
#include "si47xx.h"

#define FM 0u
#define AM 1u
#define WX 2u  // NOAA weather band: channel 1-7 (the usual WX1-WX7 numbering), mono, no RDS, no seek
#define BANDS 3u
#define WX_CHANNELS 7u
#define US 0u
#define EU 1u

#define VIEW_MS 3000u
#define HB_LOST_MS 3000u
#define RAIL_RETRY_MS 2000u
#define NOW_MS 2000u
#define SAVE_MS 3000u
#define RETRY_TUNER_MS 5000u
#define RAIL_RATE10 4800u  // 48 kHz / 10

#define ALL_VALUES ((1UL << R_ITEMS) - 1UL)

// WX1..WX7, kHz (not in frequency order: the weather radio channel numbers)
static const uint32_t k_wx[WX_CHANNELS] = {162550u, 162400u, 162475u, 162425u, 162450u, 162500u, 162525u};

// the weather band's channel scan (the chip has no WB seek)
#define SCAN_NONE 0u
#define SCAN_BEST 1u  // every channel, then the strongest (entering WX, the tuner starting in WX)
#define SCAN_UP 2u    // the next channel up with a usable signal (Seek)
#define SCAN_DOWN 3u

typedef struct {
  uint8_t on, band, region;
  uint32_t khz[BANDS];
  uint32_t presets[R_PRESETS];
  uint8_t order[R_PRESETS];  // stored-into order, oldest first (where a store with no free slot goes)
  uint8_t rssi_min, snr_min;
  uint8_t factory;
} settings;

typedef struct {
  uint8_t item, result, asker;
} result_t;

static struct {
  radio_cfg cfg;
  settings set;
  uint8_t node, slot;
  uint8_t generation;
  // the audio card
  uint8_t sink;
  uint32_t sink_hb_at;
  bool sink_muted, source;
  uint8_t rail;  // 0 none, 1 requested, 2 granted
  uint32_t rail_retry;
  uint8_t rail_out;  // a RAIL state waiting for room on the bus, 0xFF none
  bool ret_on;
  // the radio
  bool muted, ign_off;
  int8_t seek_dir;
  uint8_t tuner_band, tuner_region;
  uint32_t tuner_fail_at;
  uint8_t rssi, snr;
  bool stereo;
  rds_state rds;
  // the weather band's scan
  uint8_t scan, scan_n, scan_ch, scan_home, best_ch, best_rssi;
  bool scan_due;  // the tuner started in WX: find the strongest once it is tuned
  bool wx_keep;   // ...unless a stored weather preset is what took it there
  // the page
  uint8_t items_next;  // next ITEM to send; R_ITEMS = none
  uint32_t dirty;      // values to send
  result_t results[8];
  uint8_t nresults;
  uint8_t view_group;
  uint32_t view_at, live_at;
  // NOW PLAYING
  uint16_t now_crc;
  uint32_t now_at;
  // settings
  bool save_due;
  uint32_t save_at;
} r;

// ---- numbers and text

static uint8_t put_u32(char *out, uint32_t v) {
  char tmp[10];
  uint8_t n = 0, i;
  do {
    tmp[n++] = (char)('0' + v % 10u);
    v /= 10u;
  } while (v);
  for (i = 0; i < n; i++) out[i] = tmp[n - 1 - i];
  out[n] = 0;
  return n;
}

/** The weather channel (0-6) of a frequency, or -1. */
static int8_t wx_index(uint32_t khz) {
  uint8_t i;
  for (i = 0; i < WX_CHANNELS; i++)
    if (k_wx[i] == khz) return (int8_t)i;
  return -1;
}

static uint8_t band_of(uint32_t khz) { return khz >= 162000u ? WX : khz >= 10000u ? FM : AM; }

void radio_fmt_khz(uint32_t khz, char *out) {
  uint8_t n;
  const int8_t ch = wx_index(khz);
  if (ch >= 0) {  // "WX2 162.400" (11 characters)
    memcpy(out, "WX", 2);
    out[2] = (char)('1' + (uint8_t)ch);
    out[3] = ' ';
    n = (uint8_t)(4u + put_u32(out + 4, khz / 1000u));
    out[n++] = '.';
    put_u32(out + n, khz % 1000u);
  } else if (khz >= 10000u) {
    n = put_u32(out, khz / 1000u);
    out[n++] = '.';
    out[n++] = (char)('0' + (khz % 1000u) / 100u);
    memcpy(out + n, " FM", 4);
  } else {
    n = put_u32(out, khz);
    memcpy(out + n, " AM", 4);
  }
}

static uint32_t grid(uint8_t band) {
  if (band == FM) return r.set.region == EU ? 100u : 200u;
  return r.set.region == EU ? 9u : 10u;
}
static uint32_t band_lo(uint8_t band) {
  if (band == FM) return r.set.region == EU ? 87500u : 87900u;
  return r.set.region == EU ? 522u : 520u;
}
static uint32_t band_hi(uint8_t band) {
  if (band == FM) return r.set.region == EU ? 108000u : 107900u;
  return 1710u;
}
/** The nearest frequency on the band's grid for the region. */
static uint32_t snap(uint8_t band, uint32_t khz) {
  if (band == WX) return wx_index(khz) >= 0 ? khz : k_wx[0];
  const uint32_t lo = band_lo(band), hi = band_hi(band), g = grid(band);
  if (khz <= lo) return lo;
  khz = lo + (khz - lo + g / 2u) / g * g;
  return khz > hi ? hi - (hi - lo) % g : khz;
}

static bool tuner_live(void) { return si_state() == SI_READY; }
static bool seeking(void) { return r.seek_dir != 0 || r.scan != SCAN_NONE; }

// ---- settings (EEPROM)

static void defaults(void) {
  uint8_t i;
  memset(&r.set, 0, sizeof(r.set));
  r.set.on = 1;
  r.set.khz[FM] = 101100u;
  r.set.khz[AM] = 1070u;
  r.set.khz[WX] = k_wx[0];
  for (i = 0; i < R_PRESETS; i++) r.set.order[i] = i;
  r.set.rssi_min = 20;
  r.set.snr_min = 3;
  r.set.factory = 1;
}

static void encode(uint8_t *b) {
  uint8_t i, n = 0;
  memset(b, 0, R_SETTINGS_SIZE);
  b[n++] = 0xA5;  // magic
  b[n++] = 2;     // layout: 1 had no weather band
  b[n++] = r.set.on;
  b[n++] = r.set.band;
  b[n++] = r.set.region;
  elc_put32(b + n, r.set.khz[FM]);
  n += 4;
  elc_put32(b + n, r.set.khz[AM]);
  n += 4;
  for (i = 0; i < R_PRESETS; i++, n += 4) elc_put32(b + n, r.set.presets[i]);
  for (i = 0; i < R_PRESETS; i++) b[n++] = r.set.order[i];
  b[n++] = r.set.rssi_min;
  b[n++] = r.set.snr_min;
  b[n++] = r.set.factory;
  b[n++] = (uint8_t)wx_index(r.set.khz[WX]);
  elc_put16(b + n, elc_ch_crc16(b, n));
}

static bool decode(const uint8_t *b) {
  uint8_t i, n = 5;
  uint16_t seen = 0;
  const uint8_t layout = b[1];
  const uint8_t len = (uint8_t)(5 + 8 + 4 * R_PRESETS + R_PRESETS + 3 + (layout >= 2 ? 1 : 0));
  if (b[0] != 0xA5 || (layout != 1 && layout != 2) || elc_get16(b + len) != elc_ch_crc16(b, len)) return false;
  if (b[2] > 1 || b[3] >= BANDS || b[4] > 1) return false;
  r.set.on = b[2];
  r.set.band = b[3];
  r.set.region = b[4];
  r.set.khz[FM] = snap(FM, elc_get32(b + n));
  n += 4;
  r.set.khz[AM] = snap(AM, elc_get32(b + n));
  n += 4;
  for (i = 0; i < R_PRESETS; i++, n += 4) r.set.presets[i] = elc_get32(b + n);
  for (i = 0; i < R_PRESETS; i++) {
    r.set.order[i] = b[n++];
    if (r.set.order[i] >= R_PRESETS || ((seen >> r.set.order[i]) & 1u)) return false;
    seen |= (uint16_t)(1u << r.set.order[i]);
  }
  r.set.rssi_min = b[n++];
  r.set.snr_min = b[n++];
  r.set.factory = b[n++];
  r.set.khz[WX] = layout >= 2 && b[n] < WX_CHANNELS ? k_wx[b[n]] : k_wx[0];
  return r.set.rssi_min <= 127 && r.set.snr_min <= 127;
}

static void save_later(uint32_t now) {
  r.save_due = true;
  r.save_at = now;
}

void radio_save_now(void) {
  uint8_t b[R_SETTINGS_SIZE];
  r.save_due = false;
  encode(b);
  if (r.cfg.save) r.cfg.save(b, R_SETTINGS_SIZE);
}

// ---- the page

static void mark(uint8_t item) { r.dirty |= 1UL << item; }

static void bump(void) {
  // a description changed (the frequency's range, the preset list): new generation, every item again
  r.generation = (uint8_t)(r.generation % 255u + 1u);
  elc_net_set_desc(r.generation, r.set.factory != 0);
  r.items_next = 0;
  r.dirty = ALL_VALUES;
}

static void opt_text(elc_writer *w, const char *s) { elc_w_text(w, s, 160); }
static void opt_bands(elc_writer *w) { opt_text(w, "FM\nAM\nWeather"); }
static void opt_regions(elc_writer *w) { opt_text(w, "US\nEurope"); }
static void opt_presets(elc_writer *w) {
  char t[12];
  uint8_t i;
  for (i = 0; i < R_PRESETS; i++) {
    if (i) elc_w_u8(w, '\n');
    put_u32(t, (uint32_t)i + 1u);
    opt_text(w, t);
    opt_text(w, "  ");
    if (r.set.presets[i]) {
      radio_fmt_khz(r.set.presets[i], t);
      opt_text(w, t);
    } else {
      opt_text(w, "--");
    }
  }
}

static bool send_item(uint8_t n) {
  static elc_writer w;
  static char label[12];
  elc_ui_item it;
  void (*opts)(elc_writer *) = NULL;
  memset(&it, 0, sizeof(it));
  it.item = n;
  it.parent = ELC_UI_TOP;
  switch (n) {
    case R_I_ON: it.kind = ELC_K_TOGGLE; it.flags = ELC_F_SETTING; it.label = "Radio on"; break;
    case R_I_BAND: it.kind = ELC_K_CHOICE; it.flags = ELC_F_SETTING; it.label = "Band"; opts = opt_bands; break;
    case R_I_FREQ:
      it.kind = ELC_K_NUMBER;
      it.flags = ELC_F_SETTING;
      it.label = "Frequency";
      if (r.set.band == WX) {
        it.label = "Channel";  // WX1-WX7
        it.lo = 1;
        it.hi = WX_CHANNELS;
        it.step = 1;
      } else if (r.set.band == FM) {
        it.unit = "MHz";
        it.exp = -1;
        it.lo = (int32_t)(band_lo(FM) / 100u);
        it.hi = (int32_t)(band_hi(FM) / 100u);
        it.step = (int32_t)(grid(FM) / 100u);
      } else {
        it.unit = "kHz";
        it.lo = (int32_t)band_lo(AM);
        it.hi = (int32_t)band_hi(AM);
        it.step = (int32_t)grid(AM);
      }
      break;
    case R_I_SEEK_UP: it.kind = ELC_K_ACTION; it.label = "Seek up"; break;
    case R_I_SEEK_DN: it.kind = ELC_K_ACTION; it.label = "Seek down"; break;
    case R_I_STATION: it.kind = ELC_K_TEXT; it.flags = ELC_F_RO; it.label = "Station"; break;
    case R_I_TEXT: it.kind = ELC_K_TEXT; it.flags = ELC_F_RO; it.label = "Radio text"; break;
    case R_I_STEREO: it.kind = ELC_K_READOUT; it.flags = ELC_F_RO | ELC_F_LIVE; it.label = "Stereo"; break;
    case R_I_SIGNAL:
      it.kind = ELC_K_READOUT;
      it.flags = ELC_F_RO | ELC_F_LIVE;
      it.label = "Signal";
      it.unit = "dBuV";
      break;
    case R_I_RECALL: it.kind = ELC_K_CHOICE; it.label = "Preset"; opts = opt_presets; break;
    case R_I_STORE:
      it.kind = ELC_K_CHOICE;
      it.flags = ELC_F_CONFIRM;
      it.label = "Store as preset";
      opts = opt_presets;
      break;
    case R_I_REGION: it.kind = ELC_K_CHOICE; it.flags = ELC_F_SETTING; it.label = "Region"; opts = opt_regions; break;
    case R_I_RSSI_MIN:
    case R_I_SNR_MIN:
      it.kind = ELC_K_NUMBER;
      it.flags = ELC_F_ADV | ELC_F_SETTING;
      it.label = n == R_I_RSSI_MIN ? "Seek signal min" : "Seek SNR min";
      it.unit = n == R_I_RSSI_MIN ? "dBuV" : "dB";
      it.hi = 127;
      it.step = 1;
      break;
    case R_I_MEMORY: it.kind = ELC_K_GROUP; it.flags = ELC_F_ADV; it.label = "Preset memory"; break;
    default:  // the presets' frequencies, for the center's backup and the console's preset list
      memcpy(label, "Preset ", 7);
      put_u32(label + 7, (uint32_t)(n - R_I_PRESET0) + 1u);
      it.parent = R_I_MEMORY;
      it.kind = ELC_K_NUMBER;
      it.flags = ELC_F_ADV | ELC_F_SETTING;
      it.label = label;
      it.unit = "kHz";
      it.hi = 162550;
      it.step = 1;
      break;
  }
  elc_w_init(&w);
  elc_ui_encode_item(&it, opts, &w);
  return elc_net_send(ELC_CH_UI, &w);
}

static int8_t preset_index(void) {
  uint8_t i;
  for (i = 0; i < R_PRESETS; i++)
    if (r.set.presets[i] && r.set.presets[i] == r.set.khz[r.set.band]) return (int8_t)i;
  return -1;
}

static bool stereo_now(void) { return r.set.on && r.set.band == FM && tuner_live() && !seeking() && r.stereo; }
static uint8_t signal_now(void) { return r.set.on && si_state() != SI_OFF ? r.rssi : 0; }
static bool rds_ok(void) { return r.set.on && r.set.band == FM && tuner_live() && !seeking(); }
const char *radio_ps(void) { return rds_ok() ? r.rds.ps : ""; }
const char *radio_rt(void) { return rds_ok() ? r.rds.rt : ""; }

static bool value_of(uint8_t n, int32_t *v) {
  if (n >= R_I_PRESET0 && n < R_ITEMS) {
    *v = (int32_t)r.set.presets[n - R_I_PRESET0];
    return true;
  }
  switch (n) {
    case R_I_ON: *v = r.set.on; return true;
    case R_I_BAND: *v = r.set.band; return true;
    case R_I_FREQ:
      if (r.set.band == WX) *v = wx_index(r.set.khz[WX]) + 1;
      else *v = (int32_t)(r.set.band == FM ? r.set.khz[FM] / 100u : r.set.khz[AM]);
      return true;
    case R_I_STEREO: *v = stereo_now() ? 1 : 0; return true;
    case R_I_SIGNAL: *v = signal_now(); return true;
    case R_I_RECALL:
    case R_I_STORE: *v = 0; return true;
    case R_I_REGION: *v = r.set.region; return true;
    case R_I_RSSI_MIN: *v = r.set.rssi_min; return true;
    case R_I_SNR_MIN: *v = r.set.snr_min; return true;
    default: return false;
  }
}

/** One value (or text): false when the bus has no room; true also when the item has none. */
static bool send_value(uint8_t n) {
  static elc_writer w;
  int32_t v;
  elc_w_init(&w);
  if (n == R_I_STATION || n == R_I_TEXT) {
    elc_ui_encode_text(n, n == R_I_STATION ? radio_ps() : radio_rt(), &w);
  } else if (value_of(n, &v)) {
    elc_ui_encode_value(n, v, &w);
  } else {
    return true;
  }
  return elc_net_send(ELC_CH_UI, &w);
}

static void result(uint8_t item, uint8_t res, uint8_t asker) {
  if (r.nresults < 8) {
    r.results[r.nresults].item = item;
    r.results[r.nresults].result = res;
    r.results[r.nresults].asker = asker;
    r.nresults++;
  }
}

// ---- the rail

static bool sink_alive(uint32_t now) { return r.sink && r.sink_hb_at && now - r.sink_hb_at < HB_LOST_MS; }

static void rail_send(uint8_t state) { r.rail_out = state; }

static void release_rail(void) {
  if (r.rail && r.sink) rail_send(2);
  r.rail = 0;
  r.rail_retry = 0;
}

static void update_rail(uint32_t now) {
  const bool want = r.set.on && r.source && r.sink;
  if (want && r.rail == 0 && (!r.rail_retry || (int32_t)(now - r.rail_retry) >= 0)) {
    r.rail = 1;
    r.rail_retry = 0;
    rail_send(0);
  } else if (!want && r.rail) {
    release_rail();
  }
}

// ---- the radio

static void rds_clear(void) {
  rds_reset(&r.rds);
  r.rds.changed = false;
  mark(R_I_STATION);
  mark(R_I_TEXT);
}

static void tune_to(uint32_t khz, uint32_t now) {
  khz = snap(r.set.band, khz);  // on the region's grid, whatever asked (an old preset at 101.2 plays 101.1)
  r.set.khz[r.set.band] = khz;
  r.seek_dir = 0;
  r.stereo = false;
  rds_clear();
  mark(R_I_FREQ);
  mark(R_I_STEREO);
  mark(R_I_SIGNAL);
  if (si_state() != SI_OFF && si_state() != SI_FAILED && r.tuner_band == r.set.band) si_tune(khz, now);
  save_later(now);  // another band: the tuner restarts in it (tuner()) and tunes there
}

/** The weather band: tune channel ch (0-6) as one step of a scan, with the frequency shown and saved only at the end. */
static void scan_tune(uint8_t ch, uint32_t now) {
  r.scan_ch = ch;
  si_tune(k_wx[ch], now);
}

static void scan_start(uint8_t how, uint32_t now) {
  const int8_t cur = wx_index(r.set.khz[WX]);
  r.scan_due = false;
  r.scan = how;
  r.scan_n = 0;
  r.scan_home = cur < 0 ? 0 : (uint8_t)cur;
  r.best_ch = r.scan_home;
  r.best_rssi = 0;
  r.stereo = false;
  rds_clear();
  mark(R_I_SIGNAL);
  if (how == SCAN_BEST) scan_tune(0, now);
  else scan_tune((uint8_t)((r.scan_home + (how == SCAN_UP ? 1u : WX_CHANNELS - 1u)) % WX_CHANNELS), now);
}

/** A scan's channel tuned: the next one, or the end (the strongest, the first usable one, or back home). */
static void scan_step(const si_event *ev, uint32_t now) {
  const bool usable = ev->rssi >= r.set.rssi_min && ev->snr >= r.set.snr_min;
  uint8_t end = 0xFF;
  r.scan_n++;
  if (r.scan == SCAN_BEST) {
    if (r.scan_n == 1 || ev->rssi > r.best_rssi) {
      r.best_rssi = ev->rssi;
      r.best_ch = r.scan_ch;
    }
    if (r.scan_n < WX_CHANNELS) scan_tune(r.scan_n, now);
    else end = r.best_ch;
  } else if (usable) {
    end = r.scan_ch;
  } else if (r.scan_n >= WX_CHANNELS - 1u) {
    end = r.scan_home;  // nothing else is on the air here: stay where it was
  } else {
    scan_tune((uint8_t)((r.scan_ch + (r.scan == SCAN_UP ? 1u : WX_CHANNELS - 1u)) % WX_CHANNELS), now);
  }
  if (end == 0xFF) return;
  r.scan = SCAN_NONE;
  r.set.khz[WX] = k_wx[end];
  mark(R_I_FREQ);
  mark(R_I_SIGNAL);
  save_later(now);
  if (end != r.scan_ch) si_tune(k_wx[end], now);  // its TUNED event then sets the signal
}

static void seek(int8_t dir, uint32_t now) {
  if (!r.set.on || !tuner_live()) return;
  if (r.set.band == WX) {
    if (r.scan == SCAN_NONE) scan_start(dir > 0 ? SCAN_UP : SCAN_DOWN, now);
    return;
  }
  si_seek(dir > 0, now);
  r.seek_dir = dir;
  r.stereo = false;
  rds_clear();
}

static void set_band(uint8_t band, uint32_t now) {
  r.set.band = band;
  r.scan = SCAN_NONE;
  bump();
  tune_to(r.set.khz[band], now);  // the tuner restarts in the new band (poll), and in WX scans for the strongest
}

static void recall(uint8_t i, uint32_t now) {
  const uint32_t k = r.set.presets[i];
  const uint8_t band = band_of(k);
  r.scan = SCAN_NONE;
  if (band != r.set.band) {
    r.set.band = band;
    bump();
  }
  tune_to(k, now);
  r.scan_due = false;  // a stored weather channel is wanted as it is, not the strongest
  r.wx_keep = band == WX && r.tuner_band != WX;
}

static void set_on(uint8_t on, uint32_t now) {
  r.set.on = on;
  if (!on) {
    r.seek_dir = 0;
    release_rail();
  }
  mark(R_I_ON);
  mark(R_I_STEREO);
  mark(R_I_SIGNAL);
  rds_clear();
  update_rail(now);
  save_later(now);
}

static void store(uint8_t slot, uint32_t now) {
  uint8_t i, j;
  r.set.presets[slot] = r.set.khz[r.set.band];
  for (i = 0; i < R_PRESETS && r.set.order[i] != slot; i++) {
  }
  for (j = i; j + 1 < R_PRESETS; j++) r.set.order[j] = r.set.order[j + 1];  // to the newest end
  r.set.order[R_PRESETS - 1] = slot;
  bump();
  save_later(now);
}

/** A SET from the menu. Result 0 ok, 1 out of range, 2 read-only, 3 empty preset, 4 unknown item. */
static uint8_t set_item(uint8_t n, int32_t v, uint32_t now) {
  uint32_t khz;
  if (n == R_I_STATION || n == R_I_TEXT || n == R_I_STEREO || n == R_I_SIGNAL || n == R_I_MEMORY) return 2;
  if (n == R_I_ON) {
    if (v != 0 && v != 1) return 1;
    if ((uint8_t)v != r.set.on) set_on((uint8_t)v, now);
  } else if (n == R_I_BAND) {
    if (v < 0 || v >= (int32_t)BANDS) return 1;
    if ((uint8_t)v != r.set.band) set_band((uint8_t)v, now);
  } else if (n == R_I_FREQ) {
    if (v < 0) return 1;
    if (r.set.band == WX) {
      if (v < 1 || v > (int32_t)WX_CHANNELS) return 1;
      r.scan = SCAN_NONE;
      tune_to(k_wx[v - 1], now);
      goto done;
    }
    khz = r.set.band == FM ? (uint32_t)v * 100u : (uint32_t)v;
    if (khz < band_lo(r.set.band) || khz > band_hi(r.set.band) || (khz - band_lo(r.set.band)) % grid(r.set.band))
      return 1;
    tune_to(khz, now);
  } else if (n == R_I_SEEK_UP || n == R_I_SEEK_DN) {
    if (v != 1) return 1;
    seek(n == R_I_SEEK_UP ? 1 : -1, now);
    return 0;
  } else if (n == R_I_RECALL) {
    if (v < 0 || v >= (int32_t)R_PRESETS) return 1;
    if (!r.set.presets[v]) return 3;
    recall((uint8_t)v, now);
  } else if (n == R_I_STORE) {
    if (v < 0 || v >= (int32_t)R_PRESETS) return 1;
    store((uint8_t)v, now);
    mark((uint8_t)(R_I_PRESET0 + v));
  } else if (n == R_I_REGION) {
    if (v != 0 && v != 1) return 1;
    if ((uint8_t)v != r.set.region) {
      r.set.region = (uint8_t)v;
      bump();
      r.set.khz[FM] = snap(FM, r.set.khz[FM]);  // FM and AM onto the new grid (US FM: the odd tenths)
      r.set.khz[AM] = snap(AM, r.set.khz[AM]);
      if (r.set.band != WX) tune_to(r.set.khz[r.set.band], now);
    }
  } else if (n == R_I_RSSI_MIN || n == R_I_SNR_MIN) {
    if (v < 0 || v > 127) return 1;
    if (n == R_I_RSSI_MIN) r.set.rssi_min = (uint8_t)v;
    else r.set.snr_min = (uint8_t)v;
    si_thresholds(r.set.rssi_min, r.set.snr_min);
    save_later(now);
  } else if (n >= R_I_PRESET0 && n < R_ITEMS) {
    if (v && !((v >= 87500 && v <= 108000) || (v >= 520 && v <= 1710) || wx_index((uint32_t)v) >= 0)) return 1;
    r.set.presets[n - R_I_PRESET0] = (uint32_t)v;
    bump();
    save_later(now);
  } else {
    return 4;
  }
done:
  if (r.set.factory) {
    r.set.factory = 0;
    elc_net_set_desc(r.generation, false);
    save_later(now);
  }
  return 0;
}

static void media(uint8_t action, uint8_t value, uint32_t now) {
  uint32_t k, lo, hi, g;
  int8_t cur;
  uint8_t i, n, stored[R_PRESETS];
  if (!r.set.on) return;
  switch (action) {
    case R_MEDIA_NEXT:
    case R_MEDIA_SEEK_UP: seek(1, now); break;
    case R_MEDIA_PREV:
    case R_MEDIA_SEEK_DOWN: seek(-1, now); break;
    case R_MEDIA_TUNE_UP:
    case R_MEDIA_TUNE_DOWN:
      if (r.set.band == WX) {  // channel by channel, round the 7
        i = (uint8_t)wx_index(r.set.khz[WX]);
        i = (uint8_t)((i + (action == R_MEDIA_TUNE_UP ? 1u : WX_CHANNELS - 1u)) % WX_CHANNELS);
        r.scan = SCAN_NONE;
        tune_to(k_wx[i], now);
        break;
      }
      g = grid(r.set.band);
      lo = band_lo(r.set.band);
      hi = band_hi(r.set.band);
      k = r.set.khz[r.set.band];
      if (action == R_MEDIA_TUNE_UP) k = k + g > hi ? lo : k + g;  // wraps round the band
      else k = k < lo + g ? hi : k - g;
      tune_to(k, now);
      break;
    case R_MEDIA_PRESET_NEXT:
    case R_MEDIA_PRESET_PREV:
      for (i = n = 0; i < R_PRESETS; i++)
        if (r.set.presets[i]) stored[n++] = i;
      if (!n) break;
      cur = preset_index();
      if (cur < 0) {
        i = action == R_MEDIA_PRESET_NEXT ? stored[0] : stored[n - 1];
      } else {
        for (i = 0; i < n && stored[i] != (uint8_t)cur; i++) {
        }
        if (i == n) i = 0;
        i = action == R_MEDIA_PRESET_NEXT ? stored[(i + 1) % n] : stored[(i + n - 1) % n];
      }
      recall(i, now);
      break;
    case R_MEDIA_PRESET_RECALL:
      if (value >= 1 && value <= R_PRESETS && r.set.presets[value - 1]) recall((uint8_t)(value - 1), now);
      break;
    case R_MEDIA_PRESET_STORE:
      if (value >= 1 && value <= R_PRESETS) {
        i = (uint8_t)(value - 1);
      } else {
        for (i = 0; i < R_PRESETS && r.set.presets[i]; i++) {
        }
        if (i == R_PRESETS) i = r.set.order[0];  // none free: the oldest stored
      }
      set_item(R_I_STORE, i, now);
      mark((uint8_t)(R_I_PRESET0 + i));
      break;
    case R_MEDIA_TOGGLE: r.muted = !r.muted; break;
    case R_MEDIA_PLAY: r.muted = false; break;
    case R_MEDIA_PAUSE: r.muted = true; break;
    default: break;
  }
}

// ---- NOW PLAYING

static bool send_now(uint32_t now) {
  static elc_writer w;
  char l1[33];
  uint8_t n1 = 0, n2, i, flags = 0, bars = 0;
  uint16_t crc;
  const char *ps = radio_ps(), *rt = radio_rt();
  const int8_t pi = preset_index();
  if (r.scan == SCAN_BEST) {
    strcpy(l1, "Finding weather");
    n1 = (uint8_t)strlen(l1);
  } else if (seeking()) {
    strcpy(l1, r.seek_dir < 0 || r.scan == SCAN_DOWN ? "Seeking down" : "Seeking up");
    n1 = (uint8_t)strlen(l1);
  } else {
    radio_fmt_khz(r.set.khz[r.set.band], l1);
    n1 = (uint8_t)strlen(l1);
    if (ps[0]) {
      l1[n1++] = ' ';
      l1[n1++] = ' ';
      for (i = 0; ps[i] && n1 < 32; i++) l1[n1++] = ps[i];
    }
  }
  n2 = (uint8_t)strlen(rt);
  if (n2 > 64) n2 = 64;
  if (stereo_now()) flags |= 1;
  if (ps[0]) flags |= 2;
  if (r.muted) flags |= 4;
  if (seeking()) flags |= 8;
  if (signal_now() > 10) bars = (uint8_t)((signal_now() - 10u) / 9u);
  if (bars > 5) bars = 5;
  elc_w_init(&w);
  elc_w_u8(&w, R_AUDIO_NOW);
  elc_w_u8(&w, R_SRC_RADIO);
  elc_w_u8(&w, flags);
  elc_w_u8(&w, (uint8_t)(pi + 1));
  elc_w_u8(&w, bars);
  elc_w_u8(&w, n1);
  for (i = 0; i < n1; i++) elc_w_u8(&w, (uint8_t)l1[i]);
  elc_w_u8(&w, n2);
  for (i = 0; i < n2; i++) elc_w_u8(&w, (uint8_t)rt[i]);
  // the lines: a change goes out at once, flags / preset / signal with the 2 s repeat
  crc = elc_ch_crc16(w.b + 5, (uint8_t)(w.n - 5));
  if (crc == r.now_crc && now - r.now_at < NOW_MS) return true;
  if (!elc_net_send(ELC_CH_AUDIO_CMD, &w)) return false;
  r.now_crc = crc;
  r.now_at = now;
  return true;
}

// ---- in

void radio_frame(const elc_frame *f, uint32_t now) {
  if (r.sink && f->id == ELC_ID_HEARTBEAT + r.sink) r.sink_hb_at = now ? now : 1;
}

void radio_transfer(uint16_t base, uint8_t src, const uint8_t *p, uint8_t n, uint8_t total, uint32_t now) {
  const uint8_t op = p[0];
  bool chosen;
  (void)total;
  if (base == ELC_CH_NET) {
    if (op == ELC_NET_ANNOUNCE && n >= 3 && p[2] == ELC_TYPE_SINK && r.sink != src) {
      r.sink = src;  // the audio card (or a DevKit bridge as the sink)
      r.sink_hb_at = now ? now : 1;
      r.rail = 0;
      update_rail(now);
    } else if (op == ELC_NET_RAIL && n >= 4 && src == r.sink) {
      if (p[3] == 1 && r.rail) {
        r.rail = 2;  // granted: the RET buffer goes on (poll)
      } else if (p[3] == 2) {
        r.rail = 0;  // withdrawn or denied: off within 10 ms, ask again later
        r.rail_retry = now + RAIL_RETRY_MS;
      }
    }
  } else if (base == ELC_CH_UI) {
    if (op == ELC_UI_SET && n >= 7) {
      const uint8_t res = set_item(p[2], (int32_t)elc_get32(p + 3), now);
      mark(p[2]);
      result(p[2], res, src);
    } else if (op == ELC_UI_VIEW && n >= 3) {
      r.view_group = p[2];
      r.view_at = now;
    }
  } else if (base == ELC_CH_AUDIO_CMD) {
    if (op == R_AUDIO_STATUS && n >= 3) {
      r.sink_muted = (p[2] & 1) != 0;
      if (n >= 8 && src == r.sink) {  // the sink names the source: is it this radio?
        chosen = p[6] == R_SRC_RADIO && p[7] == r.node;
        if (chosen != r.source) {
          if (chosen && !r.set.on) set_on(1, now);  // choosing the radio turns it on
          r.source = chosen;
          r.now_crc = 0;
          update_rail(now);
        }
      }
    } else if (op == R_AUDIO_MEDIA && n >= 3 && p[1] == r.node) {
      media(p[2], n > 3 ? p[3] : 0, now);
    }
  } else if (base == ELC_CH_INPUT) {
    // the audio card acts on the media keys and forwards them as MEDIA; with none heard the radio takes them
    if (op == R_INPUT_KEY && n >= 3 && !r.sink && r.source && r.set.on &&
        (p[2] == R_G_CLICK || p[2] == R_G_REPEAT)) {
      if (p[1] == R_KEY_NEXT) seek(1, now);
      else if (p[1] == R_KEY_PREV) seek(-1, now);
      else if (p[1] == R_KEY_PLAY && p[2] == R_G_CLICK) r.muted = !r.muted;
    }
  } else if (base == ELC_CH_SYSTEM) {
    if (op == R_SYS_POWER && n >= 2) {
      if (p[1] == 1) {  // ignition off: save the station, mute, stop the tuner while the clocks still run
        r.ign_off = true;
        radio_save_now();
      } else if (p[1] == 2) {
        r.ign_off = false;
      }
    }
  }
}

void radio_describe(uint8_t what) {
  if (what & ELC_NET_Q_ITEMS) {
    r.items_next = 0;
    r.dirty = ALL_VALUES;
  }
}

// ---- time

static void tuner(uint32_t now) {
  const bool clocks = sink_alive(now);
  const bool want = r.set.on && clocks && !r.ign_off;
  const uint8_t st = si_state();
  si_event ev;
  uint8_t k;
  if (want) {
    if (st == SI_OFF) {
      r.tuner_band = r.set.band;
      r.tuner_region = r.set.region;
      r.seek_dir = 0;
      r.scan = SCAN_NONE;
      r.scan_due = r.set.band == WX && !r.wx_keep;
      r.wx_keep = false;
      si_start(r.set.band, r.set.region, r.set.khz[r.set.band], r.set.rssi_min, r.set.snr_min, true, now);
    } else if (st == SI_FAILED) {
      if (now - r.tuner_fail_at >= RETRY_TUNER_MS) si_stop(false);
    } else if (r.tuner_band != r.set.band || r.tuner_region != r.set.region) {
      si_stop(true);  // starts again in the new band / region next pass
    }
  } else if (st != SI_OFF) {
    si_stop(clocks);
    r.seek_dir = 0;
    r.rssi = 0;
    r.stereo = false;
    rds_clear();
  }
  si_mute(r.muted || r.sink_muted || r.ign_off || r.rail != 2 || r.scan != SCAN_NONE);

  for (k = 0; k < 4 && si_poll(now, &ev); k++) {
    if (ev.what == SI_EV_TUNED && r.scan != SCAN_NONE) {
      r.rssi = ev.rssi;
      r.snr = ev.snr;
      scan_step(&ev, now);
    } else if (ev.what == SI_EV_TUNED) {
      if (r.seek_dir) save_later(now);
      r.seek_dir = 0;
      if (r.tuner_band == r.set.band) r.set.khz[r.set.band] = ev.khz;
      r.rssi = ev.rssi;
      r.snr = ev.snr;
      mark(R_I_FREQ);
      mark(R_I_SIGNAL);
      mark(R_I_STEREO);
      mark(R_I_STATION);
      mark(R_I_TEXT);
    } else if (ev.what == SI_EV_RSQ) {
      r.rssi = ev.rssi;
      r.snr = ev.snr;
      if (ev.stereo != r.stereo) {
        r.stereo = ev.stereo;
        mark(R_I_STEREO);
      }
    } else if (ev.what == SI_EV_RDS) {
      rds_group(&r.rds, ev.blocks, ev.ble);
      if (rds_take_changed(&r.rds)) {
        mark(R_I_STATION);
        mark(R_I_TEXT);
      }
    } else if (ev.what == SI_EV_FAILED) {
      r.tuner_fail_at = now;
      r.seek_dir = 0;
      r.scan = SCAN_NONE;
      r.rssi = 0;
      r.stereo = false;
      rds_clear();
    }
  }
}

static void scan_if_due(uint32_t now) {
  if (r.scan_due && r.set.band == WX && r.tuner_band == WX && tuner_live() && r.scan == SCAN_NONE)
    scan_start(SCAN_BEST, now);
}

static void send_pending(uint32_t now) {
  static elc_writer w;
  uint8_t i;
  if (r.rail_out != 0xFF && r.sink) {
    elc_w_init(&w);
    elc_w_u8(&w, ELC_NET_RAIL);
    elc_w_u8(&w, r.sink);
    elc_w_u8(&w, r.slot);
    elc_w_u8(&w, r.rail_out);
    elc_w_u16(&w, RAIL_RATE10);
    if (!elc_net_send(ELC_CH_NET, &w)) return;
    r.rail_out = 0xFF;
  }
  while (r.items_next < R_ITEMS) {
    if (!send_item(r.items_next)) return;
    r.items_next++;
  }
  for (i = 0; i < R_ITEMS && r.dirty; i++) {
    if (!(r.dirty & (1UL << i))) continue;
    if (!send_value(i)) return;
    r.dirty &= ~(1UL << i);
  }
  while (r.nresults) {
    elc_w_init(&w);
    elc_ui_encode_result(r.results[0].item, r.results[0].result, r.results[0].asker, &w);
    if (!elc_net_send(ELC_CH_UI, &w)) return;
    r.nresults--;
    memmove(&r.results[0], &r.results[1], sizeof(result_t) * r.nresults);
  }
  if (r.source && r.set.on) send_now(now);
}

void radio_poll(uint32_t now) {
  bool on;
  if (!r.node) return;
  // the rail: the audio card's heartbeat gone means RET off at once; ask again once it is back
  if (r.rail == 2 && !sink_alive(now)) {
    r.rail = 0;
    r.rail_retry = now + RAIL_RETRY_MS;
  }
  update_rail(now);
  on = r.rail == 2;
  if (on != r.ret_on) {
    r.ret_on = on;
    if (r.cfg.ret_enable) r.cfg.ret_enable(on);
  }
  tuner(now);
  scan_if_due(now);
  // live readouts while the page is open
  if (r.view_group != ELC_UI_TOP && now - r.view_at < VIEW_MS && now - r.live_at >= 1000u) {
    r.live_at = now;
    mark(R_I_SIGNAL);
    mark(R_I_STEREO);
  }
  send_pending(now);
  if (r.save_due && now - r.save_at >= SAVE_MS) radio_save_now();
}

// ---- start

void radio_init(const radio_cfg *cfg, uint32_t now) {
  uint8_t b[R_SETTINGS_SIZE];
  (void)now;
  memset(&r, 0, sizeof(r));
  r.cfg = *cfg;
  r.rail_out = 0xFF;
  r.items_next = R_ITEMS;
  r.view_group = ELC_UI_TOP;
  r.generation = 1;
  rds_reset(&r.rds);
  defaults();
  if (r.cfg.load) {
    r.cfg.load(b, R_SETTINGS_SIZE);
    if (!decode(b)) defaults();
  }
  if (r.cfg.ret_enable) r.cfg.ret_enable(false);
}

void radio_set_node(uint8_t node, uint8_t slot) {
  r.node = node;
  r.slot = slot;
  elc_net_set_desc(r.generation, r.set.factory != 0);
}

bool radio_led_tuned(uint32_t now) {
  const uint8_t st = si_state();
  if (st == SI_OFF || st == SI_FAILED) return false;
  if (st == SI_READY && !seeking()) return true;
  return (now / 125u) & 1u;
}

bool radio_led_stereo(void) { return stereo_now() || radio_ps()[0]; }

uint32_t radio_khz(void) { return r.set.khz[r.set.band]; }
uint8_t radio_band(void) { return r.set.band; }
bool radio_is_source(void) { return r.source; }
uint8_t radio_rail(void) { return r.rail; }
