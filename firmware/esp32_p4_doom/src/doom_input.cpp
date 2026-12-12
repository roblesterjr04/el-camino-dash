#include "doom_input.h"

#include <Arduino.h>
#include <math.h>

#include <p4_touch.h>

extern "C" {
#include "doomkeys.h"
}

namespace {

// ---- Event queue -------------------------------------------------------------------------------------------------

struct KeyEvent {
  uint8_t pressed;
  uint8_t key;
};
constexpr int kQueueLen = 64;
KeyEvent s_queue[kQueueLen];
int s_head = 0, s_tail = 0;

void push(bool pressed, uint8_t key) {
  const int next = (s_head + 1) % kQueueLen;
  if (next == s_tail) {
    return;  // full: drop (the engine drains it every tic)
  }
  s_queue[s_head] = {(uint8_t)(pressed ? 1 : 0), key};
  s_head = next;
}

// ---- Held keys (touch and serial both drive these) -----------------------------------------------------------------

// Keys a source may hold down. Each source keeps its own bitmask; the union is what Doom sees.
const uint8_t kHoldable[] = {KEY_UPARROW, KEY_DOWNARROW, KEY_LEFTARROW, KEY_RIGHTARROW, KEY_FIRE,
                             KEY_STRAFE_L, KEY_STRAFE_R, KEY_RSHIFT};
constexpr int kNumHoldable = sizeof(kHoldable) / sizeof(kHoldable[0]);
uint32_t s_touch_held = 0;
uint32_t s_serial_held = 0;
uint32_t s_sent_held = 0;

int hold_bit(uint8_t key) {
  for (int i = 0; i < kNumHoldable; i++) {
    if (kHoldable[i] == key) return i;
  }
  return -1;
}

void sync_held() {
  const uint32_t want = s_touch_held | s_serial_held;
  const uint32_t diff = want ^ s_sent_held;
  for (int i = 0; i < kNumHoldable; i++) {
    if (diff & (1u << i)) {
      push((want >> i) & 1u, kHoldable[i]);
    }
  }
  s_sent_held = want;
}

void tap(uint8_t key) {
  push(true, key);
  push(false, key);
}

// ---- Touch ---------------------------------------------------------------------------------------------------------
//
// The glass is one circle of radius R around the panel's centre:
//   centre disc (r < 0.24 R): tap = ENTER + USE (menus, doors, switches); hold > 180 ms = FIRE while held
//   top of the rim (r > 0.86 R, within 35° of 12 o'clock): tap = ESC (menu)
//   anywhere else: a d-pad. Up = forward, down = back, left/right = turn; diagonals press both. The arrows also
//   move the menu cursor.
// One finger only (p4_touch reports one point), so moving and firing take turns; the serial keys can do both.

bool s_touch = false;
int s_cx = 0, s_cy = 0;
float s_r = 1.0f;
bool s_was_down = false;
uint32_t s_down_ms = 0;
enum class Zone : uint8_t { None, Centre, Rim, Pad };
Zone s_zone = Zone::None;
uint32_t s_last_touch_poll = 0;

constexpr float kCentre = 0.24f;
constexpr float kRim = 0.86f;
constexpr uint32_t kFireHoldMs = 180;
constexpr float kPadAxis = 0.38f;  // component of the unit direction that counts as pressing that arrow

Zone zone_of(int16_t x, int16_t y, float *nx, float *ny) {
  const float dx = (float)(x - s_cx), dy = (float)(y - s_cy);
  const float r = sqrtf(dx * dx + dy * dy);
  const float rn = r / s_r;
  *nx = r > 0 ? dx / r : 0;
  *ny = r > 0 ? dy / r : 0;
  if (rn < kCentre) return Zone::Centre;
  if (rn > kRim && *ny < -0.82f) return Zone::Rim;  // cos 35° ≈ 0.82
  return Zone::Pad;
}

void poll_touch() {
  int16_t x = 0, y = 0;
  bool down = false;
  p4_touch_sample(&x, &y, &down);
  const uint32_t now = millis();

  if (down && !s_was_down) {
    float nx, ny;
    s_zone = zone_of(x, y, &nx, &ny);
    s_down_ms = now;
  }

  uint32_t held = 0;
  if (down) {
    float nx, ny;
    const Zone z = zone_of(x, y, &nx, &ny);
    // The zone is the one the finger landed in; on the pad the direction follows the finger.
    if (s_zone == Zone::Pad && z != Zone::Centre) {
      // Sliding from the pad into the centre releases the arrows; sliding back presses them again.
      if (ny < -kPadAxis) held |= 1u << hold_bit(KEY_UPARROW);
      if (ny > kPadAxis) held |= 1u << hold_bit(KEY_DOWNARROW);
      if (nx < -kPadAxis) held |= 1u << hold_bit(KEY_LEFTARROW);
      if (nx > kPadAxis) held |= 1u << hold_bit(KEY_RIGHTARROW);
    } else if (s_zone == Zone::Centre && now - s_down_ms >= kFireHoldMs) {
      held |= 1u << hold_bit(KEY_FIRE);
    }
  } else if (s_was_down) {
    if (s_zone == Zone::Centre && now - s_down_ms < kFireHoldMs) {
      tap(KEY_ENTER);
      tap(KEY_USE);
    } else if (s_zone == Zone::Rim) {
      tap(KEY_ESCAPE);
    }
    s_zone = Zone::None;
  }
  s_was_down = down;
  s_touch_held = held;
}

// ---- Serial console ------------------------------------------------------------------------------------------------
//
// A terminal sends characters, not key-up events: a movement key is held for kSerialHoldMs after its last character
// (the terminal's auto-repeat keeps it held). Other keys are tapped.
//   w / up arrow    forward          s / down arrow   back
//   a / left arrow  turn left        d / right arrow  turn right
//   q / e           strafe left / right                  r  run (toggle)
//   f / ctrl-f      fire             space            use (doors, switches)
//   enter           menu select      esc              menu       tab  map
//   1-7 weapons, y / n (answers), anything else printable is passed through

constexpr uint32_t kSerialHoldMs = 160;
uint32_t s_serial_until[kNumHoldable] = {};
bool s_run_toggle = false;

enum class Esc : uint8_t { None, Got1B, GotBracket };
Esc s_esc = Esc::None;
uint32_t s_esc_ms = 0;

void serial_hold(uint8_t key) {
  const int b = hold_bit(key);
  if (b >= 0) s_serial_until[b] = millis() + kSerialHoldMs;
}

void serial_char(uint8_t c) {
  switch (c) {
    case 'w': case 'W': serial_hold(KEY_UPARROW); return;
    case 's': case 'S': serial_hold(KEY_DOWNARROW); return;
    case 'a': case 'A': serial_hold(KEY_LEFTARROW); return;
    case 'd': case 'D': serial_hold(KEY_RIGHTARROW); return;
    case 'q': case 'Q': serial_hold(KEY_STRAFE_L); return;
    case 'e': case 'E': serial_hold(KEY_STRAFE_R); return;
    case 'f': case 'F': case 0x06: serial_hold(KEY_FIRE); return;
    case 'r': case 'R': s_run_toggle = !s_run_toggle; return;
    case ' ': tap(KEY_USE); return;
    case '\r': case '\n': tap(KEY_ENTER); return;
    case '\t': tap(KEY_TAB); return;
    case 0x7f: case 0x08: tap(KEY_BACKSPACE); return;
    default:
      if (c >= 0x20 && c < 0x7f) tap((uint8_t)tolower(c));
      return;
  }
}

void poll_serial() {
  const uint32_t now = millis();
  while (Serial.available() > 0) {
    const int c = Serial.read();
    if (c < 0) break;
    if (s_esc == Esc::Got1B) {
      if (c == '[' || c == 'O') {
        s_esc = Esc::GotBracket;
        continue;
      }
      tap(KEY_ESCAPE);
      s_esc = Esc::None;
    } else if (s_esc == Esc::GotBracket) {
      s_esc = Esc::None;
      switch (c) {
        case 'A': serial_hold(KEY_UPARROW); break;
        case 'B': serial_hold(KEY_DOWNARROW); break;
        case 'C': serial_hold(KEY_RIGHTARROW); break;
        case 'D': serial_hold(KEY_LEFTARROW); break;
        default: break;
      }
      continue;
    }
    if (c == 0x1b) {
      s_esc = Esc::Got1B;
      s_esc_ms = now;
      continue;
    }
    serial_char((uint8_t)c);
  }
  // A lone ESC (nothing followed within 40 ms) is the Escape key, not the start of an arrow.
  if (s_esc == Esc::Got1B && now - s_esc_ms > 40) {
    tap(KEY_ESCAPE);
    s_esc = Esc::None;
  }

  uint32_t held = 0;
  for (int i = 0; i < kNumHoldable; i++) {
    if ((int32_t)(s_serial_until[i] - now) > 0) held |= 1u << i;
  }
  if (s_run_toggle) held |= 1u << hold_bit(KEY_RSHIFT);
  s_serial_held = held;
}

}  // namespace

void doom_input_begin(int panel_w, int panel_h, bool touch) {
  s_touch = touch;
  s_cx = panel_w / 2;
  s_cy = panel_h / 2;
  s_r = (float)(panel_w < panel_h ? panel_w : panel_h) / 2.0f;
}

void doom_input_poll() {
  const uint32_t now = millis();
  if (s_touch && now - s_last_touch_poll >= 10) {
    s_last_touch_poll = now;
    poll_touch();
  }
  poll_serial();
  sync_held();
}

bool doom_input_next(int *pressed, unsigned char *key) {
  if (s_tail == s_head) {
    return false;
  }
  *pressed = s_queue[s_tail].pressed;
  *key = s_queue[s_tail].key;
  s_tail = (s_tail + 1) % kQueueLen;
  return true;
}
