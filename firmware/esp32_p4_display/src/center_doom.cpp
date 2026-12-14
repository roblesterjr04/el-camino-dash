#include "center_doom.h"

#if defined(ELC_DOOM) && ELC_DOOM

#include <Arduino.h>
#include <esp_cache.h>
#include <esp_heap_caps.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

#include <el_camino_speed.h>
#include <elc_chan_msg.h>
#include <p4_screen.h>
#include <phone_can.h>
#include <sensor_link.h>
#include <lvgl.h>

#include "center_alerts.h"
#include "center_camera.h"
#include "center_doom_engine.h"
#include "center_ui.h"
#include "doom_scale.h"

extern "C" {
#include "doomkeys.h"
}

#ifndef WHEEL_CIRCUMFERENCE_M
#define WHEEL_CIRCUMFERENCE_M 2.1f
#endif

const SensorLink &center_sensor_link();  // center_main.cpp

namespace {

// ---- Speed lock --------------------------------------------------------------------------------------------------

constexpr float kStartMph = 1.0f;  // start only below this
constexpr float kStopMph = 2.0f;   // leave at this (a margin over start, so wheel-sensor noise at rest does not bounce)
constexpr size_t kMinFreePsram = 9u * 1024u * 1024u;  // the zone (6 MB), the engine's tables and the scaler

/** Why the game may not run now (nullptr = it may). starting: the start rule (stricter on speed). */
const char *lock_reason(bool starting) {
  const SensorLink &link = center_sensor_link();
  if (center_camera_wants_screen() || center_camera_showing()) return "in reverse";
  if (phone_can_card_showing()) return "a call is showing";
  if (link.demo()) return "the demo drive is on";
  if (link.testing()) return "test sensor data is on";  // it hides the real speed
  if (link.fresh()) {
    const float mph = elc_speed_rpm_to_mph(link.last().speed_rpm, WHEEL_CIRCUMFERENCE_M, 1.0f);
    if (mph >= (starting ? kStartMph : kStopMph)) return "moving";
  } else if (link.everReceived()) {
    return "no speed data";  // the sensor card went quiet: assume the worst
  }
  // else: no sensor frame since boot, a bench without a sensor card. Counts as parked.
  const ElcAlertManager::Alert *a = center_alerts().top();
  if (a && !a->acked && a->severity >= ELC_SEV_CAUTION) return "a caution or warning is up";
  return nullptr;
}

// ---- Keys --------------------------------------------------------------------------------------------------------
//
// Each source holds keys in its own mask; Doom sees their union, as presses and releases when it changes. Taps (menu
// keys, weapons) go straight into the queue.

const uint8_t kHoldable[] = {KEY_UPARROW, KEY_DOWNARROW, KEY_LEFTARROW, KEY_RIGHTARROW, KEY_FIRE,
                             KEY_STRAFE_L, KEY_STRAFE_R, KEY_RSHIFT, KEY_USE};
constexpr int kNumHoldable = sizeof(kHoldable) / sizeof(kHoldable[0]);

int key_bit(uint8_t key) {
  for (int i = 0; i < kNumHoldable; i++) {
    if (kHoldable[i] == key) return 1 << i;
  }
  return 0;
}

struct KeyEvent {
  uint8_t pressed, key;
};
constexpr int kQueueLen = 64;
KeyEvent s_queue[kQueueLen];
int s_head = 0, s_tail = 0;

void push(bool pressed, uint8_t key) {
  const int next = (s_head + 1) % kQueueLen;
  if (next == s_tail) return;
  s_queue[s_head] = {(uint8_t)pressed, key};
  s_head = next;
}

void tap(uint8_t key) {
  push(true, key);
  push(false, key);
}

uint32_t s_remote_held = 0;  // the IR remote's button (0x4C0)
uint32_t s_pad_held = 0;     // the gamepad
uint32_t s_pulse_until[kNumHoldable] = {};  // knob detents: a key held for a moment per step
uint32_t s_sent_held = 0;
int s_pad_turn = 0;          // the pad's right stick, this tic

void pulse(uint8_t key, uint32_t ms) {
  for (int i = 0; i < kNumHoldable; i++) {
    if (kHoldable[i] != key) continue;
    const uint32_t now = millis();
    // Steps add up: three quick detents hold three times as long.
    const uint32_t base = (int32_t)(s_pulse_until[i] - now) > 0 ? s_pulse_until[i] : now;
    s_pulse_until[i] = base + ms;
    if (s_pulse_until[i] - now > 1000u) s_pulse_until[i] = now + 1000u;
  }
}

void sync_keys() {
  const uint32_t now = millis();
  uint32_t pulses = 0;
  for (int i = 0; i < kNumHoldable; i++) {
    if ((int32_t)(s_pulse_until[i] - now) > 0) pulses |= 1u << i;
  }
  const uint32_t want = s_remote_held | s_pad_held | pulses;
  const uint32_t diff = want ^ s_sent_held;
  for (int i = 0; i < kNumHoldable; i++) {
    if (diff & (1u << i)) push((want >> i) & 1u, kHoldable[i]);
  }
  s_sent_held = want;
}

void release_all() {
  s_remote_held = s_pad_held = 0;
  memset(s_pulse_until, 0, sizeof(s_pulse_until));
  s_pad_turn = 0;
  sync_keys();
}

// "OK": yes to a menu question, Enter in the menus, the given key in the game.
void menu_or(uint8_t key) {
  if (doom_engine_menu_question()) tap('y');
  else tap(doom_engine_menu_active() ? KEY_ENTER : key);
}

// ---- The console's remote and knobs (0x4C0) ------------------------------------------------------------------------
//
// Remote (one button at a time): arrows move and turn (and move the menu cursor), Select fires (Enter in the menus),
// Play / Sirius SEL use (y in a menu question, so Quit Game -> Play returns to the gauges), Menu = Esc,
// Vol + / - strafe right / left, Display = map, 1-7 weapons.
// Knobs: right = turn, left = forward / back, right push = fire (Enter in the menus), left push = use, right ring
// soft keys = Esc / Enter, left ring = previous / next weapon, right knob held = back to the gauges.

uint8_t s_last_remote = 0;
uint32_t s_game_ms = 0;
bool s_have_seq = false;
uint8_t s_last_seq = 0;

void remote_held(uint8_t k) {
  uint32_t held = 0;
  switch (k) {
    case 1: held = key_bit(KEY_UPARROW); break;
    case 2: held = key_bit(KEY_DOWNARROW); break;
    case 3: held = key_bit(KEY_LEFTARROW); break;
    case 4: held = key_bit(KEY_RIGHTARROW); break;
    case 5: held = doom_engine_menu_active() ? 0 : key_bit(KEY_FIRE); break;
    case 8: held = key_bit(KEY_STRAFE_R); break;
    case 9: held = key_bit(KEY_STRAFE_L); break;
    default: break;
  }
  s_remote_held = held;
  if (k == s_last_remote) return;
  // Presses that are taps.
  switch (k) {
    case 5: if (doom_engine_menu_active()) menu_or(KEY_ENTER); break;
    case 6: tap(KEY_ESCAPE); break;
    case 7:
    case 23: menu_or(KEY_USE); break;
    case 12: tap(KEY_TAB); break;
    default:
      if (k >= 14 && k <= 20) tap((uint8_t)('1' + (k - 14)));
      break;
  }
  s_last_remote = k;
}

// ---- Screen --------------------------------------------------------------------------------------------------------

doom_scaler_t s_scaler;
bool s_scaler_ok = false;
uint16_t s_pal565[256];
int s_clear_frames = 0;  // full clears still owed (one per framebuffer) after taking the screen
int s_w = 0, s_h = 0;

// ---- State ---------------------------------------------------------------------------------------------------------

enum class State : uint8_t { Off, Running, Broken };
State s_state = State::Off;
bool s_created = false;
uint32_t s_started_ms = 0;
uint32_t s_frames = 0;
char s_stop_reason[64] = "";

constexpr const char *kSdMount = "/sdcard";
const char *const kIwadNames[] = {"doom2.wad", "plutonia.wad", "tnt.wad", "doom.wad", "doomu.wad", "doom1.wad",
                                  "freedoom2.wad", "freedoom1.wad", "freedm.wad"};

bool find_iwad(char *path, size_t n) {
  for (const char *name : kIwadNames) {
    snprintf(path, n, "%s/%s", kSdMount, name);
    FILE *f = fopen(path, "rb");
    if (f) {
      fclose(f);
      return true;
    }
  }
  return false;
}

bool take_screen() {
  if (!p4_screen_set_direct(true)) return false;
  s_clear_frames = 2;
  return true;
}

void give_screen() { p4_screen_set_direct(false); }

}  // namespace

// ---- doomgeneric platform layer ------------------------------------------------------------------------------------

extern "C" void DG_Init() {}

extern "C" void DG_DrawFrame() {
  if (s_state != State::Running || !s_scaler_ok) return;
  uint16_t *fb = p4_screen_direct_begin();
  if (!fb) return;
  if (s_clear_frames > 0) {
    doom_scaler_clear(&s_scaler, fb);
    s_clear_frames--;
  }
  uint8_t rgb[256 * 3];
  doom_engine_palette(rgb);
  doom_palette_to_rgb565(rgb, s_pal565);
  doom_scaler_draw(&s_scaler, doom_engine_frame(), s_pal565, fb);
  esp_cache_msync(fb, (size_t)s_w * (size_t)s_h * 2u, ESP_CACHE_MSYNC_FLAG_DIR_C2M | ESP_CACHE_MSYNC_FLAG_UNALIGNED);
  p4_screen_direct_present();
  s_frames++;
}

extern "C" void DG_SleepMs(uint32_t ms) { delay(ms); }

extern "C" uint32_t DG_GetTicksMs() { return millis(); }

extern "C" int DG_GetKey(int *pressed, unsigned char *key) {
  if (s_tail == s_head) return 0;
  *pressed = s_queue[s_tail].pressed;
  *key = s_queue[s_tail].key;
  s_tail = (s_tail + 1) % kQueueLen;
  return 1;
}

extern "C" void DG_SetWindowTitle(const char *title) { Serial.printf("[doom] %s\n", title); }

// ---- API -----------------------------------------------------------------------------------------------------------

bool center_doom_running() { return s_state == State::Running; }

bool center_doom_request(const char *who, char *why, size_t n) {
  auto refuse = [&](const char *r) {
    snprintf(why, n, "%s", r);
    Serial.printf("[doom] start (%s) refused: %s\n", who, r);
    return false;
  };
  if (s_state == State::Running) return refuse("already running");
  if (s_state == State::Broken) return refuse("stopped by an engine error; restart the dash to play again");
  if (const char *r = lock_reason(true)) return refuse(r);

  if (!s_created) {
    static char iwad[64];
    if (!find_iwad(iwad, sizeof(iwad))) return refuse("no IWAD on the TF card (doom1.wad, freedoom1.wad, ...)");
    const size_t free_psram = heap_caps_get_free_size(MALLOC_CAP_SPIRAM);
    if (free_psram < kMinFreePsram) return refuse("not enough free PSRAM");
    if (!s_scaler_ok) {
      s_w = lv_disp_get_hor_res(nullptr);
      s_h = lv_disp_get_ver_res(nullptr);
      s_scaler_ok = doom_scaler_init(&s_scaler, s_w, s_h, DOOM_SCALE_FIT) == 0;
      if (!s_scaler_ok) return refuse("scaler: out of memory");
    }
    if (!take_screen()) return refuse("the screen cannot be taken (direct mode)");
    s_state = State::Running;
    Serial.printf("[doom] starting %s (%u KB PSRAM free)\n", iwad, (unsigned)(free_psram / 1024));
    // Loading the IWAD and building the engine's tables takes a few seconds: longer than the loop watchdog allows.
    disableLoopWDT();
    static char a0[] = "doom", a1[] = "-iwad";
    static char *argv[] = {a0, a1, iwad, nullptr};
    const int r = doom_engine_create(3, argv);
    enableLoopWDT();
    s_created = true;
    if (r != DOOM_ENGINE_OK) {
      give_screen();
      s_state = State::Broken;
      snprintf(why, n, "engine: %s", doom_engine_error());
      return false;
    }
    doom_engine_bind_extra_keys();
  } else {
    if (!take_screen()) return refuse("the screen cannot be taken (direct mode)");
    s_state = State::Running;
  }
  s_head = s_tail = 0;
  s_sent_held = 0;
  release_all();
  s_last_remote = 0;
  s_started_ms = millis();
  s_frames = 0;
  s_stop_reason[0] = '\0';
  Serial.printf("[doom] running (started by %s)\n", who);
  return true;
}

void center_doom_stop(const char *why) {
  if (s_state != State::Running) return;
  release_all();
  give_screen();
  s_state = State::Off;
  snprintf(s_stop_reason, sizeof(s_stop_reason), "%s", why);
  const uint32_t secs = (millis() - s_started_ms) / 1000u;
  Serial.printf("[doom] back to the gauges: %s (%u frames in %u s)\n", why, (unsigned)s_frames, (unsigned)secs);
}

void center_doom_loop(uint32_t now_ms) {
  if (s_state != State::Running) return;
  if (const char *r = lock_reason(false)) {
    center_doom_stop(r);
    return;
  }
  // The console stopped forwarding (gone, or rebooted): let go of its keys.
  if (s_game_ms && now_ms - s_game_ms > 300u && s_remote_held) {
    s_remote_held = 0;
    s_last_remote = 0;
  }
  sync_keys();
  if (s_pad_turn && !doom_engine_menu_active()) doom_engine_turn(s_pad_turn);
  const int r = doom_engine_tick();
  if (r == DOOM_ENGINE_QUIT) {
    center_doom_stop("Quit Game");
  } else if (r == DOOM_ENGINE_ERROR) {
    center_doom_stop("engine error");
    s_state = State::Broken;
  }
}

void center_doom_game_input(const ElcCanGameInput &g) {
  if (s_have_seq && g.seq == s_last_seq) return;  // a repeat (the start request goes out three times)
  s_have_seq = true;
  s_last_seq = g.seq;
  if (g.flags & ELC_GAME_START) {
    char why[96];
    if (s_state != State::Running) center_doom_request("the remote's start code", why, sizeof(why));
    return;
  }
  if (s_state != State::Running || !(g.flags & ELC_GAME_FORWARD)) return;
  s_game_ms = millis();
  remote_held(g.remote);
  for (int i = 0; i < abs(g.right_steps); i++) pulse(g.right_steps > 0 ? KEY_RIGHTARROW : KEY_LEFTARROW, 90);
  for (int i = 0; i < abs(g.left_steps); i++) pulse(g.left_steps > 0 ? KEY_UPARROW : KEY_DOWNARROW, 160);
  if (g.events & ELC_GAME_EV_RIGHT_HOLD) {
    center_doom_stop("the console's right knob held");
    return;
  }
  if (g.events & ELC_GAME_EV_RIGHT_CLICK) {
    if (doom_engine_menu_active()) menu_or(KEY_ENTER);
    else pulse(KEY_FIRE, 120);
  }
  if (g.events & ELC_GAME_EV_LEFT_CLICK) menu_or(KEY_USE);
  if (g.events & ELC_GAME_EV_KEY_L) tap(KEY_ESCAPE);
  if (g.events & ELC_GAME_EV_KEY_R) menu_or(KEY_ENTER);
  if (g.events & ELC_GAME_EV_RING_L) tap(DOOM_KEY_PREV_WEAPON);
  if (g.events & ELC_GAME_EV_RING_R) tap(DOOM_KEY_NEXT_WEAPON);
}

void center_doom_pad(const DoomPadState &s) {
  static DoomPadState prev;
  static uint32_t s_combo_ms = 0;
  const uint32_t now = millis();
  if (s_state != State::Running) {
    // Start + Select held 2 s: start.
    if (s.connected && s.start && s.select) {
      if (!s_combo_ms) s_combo_ms = now ? now : 1;
      if (now - s_combo_ms >= 2000u) {
        s_combo_ms = 0;
        char why[96];
        center_doom_request("the gamepad", why, sizeof(why));
        prev = s;
        return;
      }
    } else {
      s_combo_ms = 0;
    }
    prev = s;
    return;
  }
  if (!s.connected) {
    s_pad_held = 0;
    s_pad_turn = 0;
    prev = s;
    return;
  }
  if (s.home && !prev.home) {
    center_doom_stop("the gamepad's Home button");
    prev = s;
    return;
  }
  constexpr float kDead = 0.35f;
  uint32_t held = 0;
  const bool menu = doom_engine_menu_active();
  if (s.up || s.ly < -kDead) held |= key_bit(KEY_UPARROW);
  if (s.down || s.ly > kDead) held |= key_bit(KEY_DOWNARROW);
  if (s.left) held |= key_bit(KEY_LEFTARROW);
  if (s.right) held |= key_bit(KEY_RIGHTARROW);
  if (!menu) {
    if (s.lx < -kDead || s.strafe_l) held |= key_bit(KEY_STRAFE_L);
    if (s.lx > kDead || s.strafe_r) held |= key_bit(KEY_STRAFE_R);
    if (s.fire) held |= key_bit(KEY_FIRE);
    if (s.run) held |= key_bit(KEY_RSHIFT);
  }
  s_pad_held = held;
  // Right stick: proportional turning, squared for fine aim near the centre.
  const float rx = fabsf(s.rx) < 0.12f ? 0.0f : s.rx;
  s_pad_turn = (int)(rx * fabsf(rx) * 220.0f);
  // Presses.
  if (s.use && !prev.use) menu_or(KEY_USE);
  if (s.fire && !prev.fire && menu) menu_or(KEY_ENTER);
  if (s.start && !prev.start) tap(KEY_ESCAPE);
  if (s.select && !prev.select) tap(KEY_TAB);
  if (s.next_weapon && !prev.next_weapon) tap(DOOM_KEY_NEXT_WEAPON);
  if (s.prev_weapon && !prev.prev_weapon) tap(DOOM_KEY_PREV_WEAPON);
  prev = s;
}

bool center_doom_command(const char *line, char *reply, size_t n) {
  if (strncmp(line, "doom", 4) != 0 || (line[4] != '\0' && line[4] != ' ')) return false;
  const char *arg = line[4] ? line + 5 : "";
  if (!strcmp(arg, "") || !strcmp(arg, "start")) {
    char why[96];
    if (center_doom_request("the serial console", why, sizeof(why))) snprintf(reply, n, "doom: running");
    else snprintf(reply, n, "doom: not started: %s", why);
  } else if (!strcmp(arg, "stop")) {
    if (s_state == State::Running) {
      center_doom_stop("doom stop");
      snprintf(reply, n, "doom: stopped");
    } else {
      snprintf(reply, n, "doom: not running");
    }
  } else if (!strcmp(arg, "status")) {
    const char *lock = lock_reason(s_state != State::Running);
    const uint32_t secs = (millis() - s_started_ms) / 1000u;
    snprintf(reply, n, "doom: %s%s; engine %s; %s: %s; last stop: %s; %u frames in %u s",
             s_state == State::Running ? "running" : s_state == State::Broken ? "broken: " : "off",
             s_state == State::Broken ? doom_engine_error() : "", s_created ? "loaded" : "not loaded",
             s_state == State::Running ? "lock" : "may start", lock ? lock : (s_state == State::Running ? "none" : "yes"),
             s_stop_reason[0] ? s_stop_reason : "-", (unsigned)s_frames, (unsigned)secs);
  } else {
    snprintf(reply, n, "doom [start] | doom stop | doom status");
  }
  return true;
}

#endif
