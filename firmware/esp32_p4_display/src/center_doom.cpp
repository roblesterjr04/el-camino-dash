#include "center_doom.h"

#if defined(ELC_DOOM) && ELC_DOOM

#include <Arduino.h>
#include <esp_cache.h>
#include <esp_heap_caps.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

#include <el_camino_speed.h>
#include <elc_fonts.h>
#include <chan_screen.h>
#include <elc_chan_msg.h>
#include <p4_screen.h>
#include <phone_can.h>
#include <sensor_link.h>
#include <lvgl.h>

#include "center_alerts.h"
#include "center_camera.h"
#include "center_doom_engine.h"
#include "center_doom_sound.h"
#include "center_ui.h"
#include "doom_keys.h"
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
constexpr uint32_t kBlindMs = 500;   // the engine held the loop longer than this (loading): no frame was read meanwhile
constexpr uint32_t kGraceMs = 2000;  // ... so the sensor data gets this long to be fresh again
constexpr size_t kMinFreePsram = 9u * 1024u * 1024u;  // the zone (6 MB), the engine's tables and the scaler

uint32_t s_blind_end_ms = 0;  // when such a load ended (0 = none)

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
  } else if (link.everReceived() && (starting || !s_blind_end_ms || millis() - s_blind_end_ms > kGraceMs)) {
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

doom_keys_t s_keys;

void push(bool pressed, uint8_t key) { doom_keys_push(&s_keys, pressed, key); }
void tap(uint8_t key) { doom_keys_tap(&s_keys, key); }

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

// ---- Loading screen ------------------------------------------------------------------------------------------------
//
// The first start reads the IWAD and builds the engine's tables: some 30 s in which the loop task waits on the engine.
// A task of its own draws a loading screen meanwhile, on the other core. The framebuffers are ours in direct mode and
// p4_screen's mutex keeps each frame whole; DG_DrawFrame stays out while it runs.

volatile bool s_loading = false;
SemaphoreHandle_t s_loader_done = nullptr;

uint16_t px565(uint8_t r, uint8_t g, uint8_t b, uint8_t a = 255) {
  const ColorGain &wb = p4_screen_color();
  r = (uint8_t)(r * a / 255 * wb.r() / 255);
  g = (uint8_t)(g * a / 255 * wb.g() / 255);
  b = (uint8_t)(b * a / 255 * wb.b() / 255);
  return (uint16_t)(((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3));
}

void fill_rect(uint16_t *fb, int x0, int y0, int x1, int y1, uint16_t c) {  // inclusive, clipped
  x0 = x0 < 0 ? 0 : x0;
  y0 = y0 < 0 ? 0 : y0;
  x1 = x1 >= s_w ? s_w - 1 : x1;
  y1 = y1 >= s_h ? s_h - 1 : y1;
  for (int y = y0; y <= y1; y++) {
    uint16_t *row = fb + (size_t)y * s_w;
    for (int x = x0; x <= x1; x++) row[x] = c;
  }
}

int text_width(const lv_font_t *f, const char *s) {
  int w = 0;
  for (; *s; s++) w += lv_font_get_glyph_width(f, (uint8_t)*s, (uint8_t)s[1]);
  return w;
}

// ASCII text centred on cx, its baseline at y, over black (each glyph pixel is the colour at its coverage).
void draw_text(uint16_t *fb, const lv_font_t *f, const char *s, int cx, int y, uint8_t r, uint8_t g, uint8_t b) {
  int pen = cx - text_width(f, s) / 2;
  for (; *s; s++) {
    lv_font_glyph_dsc_t d;
    const uint32_t ch = (uint8_t)*s;
    if (!lv_font_get_glyph_dsc(f, &d, ch, (uint8_t)s[1])) continue;
    const uint8_t *bmp = lv_font_get_glyph_bitmap(f, ch);
    const int bpp = d.bpp, mask = (1 << bpp) - 1;
    if (bmp && bpp >= 1 && bpp <= 8) {
      const int gx = pen + d.ofs_x, gy = y - d.box_h - d.ofs_y;
      for (int j = 0; j < d.box_h; j++) {
        const int py = gy + j;
        if (py < 0 || py >= s_h) continue;
        for (int i = 0; i < d.box_w; i++) {
          const int px = gx + i;
          if (px < 0 || px >= s_w) continue;
          const uint32_t bit = (uint32_t)(j * d.box_w + i) * (uint32_t)bpp;  // rows are packed, high bits first
          const int v = (bmp[bit >> 3] >> (8 - bpp - (int)(bit & 7))) & mask;
          if (v) fb[(size_t)py * s_w + px] = px565(r, g, b, (uint8_t)(v * 255 / mask));
        }
      }
    }
    pen += d.adv_w;
  }
}

constexpr int kDots = 12, kRing = 64, kDot = 9;

void loader_task(void *) {
  const int cx = s_w / 2, cy = s_h / 2 + 20;
  const int bx0 = cx - kRing - kDot - 2, by0 = cy - kRing - kDot - 2, bx1 = cx + kRing + kDot + 2, by1 = cy + kRing + kDot + 2;
  const uint16_t black = px565(0, 0, 0);
  int full = 2;  // each of the two framebuffers gets the whole screen once, then only the spinner's box
  const uint32_t t0 = millis();
  while (s_loading) {
    uint16_t *fb = p4_screen_direct_begin();
    if (!fb) break;
    int y0 = by0, y1 = by1;
    if (full > 0) {
      fill_rect(fb, 0, 0, s_w - 1, s_h - 1, black);
      draw_text(fb, &elc_vt_56, "LOADING", cx, cy - kRing - 50, 0xFF, 0x5A, 0x1E);
      draw_text(fb, &elc_vt_28, "The first start takes", cx, cy + kRing + 70, 0x9A, 0x8C, 0x80);
      draw_text(fb, &elc_vt_28, "about half a minute", cx, cy + kRing + 100, 0x9A, 0x8C, 0x80);
      y0 = 0;
      y1 = s_h - 1;
      full--;
    } else {
      fill_rect(fb, bx0, by0, bx1, by1, black);
    }
    // A ring of dots, the brightest going round once a second with a fading tail.
    const int head = (int)(((millis() - t0) / (1000 / kDots)) % kDots);
    for (int k = 0; k < kDots; k++) {
      const int behind = (head - k + kDots) % kDots;
      const int a = 255 * (kDots - behind) * (kDots - behind) / (kDots * kDots);
      if (a < 20) continue;
      const float ang = (float)k * 6.2831853f / kDots - 1.5707963f;
      const int dx = cx + (int)lroundf(kRing * cosf(ang)), dy = cy + (int)lroundf(kRing * sinf(ang));
      const uint16_t c = px565(0xFF, 0x46, 0x10, (uint8_t)a);
      for (int y = -kDot; y <= kDot; y++) {
        for (int x = -kDot; x <= kDot; x++) {
          if (x * x + y * y <= kDot * kDot) fb[(size_t)(dy + y) * s_w + dx + x] = c;
        }
      }
    }
    uint16_t *from = fb + (size_t)y0 * s_w;
    esp_cache_msync(from, (size_t)(y1 - y0 + 1) * (size_t)s_w * 2u,
                    ESP_CACHE_MSYNC_FLAG_DIR_C2M | ESP_CACHE_MSYNC_FLAG_UNALIGNED);
    p4_screen_direct_present();
    vTaskDelay(pdMS_TO_TICKS(30));
  }
  xSemaphoreGive(s_loader_done);
  vTaskDelete(nullptr);
}

void loading_start() {
  if (!s_loader_done) s_loader_done = xSemaphoreCreateBinary();
  if (!s_loader_done) return;
  s_loading = true;
  if (xTaskCreatePinnedToCore(loader_task, "doomload", 4096, nullptr, uxTaskPriorityGet(nullptr), nullptr,
                              1 - xPortGetCoreID()) != pdPASS) {
    s_loading = false;
  }
}

void loading_stop() {
  if (!s_loading) return;
  s_loading = false;
  xSemaphoreTake(s_loader_done, portMAX_DELAY);
}

}  // namespace

// ---- doomgeneric platform layer ------------------------------------------------------------------------------------

extern "C" void DG_Init() {}

extern "C" void DG_DrawFrame() {
  if (s_state != State::Running || !s_scaler_ok || s_loading) return;
  uint16_t *fb = p4_screen_direct_begin();
  if (!fb) return;
  if (s_clear_frames > 0) {
    doom_scaler_clear(&s_scaler, fb);
    s_clear_frames--;
  }
  uint8_t rgb[256 * 3];
  doom_engine_palette(rgb);
  const ColorGain &wb = p4_screen_color();  // direct mode bypasses LVGL, and with it the white balance
  if (!wb.neutral()) {
    for (int i = 0; i < 256; i++) {
      rgb[i * 3] = (uint8_t)(rgb[i * 3] * wb.r() / 255);
      rgb[i * 3 + 1] = (uint8_t)(rgb[i * 3 + 1] * wb.g() / 255);
      rgb[i * 3 + 2] = (uint8_t)(rgb[i * 3 + 2] * wb.b() / 255);
    }
  }
  doom_palette_to_rgb565(rgb, s_pal565);
  doom_scaler_draw(&s_scaler, doom_engine_frame(), s_pal565, fb);
  esp_cache_msync(fb, (size_t)s_w * (size_t)s_h * 2u, ESP_CACHE_MSYNC_FLAG_DIR_C2M | ESP_CACHE_MSYNC_FLAG_UNALIGNED);
  p4_screen_direct_present();
  s_frames++;
}

extern "C" void DG_SleepMs(uint32_t ms) { delay(ms); }

extern "C" uint32_t DG_GetTicksMs() { return millis(); }

extern "C" int DG_GetKey(int *pressed, unsigned char *key) {
  return doom_keys_next(&s_keys, doom_engine_gametic(), pressed, key) ? 1 : 0;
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
    loading_start();
    static char a0[] = "doom", a1[] = "-iwad";
    static char *argv[] = {a0, a1, iwad, nullptr};
    const int r = doom_engine_create(3, argv);
    loading_stop();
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
  release_all();  // the queue stays: it may hold the last game's releases, which the engine has yet to see
  s_last_remote = 0;
  s_started_ms = millis();
  s_blind_end_ms = s_started_ms;  // the first start has just loaded the IWAD, some 30 s
  s_frames = 0;
  s_stop_reason[0] = '\0';
  center_doom_sound_start();
  Serial.printf("[doom] running (started by %s)\n", who);
  return true;
}

void center_doom_stop(const char *why) {
  if (s_state != State::Running) return;
  release_all();
  char sound[112];
  center_doom_sound_describe(sound, sizeof(sound));
  center_doom_sound_stop();
  give_screen();
  s_state = State::Off;
  snprintf(s_stop_reason, sizeof(s_stop_reason), "%s", why);
  const uint32_t secs = (millis() - s_started_ms) / 1000u;
  Serial.printf("[doom] back to the gauges: %s (%u frames in %u s)\n", why, (unsigned)s_frames, (unsigned)secs);
  if (ElcChannels *ch = chan_screen()) {  // and on the bus, for a bench with no cable on this board
    ElcLogLine l;
    snprintf(l.text, sizeof(l.text), "doom ended: %s; %s", why, sound);
    ElcChWriter w;
    elc_log_encode(l, w);
    ch->send(ELC_CH_LOG, w);
  }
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
  const uint32_t t0 = millis();
  const int r = doom_engine_tick();
  if (millis() - t0 > kBlindMs) s_blind_end_ms = millis();  // a level loaded
  if (r == DOOM_ENGINE_QUIT) {
    center_doom_stop("Quit Game");
  } else if (r == DOOM_ENGINE_ERROR) {
    center_doom_stop("engine error");
    s_state = State::Broken;
  }
}

void center_doom_game_input(const ElcCanGameInput &g) {
  if (s_have_seq && g.seq == s_last_seq) return;  // a repeat (a start request may come more than once)
  s_have_seq = true;
  s_last_seq = g.seq;
  if (g.flags & ELC_GAME_START) {
    char why[96];
    if (s_state != State::Running) center_doom_request("the speedometer hold", why, sizeof(why));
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
    char sound[112];
    center_doom_sound_describe(sound, sizeof(sound));
    snprintf(reply, n, "doom: %s%s; engine %s; %s: %s; last stop: %s; %u frames in %u s; %s",
             s_state == State::Running ? "running" : s_state == State::Broken ? "broken: " : "off",
             s_state == State::Broken ? doom_engine_error() : "", s_created ? "loaded" : "not loaded",
             s_state == State::Running ? "lock" : "may start", lock ? lock : (s_state == State::Running ? "none" : "yes"),
             s_stop_reason[0] ? s_stop_reason : "-", (unsigned)s_frames, (unsigned)secs, sound);
  } else {
    snprintf(reply, n, "doom [start] | doom stop | doom status");
  }
  return true;
}

#endif
