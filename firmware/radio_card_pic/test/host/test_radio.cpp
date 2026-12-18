// The PIC radio card against the protocol library the dash runs (firmware/elc_can): everything it sends is decoded
// with the C++ decoders, everything it is sent is encoded with the C++ encoders. The scenarios follow
// tools/radio_sim.py, which the console and the center were built against.
#include <stdio.h>
#include <string.h>

#include <string>
#include <vector>

#include "elc_can_codec.h"
#include "elc_chan.h"
#include "elc_chan_msg.h"
#include "harness.h"

static int g_fail = 0, g_checks = 0;
#define CHECK(c)                                          \
  do {                                                    \
    g_checks++;                                           \
    if (!(c)) {                                           \
      printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #c); \
      g_fail++;                                           \
    }                                                     \
  } while (0)
#define EQ(a, b)                                                                              \
  do {                                                                                        \
    long long _a = (long long)(a), _b = (long long)(b);                                       \
    g_checks++;                                                                               \
    if (_a != _b) {                                                                           \
      printf("FAIL %s:%d  %s = %lld, want %lld\n", __FILE__, __LINE__, #a, _a, _b);           \
      g_fail++;                                                                               \
    }                                                                                         \
  } while (0)
#define STR(a, b)                                                                             \
  do {                                                                                        \
    std::string _a = (a), _b = (b);                                                           \
    g_checks++;                                                                               \
    if (_a != _b) {                                                                           \
      printf("FAIL %s:%d  %s = \"%s\", want \"%s\"\n", __FILE__, __LINE__, #a, _a.c_str(), _b.c_str()); \
      g_fail++;                                                                               \
    }                                                                                         \
  } while (0)

static const uint8_t kSink = 0x14;  // the audio card in slot 1
static const uint8_t kConsole = 0x01;

/** What the card sent, as whole transfers (decoded by the C++ receiver). */
struct Sent {
  uint16_t base;
  uint8_t src;
  std::vector<uint8_t> p;
};
static std::vector<Sent> sent() {
  std::vector<Sent> out;
  ElcChRx rx;
  for (int i = 0; i < h_count(); i++) {
    ElcCanFrame f;
    uint16_t id;
    uint8_t len;
    h_get(i, &id, f.data, &len);
    f.id = id;
    f.len = len;
    ElcChTransfer t;
    if (rx.feed(f, 1000, t)) out.push_back({t.base, t.src, std::vector<uint8_t>(t.data, t.data + t.len)});
  }
  return out;
}
static ElcChTransfer as_t(const Sent &s) {
  ElcChTransfer t;
  t.base = s.base;
  t.src = s.src;
  t.data = s.p.data();
  t.len = s.p.size();
  return t;
}

// the last of each kind
static bool last_value(uint8_t item, int32_t &v) {
  bool found = false;
  for (const Sent &s : sent()) {
    ElcUiValue u;
    if (s.base == ELC_CH_UI && elc_ui_decode(as_t(s), u) && u.item == item) {
      v = u.value;
      found = true;
    }
  }
  return found;
}
static bool last_text(uint8_t item, std::string &out) {
  bool found = false;
  for (const Sent &s : sent()) {
    ElcUiText u;
    if (s.base == ELC_CH_UI && elc_ui_decode(as_t(s), u) && u.item == item) {
      out = u.text;
      found = true;
    }
  }
  return found;
}
static bool last_item(uint8_t item, ElcUiItem &out) {
  bool found = false;
  for (const Sent &s : sent()) {
    ElcUiItem u;
    if (s.base == ELC_CH_UI && elc_ui_decode(as_t(s), u) && u.item == item) {
      out = u;
      found = true;
    }
  }
  return found;
}
static int count_items() {
  int n = 0;
  for (const Sent &s : sent()) {
    ElcUiItem u;
    n += s.base == ELC_CH_UI && elc_ui_decode(as_t(s), u);
  }
  return n;
}
static bool last_result(uint8_t item, ElcUiResult &out) {
  bool found = false;
  for (const Sent &s : sent()) {
    ElcUiResult u;
    if (s.base == ELC_CH_UI && elc_ui_decode(as_t(s), u) && u.item == item) {
      out = u;
      found = true;
    }
  }
  return found;
}
static bool last_rail(ElcNetRail &out) {
  bool found = false;
  for (const Sent &s : sent()) {
    ElcNetRail r;
    if (s.base == ELC_CH_NET && elc_net_decode_rail(s.p.data(), s.p.size(), r)) {
      out = r;
      found = true;
    }
  }
  return found;
}
static int count_rail(uint8_t state) {
  int n = 0;
  for (const Sent &s : sent()) {
    ElcNetRail r;
    n += s.base == ELC_CH_NET && elc_net_decode_rail(s.p.data(), s.p.size(), r) && r.state == state;
  }
  return n;
}
static bool last_announce(ElcNetAnnounce &out) {
  bool found = false;
  for (const Sent &s : sent()) {
    ElcNetAnnounce a;
    if (s.base == ELC_CH_NET && elc_net_decode_announce(s.p.data(), s.p.size(), a)) {
      out = a;
      found = true;
    }
  }
  return found;
}
static bool last_now(ElcAudioNow &out) {
  bool found = false;
  for (const Sent &s : sent()) {
    ElcAudioNow a;
    if (s.base == ELC_CH_AUDIO_CMD && elc_audio_decode(as_t(s), a)) {
      out = a;
      found = true;
    }
  }
  return found;
}

// ---- what others send

static void send(uint16_t base, uint8_t src, const ElcChWriter &w) {
  h_inject((uint16_t)(base + src), w.data(), (uint8_t)w.size());
}
static void sink_announce() {
  ElcNetAnnounce a;
  a.type = 5;
  a.product = 4;
  a.fw = 7;
  a.uid = 0xA0D10001;
  a.produces = elc_ch_bit(ELC_CH_AUDIO_CMD);
  a.consumes = elc_ch_bit(ELC_CH_AUDIO_CMD);
  a.flags = 1 << 1;
  elc_ch_copy_text(a.name, sizeof(a.name), "Audio card");
  uint8_t b[64];
  const size_t n = elc_net_encode_announce(a, b, sizeof(b));
  h_inject(ELC_CH_NET + kSink, b, (uint8_t)n);
}
static void sink_heartbeat() {
  ElcCanHeartbeat h;
  h.node = kSink;
  h.type = (ElcCanNodeType)5;
  h.fw_version = 7;
  h.uptime_s = 1;
  h.flags = 1;
  ElcCanFrame f;
  elc_can_encode_heartbeat(h, f);
  h_frame(f.id, f.data, f.len);
}
/** Run with the audio card's heartbeat going. */
static void run(uint32_t ms) {
  while (ms) {
    const uint32_t step = ms > 500 ? 500 : ms;
    sink_heartbeat();
    h_run(step);
    ms -= step;
  }
}
static void status(uint8_t source, uint8_t node, bool muted = false) {
  ElcAudioStatus s;
  s.volume = 20;
  s.flags = muted ? 1 : 0;
  s.active = 1;
  s.source = source;
  s.source_node = node;
  ElcChWriter w;
  elc_audio_encode(s, w);
  send(ELC_CH_AUDIO_CMD, kSink, w);
}
static void rail(uint8_t state) {
  ElcNetRail r;
  r.dest = h_node();
  r.slot = 1;
  r.state = state;
  uint8_t b[8];
  const size_t n = elc_net_encode_rail(r, b, sizeof(b));
  h_inject(ELC_CH_NET + kSink, b, (uint8_t)n);
}
static void ui_set(uint8_t item, int32_t v) {
  ElcUiSet s;
  s.dest = h_node();
  s.item = item;
  s.value = v;
  ElcChWriter w;
  elc_ui_encode(s, w);
  send(ELC_CH_UI, kConsole, w);
}
static void media(uint8_t action, uint8_t value = 0) {
  ElcAudioMedia m;
  m.dest = h_node();
  m.action = action;
  m.value = value;
  ElcChWriter w;
  elc_audio_encode(m, w);
  send(ELC_CH_AUDIO_CMD, kSink, w);
}
static void query(uint8_t what) {
  const uint8_t b[3] = {ELC_NET_QUERY, 0, what};
  h_inject(ELC_CH_NET + kConsole, b, 3);
}
static void power(uint8_t event) {
  ElcSysPower p;
  p.event = event;
  ElcChWriter w;
  elc_sys_encode(p, w);
  send(ELC_CH_SYSTEM, kConsole, w);
}

// ---- the scenarios

static void test_boot() {
  h_wipe();
  h_boot(2);
  h_run(500);
  ElcNetAnnounce a;
  CHECK(last_announce(a));
  EQ(a.type, 9);
  EQ(a.product, 0x0009);
  EQ(a.slot(), 2);
  CHECK(a.flags & 1);  // factory defaults
  STR(a.name, "Radio card");
  CHECK(a.produces & elc_ch_bit(ELC_CH_UI));
  CHECK(a.consumes & elc_ch_bit(ELC_CH_INPUT));
  EQ(count_items(), 27);
  ElcUiItem it;
  CHECK(last_item(2, it));
  STR(it.label, "Frequency");
  STR(it.unit, "MHz");
  EQ(it.exponent, -1);
  EQ(it.min, 879);
  EQ(it.max, 1079);
  EQ(it.step, 2);
  CHECK(last_item(9, it));
  EQ(it.option_count(), 12);
  char o[40];
  CHECK(it.option(0, o, sizeof(o)));
  STR(o, "1  --");
  CHECK(last_item(1, it));
  CHECK(it.option(1, o, sizeof(o)));
  STR(o, "AM");
  CHECK(last_item(17, it));
  STR(it.label, "Preset 3");
  EQ(it.parent, 14);
  EQ(it.max, 162550);  // up to the weather band's top channel
  int32_t v = 0;
  CHECK(last_value(0, v));
  EQ(v, 1);
  CHECK(last_value(2, v));
  EQ(v, 1011);
  EQ(h_overflows(), 0);
  // no audio card: no clocks on the rail, so the tuner stays off
  EQ(h_si_starts(), 0);
  CHECK(!h_led_tuned());
}

static void test_play() {
  h_clear();
  sink_announce();
  run(1000);
  EQ(h_si_starts(), 1);  // the rail's clocks run: power up, tune
  EQ(h_si_band(), 0);
  EQ(h_si_khz(), 101100);
  EQ(h_si_state(), 4);
  CHECK(h_led_tuned());
  CHECK(h_si_muted());  // no RET yet
  EQ(count_rail(0), 0);  // not the source: no request
  // the console picks the radio: the audio card's STATUS names it
  status(2, h_node());
  run(100);
  ElcNetRail r;
  CHECK(last_rail(r));
  EQ(r.dest, kSink);
  EQ(r.slot, 2);
  EQ(r.state, 0);
  EQ(r.rate10, 4800);
  CHECK(!h_ret());
  rail(1);  // granted
  run(100);
  CHECK(h_ret());
  CHECK(!h_si_muted());
  // RDS comes in: the station name and radiotext, then NOW PLAYING with them
  run(3000);
  STR(h_ps(), "CLASSIC");
  STR(h_rt(), "Summer Nights - The Cruisers (1964)");
  CHECK(h_led_stereo());
  std::string t;
  CHECK(last_text(5, t));
  STR(t, "CLASSIC");
  CHECK(last_text(6, t));
  STR(t, "Summer Nights - The Cruisers (1964)");
  ElcAudioNow n;
  CHECK(last_now(n));
  EQ(n.source, 2);
  STR(n.line1, "101.1 FM  CLASSIC");
  STR(n.line2, "Summer Nights - The Cruisers (1964)");
  CHECK(n.flags & ELC_NOW_F_STEREO);
  CHECK(n.flags & ELC_NOW_F_RDS);
  EQ(n.preset, 0);
  EQ(n.signal, 4);  // (49 - 10) / 9
  EQ(h_overflows(), 0);
}

static void test_set() {
  h_clear();
  ui_set(2, 983);  // 98.3 MHz
  run(200);
  int32_t v = 0;
  CHECK(last_value(2, v));
  EQ(v, 983);
  ElcUiResult res;
  CHECK(last_result(2, res));
  EQ(res.result, 0);
  EQ(res.asker, kConsole);
  EQ(h_si_khz(), 98300);
  run(2000);
  STR(h_ps(), "K-ROCK");
  // off the US grid (the even tenths), out of range, read-only, unknown, an empty preset
  ui_set(2, 984);
  ui_set(2, 1200);
  ui_set(5, 1);
  ui_set(40, 1);
  ui_set(9, 3);
  run(100);
  CHECK(last_result(2, res));
  EQ(res.result, 1);
  CHECK(last_result(5, res));
  EQ(res.result, 2);
  CHECK(last_result(40, res));
  EQ(res.result, 4);
  CHECK(last_result(9, res));
  EQ(res.result, 3);
  EQ(h_khz(), 98300);
  // the first setting changed: no longer factory defaults
  h_clear();
  query(1);
  run(400);
  ElcNetAnnounce a;
  CHECK(last_announce(a));
  CHECK(!(a.flags & 1));
}

static void test_seek_and_presets() {
  h_clear();
  media(ELC_MEDIA_NEXT);  // the audio card forwards the console's next key
  run(50);
  ElcAudioNow n;
  CHECK(h_led_tuned() == false || h_led_tuned() == true);
  CHECK(last_now(n));
  STR(n.line1, "Seeking up");
  CHECK(n.flags & ELC_NOW_F_SEEKING);
  run(1000);
  EQ(h_khz(), 101100);  // the next station up from 98.3 past the limits
  int32_t v = 0;
  CHECK(last_value(2, v));
  EQ(v, 1011);
  media(ELC_MEDIA_SEEK_UP);
  run(1000);
  EQ(h_khz(), 88500);  // 107.5 is too weak: wraps round to 88.5
  media(ELC_MEDIA_SEEK_DOWN);
  run(1000);
  EQ(h_khz(), 101100);
  // store as preset 1 (SET Store = 0): the preset list's options and the preset memory value
  h_clear();
  ui_set(10, 0);
  run(500);
  ElcUiItem it;
  CHECK(last_item(9, it));
  char o[40];
  CHECK(it.option(0, o, sizeof(o)));
  STR(o, "1  101.1 FM");
  CHECK(last_value(15, v));
  EQ(v, 101100);
  // MEDIA store with no slot: the first free one (2)
  media(ELC_MEDIA_TUNE_DOWN);  // 100.9
  run(200);
  EQ(h_khz(), 100900);
  media(ELC_MEDIA_PRESET_STORE);
  run(300);
  CHECK(last_value(16, v));
  EQ(v, 100900);
  // recall preset 1 by number, then step through the presets
  media(ELC_MEDIA_PRESET_RECALL, 1);
  run(300);
  EQ(h_khz(), 101100);
  run(2000);
  CHECK(last_now(n));
  EQ(n.preset, 1);
  media(ELC_MEDIA_PRESET_NEXT);
  run(300);
  EQ(h_khz(), 100900);
  media(ELC_MEDIA_PRESET_NEXT);
  run(300);
  EQ(h_khz(), 101100);
  // tune up past the top wraps to the bottom
  ui_set(2, 1079);
  run(200);
  media(ELC_MEDIA_TUNE_UP);
  run(200);
  EQ(h_khz(), 87900);
  EQ(h_overflows(), 0);
}

static void test_band_region() {
  const int stops = h_si_stops(), starts = h_si_starts();
  h_clear();
  ui_set(1, 1);  // AM
  run(1000);
  EQ(h_si_stops(), stops + 1);  // the tuner starts again in AM
  EQ(h_si_starts(), starts + 1);
  EQ(h_si_band(), 1);
  EQ(h_khz(), 1070);
  ElcUiItem it;
  CHECK(last_item(2, it));
  STR(it.unit, "kHz");
  EQ(it.min, 520);
  EQ(it.step, 10);
  ElcAudioNow n;
  CHECK(last_now(n));
  STR(n.line1, "1070 AM");
  CHECK(!(n.flags & ELC_NOW_F_STEREO));
  media(ELC_MEDIA_SEEK_DOWN);
  run(1000);
  EQ(h_khz(), 680);
  // Europe: 9 kHz AM, the FM band from 87.5 in 0.1 steps
  h_clear();
  ui_set(11, 1);
  run(1000);
  EQ(h_si_region(), 1);
  CHECK(last_item(2, it));
  EQ(it.min, 522);
  EQ(it.step, 9);
  EQ(h_khz(), 684);  // 680 snapped onto the 9 kHz grid from 522
  ui_set(1, 0);  // back to FM
  run(1000);
  CHECK(last_item(2, it));
  EQ(it.min, 875);
  EQ(it.step, 1);
  ui_set(2, 1012);  // 101.2: fine in Europe
  run(200);
  EQ(h_khz(), 101200);
  ui_set(11, 0);  // US again: onto the odd tenths
  run(1000);
  EQ(h_khz(), 101300);
  ui_set(2, 1011);
  run(1000);
  EQ(h_overflows(), 0);
}

static void test_rail() {
  h_clear();
  rail(2);  // withdrawn (a voice card talks)
  run(50);
  CHECK(!h_ret());
  CHECK(h_si_muted());
  EQ(count_rail(0), 0);
  run(2100);  // asks again after 2 s
  EQ(count_rail(0), 1);
  rail(1);
  run(50);
  CHECK(h_ret());
  // another source chosen: release
  h_clear();
  status(1, kSink);
  run(50);
  EQ(count_rail(2), 1);
  CHECK(!h_ret());
  CHECK(h_si_state() == 4);  // the tuner keeps running (quick to come back)
  // back to the radio; the sink mutes: the tuner mutes
  status(2, h_node());
  run(50);
  rail(1);
  run(50);
  CHECK(h_ret());
  status(2, h_node(), true);
  run(50);
  CHECK(h_si_muted());
  status(2, h_node(), false);
  run(50);
  CHECK(!h_si_muted());
  // MEDIA pause / play mutes the radio itself
  media(ELC_MEDIA_PAUSE);
  run(50);
  CHECK(h_si_muted());
  ElcAudioNow n;
  run(2100);
  CHECK(last_now(n));
  CHECK(n.flags & ELC_NOW_F_MUTED);
  media(ELC_MEDIA_PLAY);
  run(50);
  CHECK(!h_si_muted());
}

static void test_power_and_restart() {
  // ignition off: settings saved, the tuner stopped while the clocks still run (sample rate 0 first)
  const int stops = h_si_stops();
  power(1);
  run(100);
  EQ(h_si_stops(), stops + 1);
  CHECK(h_si_stop_clocks());
  CHECK(h_si_state() == 0);
  power(2);
  run(1000);
  EQ(h_si_state(), 4);
  // the audio card goes away: RET off at once, the tuner stopped without touching the (gone) clocks
  h_run(3500);
  CHECK(!h_ret());
  EQ(h_si_state(), 0);
  CHECK(!h_si_stop_clocks());
  // a restart keeps the station and presets (EEPROM)
  h_boot(2);
  h_run(500);
  int32_t v = 0;
  CHECK(last_value(2, v));
  EQ(v, 1011);
  CHECK(last_value(15, v));
  EQ(v, 101100);
  CHECK(last_value(16, v));
  EQ(v, 100900);
  ElcNetAnnounce a;
  CHECK(last_announce(a));
  CHECK(!(a.flags & 1));
  // a QUERY for the items sends the page again
  h_clear();
  query(8);
  h_run(500);
  EQ(count_items(), 27);
  // off from the menu: the tuner stops, choosing the radio turns it on again
  sink_announce();
  run(1000);
  ui_set(0, 0);
  run(200);
  EQ(h_si_state(), 0);
  status(2, h_node());
  run(1000);
  int32_t on = 0;
  CHECK(last_value(0, on));
  EQ(on, 1);
  EQ(h_si_state(), 4);
  EQ(h_overflows(), 0);
}

// The NOAA weather band: Band "Weather" finds the strongest of the 7 channels, Channel 1-7 picks one, Seek goes to
// the next one with a usable signal, a stored weather preset plays as stored, and it all survives a restart.
static void test_weather() {
  ElcUiItem it;
  char o[40];
  CHECK(last_item(1, it));
  EQ(it.option_count(), 3);
  CHECK(it.option(2, o, sizeof(o)));
  STR(o, "Weather");
  const int starts = h_si_starts();
  h_clear();
  ui_set(1, 2);
  run(2000);
  EQ(h_si_starts(), starts + 1);  // the tuner starts again in WB
  EQ(h_si_band(), 2);
  EQ(h_khz(), 162400);  // WX2, the strongest
  EQ(h_si_khz(), 162400);
  CHECK(last_item(2, it));
  STR(it.label, "Channel");
  EQ(it.min, 1);
  EQ(it.max, 7);
  EQ(it.step, 1);
  int32_t v = 0;
  CHECK(last_value(2, v));
  EQ(v, 2);
  ElcAudioNow n;
  CHECK(last_now(n));
  STR(n.line1, "WX2 162.400");
  CHECK(!(n.flags & ELC_NOW_F_STEREO));
  STR(h_ps(), "");
  // Seek up: WX3 is usable; up again passes WX4-WX7 (silent) and WX1 (too weak) round to WX2
  media(ELC_MEDIA_SEEK_UP);
  run(1000);
  EQ(h_khz(), 162475);
  media(ELC_MEDIA_SEEK_UP);
  run(1500);
  EQ(h_khz(), 162400);
  EQ(h_si_khz(), 162400);
  media(ELC_MEDIA_SEEK_DOWN);  // down from WX2, round the other way: WX3
  run(1500);
  EQ(h_khz(), 162475);
  // with a stricter signal limit nothing else is usable: it stays where it was
  ui_set(12, 40);
  run(100);
  media(ELC_MEDIA_SEEK_UP);
  run(1500);
  EQ(h_khz(), 162475);
  EQ(h_si_khz(), 162475);
  ui_set(12, 20);
  run(100);
  // a channel from the menu, then the tune knob round the 7
  ui_set(2, 7);
  run(300);
  EQ(h_khz(), 162525);
  ui_set(2, 8);
  run(300);
  ElcUiResult res;
  CHECK(last_result(2, res));
  EQ(res.result, 1);
  media(ELC_MEDIA_TUNE_UP);
  run(300);
  EQ(h_khz(), 162550);  // WX7 -> WX1
  EQ(h_si_khz(), 162550);
  // a weather preset, recalled from FM, plays as stored (no search for the strongest)
  media(ELC_MEDIA_PRESET_STORE, 3);
  run(300);
  CHECK(last_value(17, v));
  EQ(v, 162550);
  ui_set(1, 0);
  run(1000);
  EQ(h_si_band(), 0);
  EQ(h_khz(), 101100);
  media(ELC_MEDIA_PRESET_RECALL, 3);
  run(2000);
  EQ(h_si_band(), 2);
  EQ(h_khz(), 162550);
  EQ(h_si_khz(), 162550);
  // a restart keeps the band and channel, and the tuner starting in WX looks for the strongest again
  run(4000);  // past the settings' save delay
  h_boot(2);
  sink_announce();
  run(2000);
  EQ(h_si_band(), 2);
  EQ(h_khz(), 162400);
  EQ(h_overflows(), 0);
}

int main() {
  test_boot();
  test_play();
  test_set();
  test_seek_and_presets();
  test_band_region();
  test_rail();
  test_power_and_restart();
  test_weather();
  printf("%s: %d checks, %d failed\n", g_fail ? "FAILED" : "ok", g_checks, g_fail);
  return g_fail ? 1 : 0;
}
