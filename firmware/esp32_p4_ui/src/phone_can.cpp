#include "phone_can.h"

#include <lvgl.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

#include <elc_fonts.h>
#include <elc_gauges.h>
#include <media_can.h>
#include <p4_screen.h>
#include <ui_menu.h>
#include <ui_theme.h>

#include "gauges/armour.h"
#include "gauges/leds.h"
#include "gauges/skin.h"

#if defined(ARDUINO)
#include <Arduino.h>
#else
extern "C" uint32_t millis(void);
#endif


namespace {

constexpr uint32_t kStaleMs = 3000;  // the bridge sends status every second: three missed = gone

bool (*s_send)(const ElcCanFrame &) = nullptr;
uint8_t s_node = 0;

// ---- bridge state (one bridge expected; the newest status wins)
ElcCanBridgeSeen s_bridges;
ElcCanPhoneStatus s_st;
uint32_t s_st_ms = 0;
bool s_have = false;
uint8_t s_slot = 0;
ElcCanPhoneTextDecoder s_paired[ELC_CAN_PHONE_MAX_PAIRED] = {  // paired names: kind 0x10 + i
    ElcCanPhoneTextDecoder(ELC_CAN_PHONE_TEXT_PAIRED + 0), ElcCanPhoneTextDecoder(ELC_CAN_PHONE_TEXT_PAIRED + 1),
    ElcCanPhoneTextDecoder(ELC_CAN_PHONE_TEXT_PAIRED + 2), ElcCanPhoneTextDecoder(ELC_CAN_PHONE_TEXT_PAIRED + 3),
    ElcCanPhoneTextDecoder(ELC_CAN_PHONE_TEXT_PAIRED + 4), ElcCanPhoneTextDecoder(ELC_CAN_PHONE_TEXT_PAIRED + 5),
    ElcCanPhoneTextDecoder(ELC_CAN_PHONE_TEXT_PAIRED + 6), ElcCanPhoneTextDecoder(ELC_CAN_PHONE_TEXT_PAIRED + 7)};
static_assert(ELC_CAN_PHONE_MAX_PAIRED == 8, "one decoder per paired phone");
uint8_t s_pair_left = 255;  // pairing window seconds left (PHONE_PAIRING)
ElcCanPhoneTextDecoder s_caller(ELC_CAN_PHONE_TEXT_CALLER);
ElcCanPhoneTextDecoder s_name(ELC_CAN_PHONE_TEXT_CONNECTED);
ElcCanPhoneTextDecoder s_pair_name(ELC_CAN_PHONE_TEXT_PAIRING);
uint32_t s_pair_name_ms = 0;
uint32_t s_confirm_since_ms = 0;  // when CONFIRM last came on: an older pairing name is from another phone
uint32_t s_passkey = 0;
uint32_t s_passkey_ms = 0;
bool s_have_passkey = false;

// ---- bench demo: synthetic bridge frames, fed locally; real bridge frames are ignored meanwhile
enum class Demo : uint8_t { Off, Idle, Discover, Incoming, Active, Waiting, Held, Pair };
Demo s_demo = Demo::Off;
bool s_demo_muted = false, s_demo_on_phone = false;
uint8_t s_demo_conn = 0;  // connected index in the demo's paired list (ELC_CAN_PHONE_NONE = none)
bool s_demo_feeding = false;
uint32_t s_demo_start_ms = 0, s_demo_sent_ms = 0;

bool heard(uint32_t now) { return s_have && now - s_st_ms < kStaleMs; }

bool ingest(const ElcCanFrame &f) {
  const uint32_t now = millis();
  ElcCanPhoneStatus st;
  uint8_t slot = 0;
  if (elc_can_decode_phone_status(f, &slot, st)) {
    s_slot = slot;
    const bool was_confirm = heard(now) && (s_st.flags & ELC_CAN_PHONE_CONFIRM);
    if ((st.flags & ELC_CAN_PHONE_CONFIRM) && !was_confirm) {
      s_confirm_since_ms = now;
    }
    s_st = st;
    s_st_ms = now;
    s_have = true;
    return true;
  }
  uint32_t key = 0;
  uint8_t left = 255;
  if (elc_can_decode_phone_pairing(f, nullptr, &key, &left)) {
    s_pair_left = left;
    s_passkey = key;
    s_passkey_ms = now;
    s_have_passkey = true;
    return true;
  }
  const int text_slot = elc_can_slot_of(f.id);
  if (text_slot < 0 || f.id != elc_can_slot_id((uint8_t)text_slot, ELC_CAN_AUDIO_MSG_PHONE_TEXT)) {
    return false;
  }
  // Each decoder takes only its own kind.
  if (s_pair_name.feed(f)) s_pair_name_ms = now;
  s_caller.feed(f);
  s_name.feed(f);
  for (ElcCanPhoneTextDecoder &d : s_paired) d.feed(f);
  return true;
}

// ---------------------------------------------------------------- demo
const char *const kDemoPaired[] = {"Robert's iPhone", "Work Galaxy S23"};

void demo_feed(uint32_t now) {
  ElcCanPhoneStatus st;
  const bool conn = s_demo_conn != ELC_CAN_PHONE_NONE;
  st.flags = conn ? (ELC_CAN_PHONE_CONNECTED | ELC_CAN_PHONE_HFP) : 0;
  st.signal = conn ? 4 : ELC_CAN_PHONE_NONE;
  st.battery = conn ? 3 : ELC_CAN_PHONE_NONE;
  st.caller_serial = 5;
  st.list_serial = 1;
  st.paired = 2;
  st.connected_index = s_demo_conn;
  st.call_volume = 9;
  const uint32_t secs = (now - s_demo_start_ms) / 1000u;
  const char *caller = "+1 (555) 014-2368";
  uint8_t pair_left = 0;
  switch (s_demo) {
    case Demo::Idle:
      break;
    case Demo::Discover:
      st.flags |= ELC_CAN_PHONE_PAIRING;
      pair_left = (uint8_t)(secs < 120u ? 120u - secs : 0u);
      if (!pair_left) s_demo = Demo::Idle;  // the window ran out
      break;
    case Demo::Incoming:
      st.call = ELC_CAN_CALL_INCOMING;
      st.flags |= ELC_CAN_PHONE_INBAND_RING | ELC_CAN_PHONE_CALL_AUDIO;
      break;
    case Demo::Active:
      st.call = ELC_CAN_CALL_ACTIVE;
      st.call_s = (uint16_t)secs;
      if (!s_demo_on_phone) st.flags |= ELC_CAN_PHONE_CALL_AUDIO;
      if (s_demo_muted) st.flags |= ELC_CAN_PHONE_MIC_MUTED;
      break;
    case Demo::Waiting:
      st.call = ELC_CAN_CALL_WAITING;
      st.call_s = (uint16_t)secs;
      st.flags |= ELC_CAN_PHONE_CALL_AUDIO;
      st.caller_serial = 6;
      caller = "+1 (555) 019-7731";
      break;
    case Demo::Held:
      st.call = ELC_CAN_CALL_HELD;
      st.call_s = (uint16_t)secs;
      st.flags |= ELC_CAN_PHONE_CALL_AUDIO;
      break;
    case Demo::Pair:
      st.flags = ELC_CAN_PHONE_PAIRING | ELC_CAN_PHONE_CONFIRM;
      st.connected_index = ELC_CAN_PHONE_NONE;
      st.signal = st.battery = ELC_CAN_PHONE_NONE;
      pair_left = 97;
      break;
    default: return;
  }
  if (s_demo >= Demo::Incoming && s_demo <= Demo::Held && !conn) {
    st.flags |= ELC_CAN_PHONE_CONNECTED | ELC_CAN_PHONE_HFP;  // a call needs a phone
  }
  ElcCanFrame f;
  ElcCanFrame text[ELC_CAN_PHONE_TEXT_CHUNKS];
  s_demo_feeding = true;
  elc_can_encode_phone_status(0, st, f);
  ingest(f);
  if (st.call != ELC_CAN_CALL_IDLE) {
    elc_can_encode_phone_text(0, ELC_CAN_PHONE_TEXT_CALLER, st.caller_serial, caller, text);
    for (const ElcCanFrame &t : text) ingest(t);
  }
  if (st.flags & ELC_CAN_PHONE_CONNECTED) {
    const uint8_t ci = st.connected_index < st.paired ? st.connected_index : 0;
    elc_can_encode_phone_text(0, ELC_CAN_PHONE_TEXT_CONNECTED, (uint8_t)(2 + ci), kDemoPaired[ci], text);
    for (const ElcCanFrame &t : text) ingest(t);
  }
  for (uint8_t i = 0; i < st.paired; i++) {
    elc_can_encode_phone_text(0, (uint8_t)(ELC_CAN_PHONE_TEXT_PAIRED + i), st.list_serial, kDemoPaired[i], text);
    for (const ElcCanFrame &t : text) ingest(t);
  }
  if (st.flags & ELC_CAN_PHONE_CONFIRM) {
    elc_can_encode_phone_text(0, ELC_CAN_PHONE_TEXT_PAIRING, 3, "Pixel 8 Pro", text);
    for (const ElcCanFrame &t : text) ingest(t);
    elc_can_encode_phone_pairing(0, 42817, pair_left, f);  // shows as 042 817: the code keeps its leading zeros
    ingest(f);
  } else if (st.flags & ELC_CAN_PHONE_PAIRING) {
    elc_can_encode_phone_pairing(0, 0, pair_left, f);
    ingest(f);
  }
  s_demo_feeding = false;
}

// ---------------------------------------------------------------- card
// Laid out on an 800-unit circle, scaled to the panel's circle (720, 800, or the centred 600 of a 1024x600 panel), and
// painted in the cluster theme (gauges/skin.h). Fonts keep their size; positions and widths scale.
using gauge::Align;
using gauge::Box;
using gauge::Rgb;
using skin::LivePen;
using skin::Plate;
using skin::Role;
using skin::Tone;

enum RingTone : int8_t { kToneNone = -1, kToneNeutral = 0, kToneOk = 1, kToneAccent = 3 };

struct Key {
  lv_obj_t *btn, *lbl;
  Tone tone;
};

struct Card {
  lv_obj_t *root, *page;  // the whole panel; the circle's square on it
  lv_obj_t *back, *sweep, *talk, *hurt, *rim, *title, *timer, *caller, *code, *sub, *muted, *note;
  Key key[2];
  uint32_t epoch;  // the look it was built in
  int16_t backdrop;  // what `back` shows
} C = {};

constexpr int kKeyY = 571, kKeyW = 220, kKeyH = 66, kKeyX[2] = {167, 413};

UiTheme T;
float s_k = 1.0f;
bool s_showing = false;
bool s_ringing = false;      // the card shows a new call, or one that waits behind another
bool s_incoming = false;     // the first of those
char s_time[12] = "";        // the call time as drawn in the theme's figures
uint32_t s_secs = 0;         // seconds of it, for the rim
uint32_t s_ring_ms = 0;      // when this call started to ring

int S(float v) { return (int)lroundf(v * s_k); }

lv_color_t tone_color(int8_t tone) {
  switch (tone) {
    case kToneOk: return T.ok;
    case kToneAccent: return T.accent;
    default: return T.line;
  }
}

void set_text(lv_obj_t *l, const char *text) {
  if (strcmp(lv_label_get_text(l), text) != 0) lv_label_set_text(l, text);
}

void set_hidden(lv_obj_t *o, bool hidden) {
  if (o && lv_obj_has_flag(o, LV_OBJ_FLAG_HIDDEN) != hidden) {
    if (hidden) {
      lv_obj_add_flag(o, LV_OBJ_FLAG_HIDDEN);
    } else {
      lv_obj_clear_flag(o, LV_OBJ_FLAG_HIDDEN);
    }
  }
}

const lv_font_t *code_font() {
  switch (skin::theme()) {
    case skin::kFallout:
    case skin::kHellfire: return &elc_vt_120d;
    case skin::kModern:
    case skin::kKitt:
    case skin::kIronMan:
    case skin::k80s: return &elc_sa_136d;
    case skin::kHunter: return &elc_np_128d;
    case skin::k70s: return &elc_bs_76d;
    default: return &elc_bc_64d;
  }
}

/** These themes have figures of their own for the call time. */
bool own_figures() {
  const uint8_t t = skin::theme();
  return t == skin::k80s || t == skin::kHellfire || t == skin::kHunter || t == skin::kBttf || t == skin::kKitt;
}

void card_destroy() {
  if (C.root) lv_obj_del(C.root);
  C = {};
  s_showing = false;
}

// ---------------------------------------------------------------- what moves on the card

constexpr float kSweepR = 353;       // Hunter: the sonar sweep reaches the bezel
constexpr uint32_t kSweepMs = 4000;  // once round
constexpr float kContactAt = 47, kContactR = 268;
float s_sweep_at = 0;

/** Box around the 90 degrees the sweep has just passed, with its leading edge at `at`. */
Box sweep_box(float at) {
  Box b{396, 396, 404, 404};
  for (int i = 0; i <= 6; i++) {
    const float a = at - 15.0f * (float)i, x = gauge::polar_x(400, kSweepR, a), y = gauge::polar_y(400, kSweepR, a);
    b = gauge::box_union(b, Box{x, y, x, y});
  }
  return gauge::box_grow(b, 14);  // the arc bulges up to 13 units past 15-degree chords' ends
}

void draw_sweep(LivePen &p) {
  static float fade[65];
  if (fade[0] == 0) {
    for (int i = 0; i <= 64; i++) fade[i] = 0.2f * powf(1.0f - (float)i / 64.0f, 1.6f);
  }
  const Rgb green = skin::rgb(T.ok), beam = skin::red() ? gauge::hex(0xff5a44) : green;
  const float cx = p.X(400), cy = p.Y(400), r = kSweepR * p.k, r2 = r * r;
  Box b = sweep_box(s_sweep_at);
  b = Box{p.X(b.x0), p.Y(b.y0), p.X(b.x1), p.Y(b.y1)};
  gauge::fill(p.s, b, [&](float x, float y, Rgb &o) {
    const float dx = x - cx, dy = y - cy;
    if (dx * dx + dy * dy > r2) return 0.0f;
    float behind = s_sweep_at - gauge::fast_atan2(dx, -dy) * (180.0f / gauge::kPi);
    while (behind < 0) behind += 360;
    while (behind >= 360) behind -= 360;
    if (behind >= 90) return 0.0f;
    o = beam;
    return fade[(int)(behind * (64.0f / 90.0f))];
  });
  p.line(400, 400, gauge::polar_x(400, kSweepR, s_sweep_at), gauge::polar_y(400, kSweepR, s_sweep_at), 3, beam, 0.55f);
  // the contact lights up as the sweep passes it, then fades
  float since = (s_sweep_at - kContactAt) / 360.0f;
  if (since < 0) since += 1;
  const float lit = since < 0.65f ? 1.0f - 1.2f * since : 0.22f;
  const float x = gauge::polar_x(400, kContactR, kContactAt), y = gauge::polar_y(400, kContactR, kContactAt);
  p.disc(x, y, 9, green, lit);
  p.ring(x, y, 19, 3, green, lit);
  p.ring(x, y, 30, 2, green, lit * 0.5f);
}

/** BTTF, ringing: light runs in from the rim along three tubes. KITT: the scanner sweeps the upper rim. */
float s_anim_t = 0;  // seconds into it
/** BTTF's pulses: they run faster as the engine charges the flux capacitor (gauge::flux_charge()), so they keep their own
 *  time here rather than the time since the call came in. */
float s_flux_t = 0, s_flux_v = 0, s_flux_white = 0;
uint32_t s_flux_ms = 0;
void flux_tick(uint32_t now) {
  const float dt = s_flux_ms ? fminf((float)(now - s_flux_ms) / 1000.0f, 0.1f) : 0.0f;
  s_flux_ms = now;
  s_flux_v = gauge::flux_charge().v;
  s_flux_t += dt * (1.0f + 3.0f * s_flux_v);
  if (s_flux_t > 7200.0f) s_flux_t -= 7200.0f;
}
void draw_arms(LivePen &p) {
  for (int i = 0; i < 3; i++) {
    for (int j = 0; j < gauge::kFluxBulbs; j++) {
      const float r = skin::arm_r(i, j), x = gauge::polar_x(400, r, skin::kArmAt[i]), y = gauge::polar_y(400, r, skin::kArmAt[i]);
      gauge::flux_bulb(p.s, p.X(x), p.Y(y), 5.2f * p.k, gauge::flux_level(j, s_flux_t, s_flux_v), false, s_flux_v);
    }
  }
}
Box arm_box(int i) {
  const float a = skin::kArmAt[i], r0 = skin::arm_r(i, 0), r1 = skin::arm_r(i, gauge::kFluxBulbs - 1);
  return gauge::box_seg(gauge::polar_x(400, r0, a), gauge::polar_y(400, r0, a), gauge::polar_x(400, r1, a), gauge::polar_y(400, r1, a), 22);
}
constexpr int kScanN = 34;
uint8_t s_scan[kScanN] = {};  // brightness in 32 steps
float scan_at(int i) { return 6.0f * ((float)i + 0.5f) - 3.0f * (float)kScanN; }
void draw_scan(LivePen &p) {
  for (int i = 0; i < kScanN; i++) {
    if (s_scan[i]) p.tick(400, 400, scan_at(i), 366, 382, 26, gauge::mix(gauge::kScanOff, gauge::kScanOn, (float)s_scan[i] / 32));
  }
}
void scan_motion() {
  Box b{1e9f, 1e9f, -1e9f, -1e9f};
  for (int i = 0; i < kScanN; i++) {
    const uint8_t v = (uint8_t)lroundf(32 * gauge::scan_level(i, kScanN, s_anim_t));
    if (v != s_scan[i]) {
      s_scan[i] = v;
      const float x = gauge::polar_x(400, 374, scan_at(i)), y = gauge::polar_y(400, 374, scan_at(i));
      b = gauge::box_union(b, Box{x - 18, y - 18, x + 18, y + 18});
    }
    if (b.x1 > 0 && (i % 4 == 3 || i == kScanN - 1)) {  // a few lamps at a time, so that the dark middle is left alone
      skin::touch(C.sweep, b);
      b = Box{1e9f, 1e9f, -1e9f, -1e9f};
    }
  }
}

/** While talking: BTTF's flux capacitor (it runs by itself), or KITT's voice box, which follows the caller's voice as the
 *  audio card measures it. */
gauge::VoiceLevels s_voice;
constexpr int kVoiceRows = 11;                // KITT's voice box: the call screen's centrepiece
constexpr Box kKittTalk = {250, 378, 550, 562};
int s_voice_bar[3] = {0, 0, 0};
/** True when a bar changed. */
bool voice_motion(uint32_t now, float dt) {
  uint8_t to[3];
  if (s_demo != Demo::Off) gauge::demo_levels(s_anim_t, to);
  else media_can_call_levels(to, now);  // the caller only
  s_voice.step(to, dt);
  bool changed = false;
  for (int i = 0; i < 3; i++) {
    const int n = s_voice.bar(i, kVoiceRows / 2);
    changed |= n != s_voice_bar[i];
    s_voice_bar[i] = n;
  }
  return changed;
}
constexpr Box kTalk = {305, 380, 495, 562};
constexpr float kTalkHalo = 1.18f;  // the white-out spills this far past the middle, times the box's r: inside kTalk
void draw_talk(LivePen &p) {
  if (skin::theme() == skin::kBttf) {
    if (p.Y(384) < (float)p.s.clip_y1) gauge::flux_box(p.s, p.X(400), p.Y(470), 72 * p.k);
    gauge::flux_light(p.s, p.X(400), p.Y(470), 72 * p.k, s_flux_t, false, s_flux_v);
    gauge::flux_white(p.s, p.X(400), p.Y(470), 72 * p.k, s_flux_white, true, kTalkHalo);
    return;
  }
  gauge::VoiceBox v;
  v.cx = p.X(400);
  v.cy = p.Y(470);
  v.k = p.k;
  v.rows = kVoiceRows;
  v.w = 72;
  v.h = 10;
  v.pitch = 14;
  v.gap = 22;
  v.frame(p.s);
  v.bars(p.s, s_voice_bar);
}

/** Iron Man, ringing: the helmet locks on. Four gold brackets turn round the caller while four marks close in on them. */
float s_lock_rot = 0, s_lock_r = 330;
constexpr float kLockR = 300, kLockFar = 334, kLockNear = 258;
Box lock_arc_box(float a0, float r, float t) { return gauge::box_grow(gauge::box_arc_band(400, 400, r - t, r + t, a0, a0 + 30), 3); }
float lock_a0(int i) { return fmodf(s_lock_rot + 90.0f * (float)i, 360.0f) - 195.0f; }
void draw_lock(LivePen &p) {
  for (int i = 0; i < 4; i++) {
    const float a0 = lock_a0(i);
    gauge::arc_band(p.s, p.X(400), p.Y(400), (kLockR - 4) * p.k, (kLockR + 4) * p.k, a0, a0 + 30, gauge::kHudGold, false);
    const float m = 45 + 90 * (float)i;
    gauge::arc_band(p.s, p.X(400), p.Y(400), (s_lock_r - 2) * p.k, (s_lock_r + 2) * p.k, m - 9, m + 9, gauge::kHudCyan, false);
    gauge::tick(p.s, p.X(400), p.Y(400), m, (s_lock_r - 12) * p.k, s_lock_r * p.k, 3 * p.k, gauge::kHudCyan);
  }
}
void lock_motion(float t) {
  const float rot = fmodf(t * 72.0f, 360.0f), q = fmodf(t / 1.6f, 1.0f);
  const float r = kLockFar - (kLockFar - kLockNear) * (1 - (1 - q) * (1 - q));
  for (int i = 0; i < 4; i++) {
    skin::touch(C.sweep, lock_arc_box(lock_a0(i), kLockR, 4));
    const float m = 45 + 90 * (float)i;
    skin::touch(C.sweep, gauge::box_grow(gauge::box_arc_band(400, 400, s_lock_r - 14, s_lock_r + 2, m - 9, m + 9), 3));
  }
  s_lock_rot = rot;
  s_lock_r = r;
  for (int i = 0; i < 4; i++) {
    skin::touch(C.sweep, lock_arc_box(lock_a0(i), kLockR, 4));
    const float m = 45 + 90 * (float)i;
    skin::touch(C.sweep, gauge::box_grow(gauge::box_arc_band(400, 400, r - 14, r + 2, m - 9, m + 9), 3));
  }
}

/** Iron Man, talking: the caller's voice as bars round the edge of the display. */
constexpr int kWaveN = 72;
constexpr float kWaveR = 304;
uint8_t s_wave[kWaveN] = {};  // length, units
void draw_wave(LivePen &p) {
  for (int j = 0; j < kWaveN; j++) {
    if (!s_wave[j]) continue;
    const float a = 5.0f * (float)j;
    gauge::tick(p.s, p.X(400), p.Y(400), a, kWaveR * p.k, (kWaveR + (float)s_wave[j]) * p.k, 3.5f * p.k, gauge::kHudCyan);
  }
}
bool wave_motion(uint32_t now, float dt) {
  uint8_t to[3];
  if (s_demo != Demo::Off) gauge::demo_levels(s_anim_t, to);
  else media_can_call_levels(to, now);  // the caller only
  s_voice.step(to, dt);
  Box b{1e9f, 1e9f, -1e9f, -1e9f};
  bool any = false;
  for (int j = 0; j < kWaveN; j++) {
    // low notes at the sides, high at the top and the foot; a ripple runs round
    const int band = (int)(fabsf(gauge::wrap180(5.0f * (float)j)) / 60.0f) % 3;
    const float v = fminf(s_voice.v[band], 10) / 10;
    const float ripple = 0.6f + 0.4f * sinf(s_anim_t * 5.3f + (float)j * 0.61f);
    const uint8_t h = (uint8_t)(v > 0.02f ? 3 + (int)lroundf(v * ripple * 13) * 2 : 0);
    if (h != s_wave[j]) {
      const float a = 5.0f * (float)j, top = kWaveR + (float)(h > s_wave[j] ? h : s_wave[j]);
      s_wave[j] = h;
      b = gauge::box_union(b, gauge::box_grow(gauge::box_seg(gauge::polar_x(400, kWaveR, a), gauge::polar_y(400, kWaveR, a), gauge::polar_x(400, top, a),
                                                             gauge::polar_y(400, top, a), 0), 4));
      any = true;
    }
    if (b.x1 > 0 && j % 6 == 5) {
      skin::touch(C.talk, b);
      b = Box{1e9f, 1e9f, -1e9f, -1e9f};
    }
  }
  return any;
}

/** Seconds of the call at the rim: the 70s pointer, or the 80s' and KITT's blocks. */
void draw_rim(LivePen &p) {
  if (skin::theme() == skin::k70s) {
    p.needle(400, 400, (float)(s_secs % 60) * 6, 386, 15, skin::rgb(T.accent), 0, 359);
    return;
  }
  const bool kitt = skin::theme() == skin::kKitt;
  const float r0 = kitt ? 366 : 360, r1 = kitt ? 382 : 388;
  for (uint32_t i = 0; i < s_secs % 60; i++) p.tick(400, 400, (float)i * 6 + 3, r0, r1, 26, skin::rgb(T.accent));
}

/** The piece of the rim that shows second `sec`. */
Box rim_box(uint32_t sec) {
  const float a = (float)(sec % 60) * 6, x = gauge::polar_x(400, 374, a), y = gauge::polar_y(400, 374, a);
  return Box{x - 26, y - 26, x + 26, y + 26};
}

void draw_timer(LivePen &p) { skin::figures(p, 400, 258, s_time, false); }

/** Hellfire: the screen flashes red with every ring, as when you are hit, and fades in eight steps. */
constexpr uint32_t kHurtEveryMs = 2000, kHurtAtMs = 300, kHurtMs = 900;
lv_opa_t hurt_opa(uint32_t since) {
  const uint32_t t = since % kHurtEveryMs;
  if (t < kHurtAtMs || t >= kHurtAtMs + kHurtMs) return LV_OPA_TRANSP;
  const uint32_t step = (t - kHurtAtMs) * 8 / kHurtMs;
  return (lv_opa_t)(255.0f * 0.62f * (1.0f - (float)step / 8.0f));
}

void card_motion(uint32_t now) {
  static uint32_t s_sweep_ms = 0;
  const uint32_t since = now - s_ring_ms;
  if (C.sweep && !lv_obj_has_flag(C.sweep, LV_OBJ_FLAG_HIDDEN) && now - s_sweep_ms >= 33) {
    s_sweep_ms = now;
    if (skin::theme() != skin::kHunter) {
      s_anim_t = (float)since / 1000.0f;
      flux_tick(now);
      if (skin::theme() == skin::kKitt) scan_motion();
      else if (skin::theme() == skin::kIronMan) lock_motion(s_anim_t);
      else for (int i = 0; i < 3; i++) skin::touch(C.sweep, arm_box(i));
      return;
    }
    const float at = (float)(since % kSweepMs) * (360.0f / (float)kSweepMs);
    skin::touch(C.sweep, gauge::box_union(sweep_box(s_sweep_at), sweep_box(at)));
    s_sweep_at = at;
    const float x = gauge::polar_x(400, kContactR, kContactAt), y = gauge::polar_y(400, kContactR, kContactAt);
    skin::touch(C.sweep, Box{x - 32, y - 32, x + 32, y + 32});
  }
  if (C.talk && !lv_obj_has_flag(C.talk, LV_OBJ_FLAG_HIDDEN) && now - s_sweep_ms >= 33) {
    const float dt = (float)(now - s_sweep_ms) / 1000.0f;
    s_sweep_ms = now;
    s_anim_t = (float)(now % 7200000u) / 1000.0f;
    if (skin::theme() == skin::kBttf) {
      flux_tick(now);
      const float w = gauge::FluxCharge::white(s_flux_v);
      skin::touch(C.talk, w > 0 || s_flux_white > 0 ? kTalk : Box{345, 410, 455, 535});
      s_flux_white = w;
    }
    else if (skin::theme() == skin::kIronMan) wave_motion(now, dt);
    else if (voice_motion(now, dt)) skin::touch(C.talk, kKittTalk);
  }
  if (C.hurt) {
    const lv_opa_t o = s_incoming ? hurt_opa(since) : (lv_opa_t)LV_OPA_TRANSP;
    if (lv_obj_get_style_bg_opa(C.hurt, 0) != o) {
      lv_obj_set_style_bg_opa(C.hurt, o, 0);
      set_hidden(C.hurt, o == LV_OPA_TRANSP);
    }
  }
}

// ---------------------------------------------------------------- Hellfire: a missed or declined call melts away
// The card as it was runs down in columns behind strips of blood, and what it covered (gauge or menu) shows above them.

struct Melt {
  static constexpr int kCols = 80;
  static constexpr float kColW = 10, kEndS = 0.56f + 1.75f;
  lv_obj_t *obj;
  lv_img_dsc_t *shot;
  uint32_t start_ms, now_ms;
  float delay[kCols];  // seconds
  int16_t strip[kCols];  // length of the blood above the column, units
} M = {};

void melt_end() {
  if (M.obj) lv_obj_del(M.obj);
  if (M.shot) lv_snapshot_free(M.shot);
  M.obj = nullptr;
  M.shot = nullptr;
}

/** How far a column has fallen after t seconds, units: it hangs, gives way slowly, then falls at a steady speed. */
float melt_fall(float t) {
  if (t <= 0) return 0;
  return t < 0.25f ? 240 * t : 60 + (t - 0.25f) * (1070.0f / 1.5f);
}

uint16_t red_wash(uint16_t c, uint32_t opa32) {  // towards e00800
  const uint32_t fg = 0xE040, a = opa32;
  uint32_t x = (c | ((uint32_t)c << 16)) & 0x07E0F81Fu;
  const uint32_t y = (fg | (fg << 16)) & 0x07E0F81Fu;
  x = (x + (((y - x) * a) >> 5)) & 0x07E0F81Fu;
  return (uint16_t)(x | (x >> 16));
}

void melt_draw(lv_event_t *e) {
  if (!M.shot) return;
  lv_draw_ctx_t *dc = lv_event_get_draw_ctx(e);
  const lv_area_t &c = *dc->clip_area, &b = *dc->buf_area;
  lv_area_t o;
  lv_obj_get_coords(lv_event_get_target(e), &o);
  const int stride = lv_area_get_width(&b), sw = (int)M.shot->header.w, sh = (int)M.shot->header.h;
  const float t = (float)(M.now_ms - M.start_ms) / 1000.0f;
  const int wash = (int)(t / 0.2f);
  const uint32_t opa = wash < 8 ? (uint32_t)(32.0f * 0.7f * (1.0f - (float)wash / 8.0f)) : 0;
  const uint16_t *shot = (const uint16_t *)M.shot->data;
  static const uint16_t kBlood[5] = {lv_color_hex(0x4a0504).full, lv_color_hex(0x7a0a08).full, lv_color_hex(0xa3120c).full,
                                     lv_color_hex(0xc81f14).full, lv_color_hex(0xff5a3c).full};
  const int x_off = (sw - S(800)) / 2;  // the columns are cut from the circle's square
  int top[Melt::kCols], head[Melt::kCols], len[Melt::kCols];
  for (int i = 0; i < Melt::kCols; i++) {
    top[i] = S(melt_fall(t - M.delay[i]));
    len[i] = top[i] > 0 ? S(M.strip[i]) : 0;
    head[i] = top[i] - len[i];
  }
  const int q15 = S(15), q45 = S(45), q10 = S(10);
  for (int y = c.y1; y <= c.y2; y++) {
    uint16_t *row = (uint16_t *)dc->buf + (size_t)(y - b.y1) * (size_t)stride;
    const int oy = y - o.y1;
    for (int i = 0; i < Melt::kCols; i++) {
      int x0 = i == 0 ? 0 : x_off + S((float)i * Melt::kColW), x1 = i + 1 == Melt::kCols ? sw : x_off + S((float)(i + 1) * Melt::kColW);
      x0 = LV_MAX(x0 + o.x1, (int)c.x1);
      x1 = LV_MIN(x1 + o.x1, (int)c.x2 + 1);
      if (x0 >= x1 || oy < head[i]) continue;
      uint16_t *d = row + (x0 - b.x1);
      if (oy >= top[i]) {
        if (oy - top[i] < sh) memcpy(d, shot + (size_t)(oy - top[i]) * (size_t)sw + (x0 - o.x1), (size_t)(x1 - x0) * 2);
      } else {
        const int k = oy - head[i];
        const uint16_t v = kBlood[k < q15 ? 0 : (k < q45 ? 1 : (k >= len[i] - q10 ? 4 : (k < len[i] * 3 / 4 ? 2 : 3)))];
        for (int x = x0; x < x1; x++) *d++ = v;
      }
    }
    if (opa) {
      uint16_t *d = row + (c.x1 - b.x1);
      for (int n = c.x2 - c.x1 + 1; n > 0; n--, d++) *d = red_wash(*d, opa);
    }
  }
}

/** Starts from the card as it shows now; the caller hides it after. */
void melt_begin(uint32_t now) {
  melt_end();
  set_hidden(C.hurt, true);
  M.shot = lv_snapshot_take(C.root, LV_IMG_CF_TRUE_COLOR);
  if (!M.shot) return;  // no memory: the card just goes
  uint32_t r = now * 2654435761u + 11;
  auto next = [&r](uint32_t n) {
    r = r * 1664525u + 1013904223u;
    return (int)((r >> 16) % n);
  };
  float d = 0.3f * (float)next(100) / 100;
  int left = 0, len = 0;
  static const int16_t kLen[5] = {90, 130, 170, 230, 310};
  for (int i = 0; i < Melt::kCols; i++) {  // neighbours hang together; drips are two to four columns wide
    if (i) d = gauge::clampf(d + 0.075f * (float)(next(3) - 1), 0, 0.55f);
    M.delay[i] = d;
    if (left-- <= 0) {
      left = 1 + next(3);
      len = kLen[next(5)];
    }
    M.strip[i] = (int16_t)(len + 10 * (next(3) - 1));
  }
  M.start_ms = M.now_ms = now;
  M.obj = lv_obj_create(p4_screen_ui_parent());
  lv_obj_remove_style_all(M.obj);
  lv_obj_set_size(M.obj, (lv_coord_t)M.shot->header.w, (lv_coord_t)M.shot->header.h);
  lv_obj_clear_flag(M.obj, (lv_obj_flag_t)(LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE));
  lv_obj_add_event_cb(M.obj, melt_draw, LV_EVENT_DRAW_MAIN, nullptr);
}

void melt_poll(uint32_t now) {
  if (!M.obj) return;
  if (now - M.start_ms > (uint32_t)(Melt::kEndS * 1000)) {
    melt_end();
    return;
  }
  if (now - M.now_ms >= 16) {
    M.now_ms = now;
    lv_obj_invalidate(M.obj);
  }
}

/** A tap on a key does what the console's soft key does now (console_ui.cpp back() / view()). */
void key_clicked(lv_event_t *e) {
  const int i = (int)(intptr_t)lv_event_get_user_data(e);
  if (s_st.flags & ELC_CAN_PHONE_CONFIRM) {
    phone_can_send(ELC_CAN_PHONE_CMD_CONFIRM, i == 1 ? 1 : 0);
    return;
  }
  const bool muted = (s_st.flags & ELC_CAN_PHONE_MIC_MUTED) != 0;
  switch (s_st.call) {
    case ELC_CAN_CALL_INCOMING: phone_can_send(i == 0 ? ELC_CAN_PHONE_CMD_END : ELC_CAN_PHONE_CMD_ANSWER, 0); break;
    case ELC_CAN_CALL_WAITING: phone_can_send(ELC_CAN_PHONE_CMD_CALL_WAITING, i == 0 ? 0 : 2); break;  // ignore / answer
    case ELC_CAN_CALL_ACTIVE:
      if (i == 0) phone_can_send(ELC_CAN_PHONE_CMD_END, 0);
      else phone_can_send(ELC_CAN_PHONE_CMD_MIC_MUTE, muted ? 0 : 1);
      break;
    case ELC_CAN_CALL_HELD:
      if (i == 0) phone_can_send(ELC_CAN_PHONE_CMD_END, 0);
      else phone_can_send(ELC_CAN_PHONE_CMD_CALL_WAITING, 2);  // swap
      break;
    case ELC_CAN_CALL_IDLE: break;
    default:  // dialing / alerting: only End
      if (i == 0) phone_can_send(ELC_CAN_PHONE_CMD_END, 0);
      break;
  }
}

/** A full-size, see-through layer of the card. */
lv_obj_t *layer(lv_obj_t *parent) {
  lv_obj_t *o = lv_obj_create(parent);
  lv_obj_remove_style_all(o);
  lv_obj_set_size(o, LV_PCT(100), LV_PCT(100));
  lv_obj_clear_flag(o, (lv_obj_flag_t)(LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE));
  return o;
}

void card_build() {
  lv_obj_t *parent = p4_screen_ui_parent();
  const int w = lv_disp_get_hor_res(nullptr), h = lv_disp_get_ver_res(nullptr);
  const int d = w < h ? w : h;
  s_k = (float)d / 800.0f;
  skin::use(skin::look_now(), s_k);
  T = skin::colours();
  C.epoch = skin::epoch();
  C.backdrop = -1;
  // Opaque backdrop over the whole panel, like the menu's: LVGL then skips the face underneath entirely.
  // Clickable with no handler, so touches stop here and never reach a menu that may be open below (the two keys
  // are the card's only buttons).
  C.root = layer(parent);
  lv_obj_set_size(C.root, w, h);
  lv_obj_set_pos(C.root, 0, 0);
  lv_obj_set_style_bg_color(C.root, T.bg, 0);
  lv_obj_set_style_bg_opa(C.root, LV_OPA_COVER, 0);
  lv_obj_add_flag(C.root, LV_OBJ_FLAG_CLICKABLE);
  C.page = layer(C.root);
  lv_obj_set_size(C.page, d, d);
  lv_obj_set_pos(C.page, (w - d) / 2, (h - d) / 2);

  const uint8_t th = skin::theme();
  C.back = lv_img_create(C.page);
  if (th == skin::kHunter) C.sweep = skin::live(C.page, 0, 0, 800, 800, draw_sweep);
  if (th == skin::kBttf) C.sweep = skin::live(C.page, 0, 0, 800, 800, draw_arms);
  if (th == skin::kKitt) C.sweep = skin::live(C.page, 0, 0, 800, 800, draw_scan);
  if (th == skin::kIronMan) {
    C.sweep = skin::live(C.page, 0, 0, 800, 800, draw_lock);
    C.talk = skin::live(C.page, 0, 0, 800, 800, draw_wave);
    lv_obj_add_flag(C.talk, LV_OBJ_FLAG_HIDDEN);
  }
  if (th == skin::kBttf || th == skin::kKitt) {
    const Box t = th == skin::kKitt ? kKittTalk : kTalk;
    C.talk = skin::live(C.page, t.x0, t.y0, t.x1 - t.x0, t.y1 - t.y0, draw_talk);
    lv_obj_add_flag(C.talk, LV_OBJ_FLAG_HIDDEN);
  }
  if (th == skin::kHellfire) {
    C.hurt = layer(C.page);
    lv_obj_set_style_bg_color(C.hurt, lv_color_hex(0xe00800), 0);
    lv_obj_set_style_bg_opa(C.hurt, LV_OPA_TRANSP, 0);
    lv_obj_add_flag(C.hurt, LV_OBJ_FLAG_HIDDEN);
  }
  if (th == skin::k70s || th == skin::k80s || th == skin::kKitt) C.rim = skin::live(C.page, 0, 0, 800, 800, draw_rim);

  C.title = skin::words(C.page, "", T.body, 400, 258, Align::Center, Role::Dim, 520);
  if (th == skin::k80s || th == skin::kHunter || th == skin::kBttf || th == skin::kKitt || th == skin::kIronMan) {
    lv_obj_set_style_text_letter_space(C.title, 2, 0);
  }
  C.timer = own_figures() ? skin::live(C.page, 200, 222, 400, 72, draw_timer)
                          : skin::words(C.page, "", T.title, 400, 258, Align::Center, Role::Accent, 400);
  if (th == skin::kIronMan) lv_obj_set_style_text_color(C.timer, lv_color_hex(0xf2b33d), 0);  // the armour's gold
  C.caller = skin::words(C.page, "", T.label, 400, 344, Align::Center, Role::Main, 600);
  C.code = skin::words(C.page, "", code_font(), 400, 376, Align::Center, Role::Accent, 620);
  C.sub = skin::words(C.page, "", T.sub, 400, 428, Align::Center, Role::Dim, 540);
  Plate mp;
  mp.w = 170;
  mp.h = 52;
  mp.tone = Tone::Bad;
  // KITT's voice box stays up for the whole call, so its notices go under the keys instead of in its place.
  const bool kitt = th == skin::kKitt;
  C.muted = skin::button(C.page, 315, kitt ? 650 : 466, mp);
  char up[16];
  skin::words(C.muted, skin::lettered(up, sizeof(up), "Muted"), T.sub, 85, 26, Align::Center, Role::Main);
  C.note = skin::words(C.page, "", T.sub, 400, kitt ? 728 : 544, Align::Center, Role::Dim, kitt ? 340 : 480);
  skin::scanlines(C.page);
}

// What the card shows; built each poll, applied to the labels only where it differs.
struct View {
  bool pair;
  char title[64];
  char caller[ELC_CAN_PHONE_TEXT_MAX + 1];
  char code[12];
  char sub[64];
  bool muted;
  const char *note;
  const char *key[2];  // nullptr = that key does nothing now
  Tone tone[2];
  int8_t ring;
};

void format_duration(char *out, size_t n, uint32_t s) {
  if (s >= 3600u) {
    snprintf(out, n, "%u:%02u:%02u", (unsigned)(s / 3600u), (unsigned)(s / 60u % 60u), (unsigned)(s % 60u));
  } else {
    snprintf(out, n, "%02u:%02u", (unsigned)(s / 60u), (unsigned)(s % 60u));
  }
}

/** Call time: the last status plus the time since (status comes every second, the label ticks in between). */
uint32_t call_seconds(uint32_t now) {
  uint32_t extra = (now - s_st_ms) / 1000u;
  if (extra > 2) extra = 2;
  return (uint32_t)s_st.call_s + extra;
}

void make_view(View &v, uint32_t now) {
  memset(&v, 0, sizeof(v));
  v.ring = kToneAccent;
  const char *name = phone_can_phone_name();
  // Same priority as the console's soft keys (docs/protocols/can_bus.md, "Console"): a code to confirm first.
  if (s_st.flags & ELC_CAN_PHONE_CONFIRM) {
    v.pair = true;
    const char *pn = phone_can_pairing_name();
    if (pn[0]) {
      snprintf(v.title, sizeof(v.title), "Pair with %s?", pn);
    } else {
      snprintf(v.title, sizeof(v.title), "Pair new phone?");
    }
    uint32_t code = 0;
    if (phone_can_passkey(&code)) {
      snprintf(v.code, sizeof(v.code), "%03u %03u", (unsigned)(code / 1000u), (unsigned)(code % 1000u));
    } else {
      snprintf(v.code, sizeof(v.code), "--- ---");
    }
    snprintf(v.sub, sizeof(v.sub), "Check that the phone shows the same code");
    v.key[0] = "Reject";
    v.key[1] = "Pair";
    v.tone[0] = Tone::Bad;
    v.tone[1] = Tone::Ok;
    return;
  }
  const char *caller = phone_can_caller();
  const bool have_caller = s_caller.valid() && s_caller.serial() == s_st.caller_serial;
  snprintf(v.caller, sizeof(v.caller), "%s", caller[0] ? caller : (have_caller ? "Unknown number" : ""));
  v.key[0] = "End";
  v.tone[0] = Tone::Bad;
  switch (s_st.call) {
    case ELC_CAN_CALL_INCOMING:
      snprintf(v.title, sizeof(v.title), "Incoming call");
      if (name[0]) snprintf(v.sub, sizeof(v.sub), "on %s", name);
      v.key[0] = "Decline";
      v.key[1] = "Answer";
      v.tone[1] = Tone::Ok;
      v.ring = kToneOk;
      break;
    case ELC_CAN_CALL_DIALING:
    case ELC_CAN_CALL_ALERTING:
      snprintf(v.title, sizeof(v.title), "Calling\xE2\x80\xA6");
      break;
    case ELC_CAN_CALL_WAITING:
      // One caller text: which of the two calls it names is the bridge's choice (the one that needs a decision).
      snprintf(v.title, sizeof(v.title), "Call waiting");
      snprintf(v.sub, sizeof(v.sub), "Answer puts the current call on hold");
      v.key[0] = "Ignore";
      v.key[1] = "Answer";
      v.tone[0] = Tone::None;
      v.tone[1] = Tone::Ok;
      v.ring = kToneOk;
      break;
    case ELC_CAN_CALL_HELD:
      snprintf(v.title, sizeof(v.title), "On hold");
      v.key[1] = "Swap";
      v.ring = kToneNeutral;
      break;
    case ELC_CAN_CALL_ACTIVE:
    default: {
      format_duration(v.title, sizeof(v.title), call_seconds(now));
      const bool muted = (s_st.flags & ELC_CAN_PHONE_MIC_MUTED) != 0;
      v.key[1] = muted ? "Unmute" : "Mute";
      break;
    }
  }
  if (s_st.call == ELC_CAN_CALL_ACTIVE || s_st.call == ELC_CAN_CALL_WAITING || s_st.call == ELC_CAN_CALL_HELD) {
    v.muted = (s_st.flags & ELC_CAN_PHONE_MIC_MUTED) != 0;
    if ((s_st.flags & ELC_CAN_PHONE_HFP) && !(s_st.flags & ELC_CAN_PHONE_CALL_AUDIO)) {
      v.note = "Audio on phone";
    }
  }
}

/** One of the two soft keys. Its plate belongs to its tone, so a change of tone makes it anew. */
void apply_key(int i, const char *text, Tone tone) {
  Key &k = C.key[i];
  if (k.btn && k.tone != tone) {
    // not from inside its own click: that only sends the command, the card changes on a later poll
    lv_obj_del(k.btn);
    k.btn = nullptr;
  }
  if (!k.btn) {
    if (!text) return;
    Plate p;
    p.w = kKeyW;
    p.h = kKeyH;
    p.key = i == 0 ? -1 : 1;
    p.tone = k.tone = tone;
    k.btn = skin::button(C.page, (float)kKeyX[i], kKeyY, p, key_clicked, (void *)(intptr_t)i);
    k.lbl = skin::words(k.btn, "", T.body, (float)kKeyW / 2 + (i == 0 ? 14 : -14),
                        (float)kKeyH / 2 - (skin::theme() == skin::k70s ? 3 : 0), Align::Center, Role::Main);
    if (skin::theme() == skin::kFallout) lv_obj_move_to_index(k.btn, 1);  // under the scanlines
  }
  set_hidden(k.btn, text == nullptr);
  if (!text) return;
  char b[24];
  set_text(k.lbl, skin::lettered(b, sizeof(b), text));
}

void card_apply(const View &v, uint32_t now) {
  const bool ringing = !v.pair && (s_st.call == ELC_CAN_CALL_INCOMING || s_st.call == ELC_CAN_CALL_WAITING);
  const bool timer = !v.pair && s_st.call == ELC_CAN_CALL_ACTIVE;
  const skin::Back kind = ringing ? skin::Back::Ring : (v.ring == kToneNeutral ? skin::Back::Quiet : skin::Back::Call);
  const int16_t backdrop = (int16_t)((int)kind << 8 | (v.pair ? 1 : 0) << 4 | v.ring);
  if (C.backdrop != backdrop) {
    C.backdrop = backdrop;
    const lv_img_dsc_t *img = skin::backdrop(kind, v.pair ? skin::Mark::Bluetooth : skin::Mark::Phone, tone_color(v.ring));
    if (img) lv_img_set_src(C.back, img);
  }
  if (ringing && !s_ringing) s_ring_ms = now;
  s_ringing = ringing;
  s_incoming = ringing && s_st.call == ELC_CAN_CALL_INCOMING;
  set_hidden(C.sweep, !ringing);
  set_hidden(C.rim, !timer);
  set_hidden(C.talk, !timer || (skin::theme() != skin::kKitt && (v.muted || v.note)));  // those take its place, but KITT's

  // The call time is the heading of an active call, in the theme's own figures; other states are words.
  set_hidden(C.title, timer);
  set_hidden(C.timer, !timer);
  if (timer) {
    if (strcmp(s_time, v.title) != 0) {
      snprintf(s_time, sizeof(s_time), "%s", v.title);
      if (own_figures()) lv_obj_invalidate(C.timer);
    }
    if (!own_figures()) set_text(C.timer, v.title);
    const uint32_t secs = call_seconds(now);
    if (C.rim && secs != s_secs) {
      const bool jump = secs != s_secs + 1 || secs % 60 == 0;
      const uint32_t was = s_secs;
      s_secs = secs;
      if (jump) {
        lv_obj_invalidate(C.rim);
      } else {
        skin::touch(C.rim, gauge::box_union(rim_box(was), rim_box(secs)));
      }
    }
  } else {
    char b[72];
    // a caller's phone name stays as written; the card's own words go in the theme's lettering
    if (v.pair) snprintf(b, sizeof(b), "%s", v.title);
    else skin::lettered(b, sizeof(b), v.title);
    if (skin::theme() == skin::kFallout && ringing) strncat(b, "_", sizeof(b) - strlen(b) - 1);
    set_text(C.title, b);
    skin::set_role(C.title, v.pair ? Role::Main : Role::Dim);
  }
  set_hidden(C.caller, v.pair);
  set_hidden(C.code, !v.pair);
  if (v.pair) {
    set_text(C.code, v.code);
  } else {
    set_text(C.caller, v.caller);
  }
  // The pairing hint sits under the big code; call hints sit under the caller.
  const lv_coord_t sub_y = (lv_coord_t)(S(v.pair ? 488 : 428) - lv_font_get_line_height(T.sub) / 2);
  if (lv_obj_get_style_y(C.sub, 0) != sub_y) lv_obj_set_y(C.sub, sub_y);
  set_text(C.sub, v.sub);
  set_hidden(C.muted, !v.muted);
  set_hidden(C.note, v.note == nullptr);
  if (v.note) set_text(C.note, v.note);
  for (int i = 0; i < 2; i++) apply_key(i, v.key[i], v.tone[i]);
  card_motion(now);
}

/** With nothing showing, get the two biggest pictures of the look ready, so a call or the menu appears at once. */
void prepare_look(uint32_t now) {
  static uint8_t s_look = 0xFF;
  static uint32_t s_since = 0;
  static bool s_done = false;
  const uint8_t look = skin::look_now();
  if (look != s_look) {
    s_look = look;
    s_since = now;
    s_done = false;
  }
  if (s_done || now - s_since < 1500u || ui_menu_is_open()) return;
  s_since = now - 1000u;  // the next one half a second later
  const int w = lv_disp_get_hor_res(nullptr), h = lv_disp_get_ver_res(nullptr);
  skin::use(look, (float)(w < h ? w : h) / 800.0f);
  s_done = !skin::prepare();
}

}  // namespace

void phone_can_begin(bool (*send)(const ElcCanFrame &f), uint8_t from_node) {
  s_send = send;
  s_node = from_node;
}

bool phone_can_frame(const ElcCanFrame &f) {
  // Bridge frames only from a range whose heartbeat says audio bridge (node numbers follow the card slot).
  s_bridges.feed(f, millis());
  if (s_bridges.reject(f, millis())) return false;
  if (s_demo != Demo::Off && !s_demo_feeding) {
    return false;  // the demo owns the state until `phone demo off`
  }
  return ingest(f);
}

void phone_can_poll(bool show_here, uint32_t now_ms) {
  if (s_demo != Demo::Off && now_ms - s_demo_sent_ms >= 250u) {
    s_demo_sent_ms = now_ms;
    demo_feed(now_ms);
  }
  // A pairing request with no call shows on this board's menu Phone page instead, when that is open here.
  const bool pair_on_page = ui_menu_is_open() && ui_menu_page() == UiMenuPage::Phone;
  const bool want = show_here && heard(now_ms) &&
                    (s_st.call != ELC_CAN_CALL_IDLE || ((s_st.flags & ELC_CAN_PHONE_CONFIRM) && !pair_on_page));
  if (C.root && (skin::epoch() != C.epoch || skin::look_now() != skin::look())) {
    card_destroy();  // rebuilt below in the new theme's look if still needed
    melt_end();
  }
  if (!want) {
    if (C.root && s_showing) {
      const bool unanswered = s_incoming && show_here && heard(now_ms) && s_st.call == ELC_CAN_CALL_IDLE;
      if (unanswered && skin::theme() == skin::kHellfire) melt_begin(now_ms);
      lv_obj_add_flag(C.root, LV_OBJ_FLAG_HIDDEN);
      s_showing = false;
    }
    s_ringing = s_incoming = false;
    if (!show_here) melt_end();
    melt_poll(now_ms);
    if (!M.obj) prepare_look(now_ms);
    return;
  }
  melt_end();
  if (!C.root) card_build();
  View v;
  make_view(v, now_ms);
  card_apply(v, now_ms);
  if (!s_showing) {
    lv_obj_clear_flag(C.root, LV_OBJ_FLAG_HIDDEN);
    s_showing = true;
  }
  // Stay on top: the menu (and the hold ring) are created on the same parent later and would cover the card.
  lv_obj_t *parent = lv_obj_get_parent(C.root);
  if (lv_obj_get_index(C.root) + 1 != lv_obj_get_child_cnt(parent)) {
    lv_obj_move_foreground(C.root);
  }
}

bool phone_can_heard() { return heard(millis()); }

const ElcCanPhoneStatus &phone_can_status() { return s_st; }

const char *phone_can_caller() {
  return (s_caller.valid() && s_caller.serial() == s_st.caller_serial) ? s_caller.text() : "";
}

const char *phone_can_phone_name() {
  return (s_name.valid() && (s_st.flags & ELC_CAN_PHONE_CONNECTED)) ? s_name.text() : "";
}

const char *phone_can_pairing_name() {
  // Sent every second while a code waits; one from before this request (or a second early) belongs to another phone.
  return (s_pair_name.valid() && (int32_t)(s_pair_name_ms - s_confirm_since_ms) > -1500) ? s_pair_name.text() : "";
}

bool phone_can_passkey(uint32_t *code) {
  if (!s_have_passkey || millis() - s_passkey_ms >= kStaleMs || !(s_st.flags & ELC_CAN_PHONE_CONFIRM)) {
    return false;
  }
  if (code) *code = s_passkey % 1000000u;
  return true;
}

bool phone_can_card_showing() { return s_showing; }

uint8_t phone_can_slot() { return s_slot; }

const char *phone_can_paired_name(uint8_t i) {
  if (i >= ELC_CAN_PHONE_MAX_PAIRED || i >= s_st.paired) return "";
  const ElcCanPhoneTextDecoder &d = s_paired[i];
  return (d.valid() && d.serial() == s_st.list_serial) ? d.text() : "";
}

bool phone_can_pairing_window(uint8_t *left) {
  if (!heard(millis()) || !(s_st.flags & ELC_CAN_PHONE_PAIRING)) return false;
  if (left) *left = (millis() - s_passkey_ms < kStaleMs) ? s_pair_left : 255;
  return true;
}

bool phone_can_send(uint8_t command, uint8_t arg) {
  if (s_demo != Demo::Off) {  // bench demo: act out what the bridge would do
    switch (command) {
      case ELC_CAN_PHONE_CMD_PAIRING:
        s_demo = arg ? Demo::Discover : Demo::Idle;
        s_demo_start_ms = millis();
        break;
      case ELC_CAN_PHONE_CMD_CONFIRM: s_demo = Demo::Idle; break;
      case ELC_CAN_PHONE_CMD_CONNECT: s_demo_conn = arg; break;
      case ELC_CAN_PHONE_CMD_DISCONNECT: s_demo_conn = ELC_CAN_PHONE_NONE; break;
      case ELC_CAN_PHONE_CMD_ANSWER: s_demo = Demo::Active; break;
      case ELC_CAN_PHONE_CMD_END: s_demo = Demo::Idle; break;
      case ELC_CAN_PHONE_CMD_MIC_MUTE: s_demo_muted = arg != 0; break;
      case ELC_CAN_PHONE_CMD_CALL_WAITING:
        if (arg == 0 && s_demo == Demo::Waiting) s_demo = Demo::Active;   // ignore the new call
        else if (arg == 2) s_demo = s_demo == Demo::Held ? Demo::Active : Demo::Held;  // answer / swap
        break;
      default: break;
    }
    s_demo_sent_ms = millis() - 1000u;  // fresh demo status on the next poll
    return true;
  }
  if (!s_send || !heard(millis())) return false;
  ElcCanPhoneCommandMsg c;
  c.slot = s_slot;
  c.command = command;
  c.arg = arg;
  c.from_node = s_node;
  c.list_serial = s_st.list_serial;
  ElcCanFrame f;
  elc_can_encode_phone_command(c, f);
  return s_send(f);
}

void phone_can_describe(char *out, size_t n) {
  static const char *const kCall[] = {"idle", "incoming", "dialing", "alerting", "active", "waiting", "held"};
  const uint32_t now = millis();
  if (!s_have) {
    snprintf(out, n, "phone: no status from an audio bridge yet%s", s_demo != Demo::Off ? " (demo on)" : "");
    return;
  }
  const ElcCanPhoneStatus &s = s_st;
  char t[16];
  format_duration(t, sizeof(t), s.call_s);
  uint32_t code = 0;
  const bool have_code = phone_can_passkey(&code);
  snprintf(out, n,
           "phone: %s (slot %u, status %lu ms ago)%s\n"
           "  flags 0x%02X:%s%s%s%s%s%s%s%s\n"
           "  call %s, %s, caller \"%s\" (serial %u, text serial %d)\n"
           "  phone \"%s\", signal %u, battery %u, paired %u, connected index %u, list serial %u, call volume %u\n"
           "  pairing: name \"%s\", code %06lu%s; card %s",
           heard(now) ? "bridge heard" : "bridge gone", (unsigned)s_slot, (unsigned long)(now - s_st_ms),
           s_demo != Demo::Off ? " [demo]" : "", (unsigned)s.flags,
           (s.flags & ELC_CAN_PHONE_CONNECTED) ? " connected" : "", (s.flags & ELC_CAN_PHONE_HFP) ? " hfp" : "",
           (s.flags & ELC_CAN_PHONE_CALL_AUDIO) ? " call-audio" : "", (s.flags & ELC_CAN_PHONE_MIC_MUTED) ? " muted" : "",
           (s.flags & ELC_CAN_PHONE_PAIRING) ? " pairing" : "", (s.flags & ELC_CAN_PHONE_CONFIRM) ? " confirm" : "",
           (s.flags & ELC_CAN_PHONE_INBAND_RING) ? " inband-ring" : "", (s.flags & ELC_CAN_PHONE_VOICE) ? " voice" : "",
           s.call < 7 ? kCall[s.call] : "?", t, phone_can_caller(), (unsigned)s.caller_serial,
           s_caller.valid() ? (int)s_caller.serial() : -1, phone_can_phone_name(), (unsigned)s.signal,
           (unsigned)s.battery, (unsigned)s.paired, (unsigned)s.connected_index, (unsigned)s.list_serial,
           (unsigned)s.call_volume, phone_can_pairing_name(), (unsigned long)code, have_code ? "" : " (none)",
           s_showing ? "showing" : "hidden");
  size_t len = strlen(out);
  uint8_t left = 255;
  if (phone_can_pairing_window(&left) && len < n) {
    if (left == 255) {
      len += (size_t)snprintf(out + len, n - len, "\n  pairing window open, until a phone pairs");
    } else {
      len += (size_t)snprintf(out + len, n - len, "\n  pairing window open, %u s left", (unsigned)left);
    }
  }
  for (uint8_t i = 0; i < s.paired && i < ELC_CAN_PHONE_MAX_PAIRED && len < n; i++) {
    const char *nm = phone_can_paired_name(i);
    len += (size_t)snprintf(out + len, n - len, "\n  paired %u: %s%s", (unsigned)i, nm[0] ? nm : "(name not heard yet)",
                            i == s.connected_index ? " [connected]" : "");
  }
  if (!s.paired && len < n) {
    snprintf(out + len, n - len, "\n  no paired phones");
  }
}

bool phone_can_command(const char *line, char *reply, size_t n) {
  if (strncmp(line, "phone", 5) != 0 || (line[5] != '\0' && line[5] != ' ')) {
    return false;
  }
  const char *arg = line + 5;
  while (*arg == ' ') arg++;
  if (!*arg) {
    phone_can_describe(reply, n);
    return true;
  }
  if (strncmp(arg, "demo ", 5) == 0) {
    const char *m = arg + 5;
    static const struct {
      const char *name;
      Demo mode;
    } kModes[] = {{"idle", Demo::Idle},   {"discover", Demo::Discover}, {"incoming", Demo::Incoming},
                  {"active", Demo::Active}, {"waiting", Demo::Waiting},   {"held", Demo::Held},
                  {"pair", Demo::Pair},     {"off", Demo::Off}};
    for (const auto &e : kModes) {
      const size_t len = strlen(e.name);
      if (strncmp(m, e.name, len) != 0 || (m[len] != '\0' && m[len] != ' ')) continue;
      const bool was_on = s_demo != Demo::Off;
      s_demo = e.mode;
      s_demo_muted = strstr(m + len, "muted") != nullptr;
      s_demo_on_phone = strstr(m + len, "onphone") != nullptr;
      s_demo_start_ms = millis();
      s_demo_sent_ms = s_demo_start_ms - 1000u;  // feed on the next poll
      s_demo_conn = 0;
      if (e.mode == Demo::Off) {
        if (was_on) s_have = false;  // drop the synthetic state; the real bridge's next status brings it back
        snprintf(reply, n, "ok: phone demo off");
      } else {
        snprintf(reply, n, "ok: phone demo %s", m);
      }
      return true;
    }
  }
  snprintf(reply, n, "usage: phone | phone demo idle|discover|incoming|active [muted] [onphone]|waiting|held|pair|off");
  return true;
}
