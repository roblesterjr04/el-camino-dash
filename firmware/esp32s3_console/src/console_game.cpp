#include "console_game.h"

namespace {

const RemoteKey kCode[] = {RemoteKey::Up,   RemoteKey::Up,    RemoteKey::Down, RemoteKey::Down,  RemoteKey::Left,
                           RemoteKey::Right, RemoteKey::Left, RemoteKey::Right, RemoteKey::Select};
constexpr uint8_t kCodeLen = sizeof(kCode) / sizeof(kCode[0]);

int8_t clamp8(int v) { return (int8_t)(v > 127 ? 127 : v < -127 ? -127 : v); }

}  // namespace

bool ConsoleGame::code_key(RemoteKey k, uint32_t now_ms) {
  if (k == RemoteKey::None) return false;
  if (_code_pos && now_ms - _code_ms > kCodeGapMs) _code_pos = 0;
  _code_ms = now_ms;
  if (k == kCode[_code_pos]) {
    if (++_code_pos == kCodeLen) {
      _code_pos = 0;
      return true;
    }
    return false;
  }
  // A wrong key: it may still start the code (up, up, up, down... keeps the last two ups).
  _code_pos = (k == kCode[0]) ? (_code_pos >= 2 && kCode[_code_pos] == RemoteKey::Down ? 2 : 1) : 0;
  return false;
}

bool ConsoleGame::poll(const ConsoleInputEvents &ev, RemoteKey remote_down, bool forwarding, uint32_t now_ms,
                       ElcCanGameInput *out) {
  if (!forwarding) {
    _was_forwarding = false;
    _left = _right = 0;
    _events = 0;
    const bool by_press = code_key(ev.remote.press, now_ms);  // both always run: each advances the code
    const bool by_click = code_key(ev.remote.click, now_ms);
    if (by_press || by_click) {
      _start_left = kStartRepeats;
      _seq++;
    }
    if (_start_left > 0) {
      _start_left--;
      *out = ElcCanGameInput();
      out->flags = ELC_GAME_START;
      out->seq = _seq;
      return true;
    }
    return false;
  }

  _start_left = 0;
  _code_pos = 0;
  _left += ev.left_steps;
  _right += ev.right_steps;
  uint8_t e = 0;
  if (ev.left_click) e |= ELC_GAME_EV_LEFT_CLICK;
  if (ev.right_click) e |= ELC_GAME_EV_RIGHT_CLICK;
  if (ev.key_click[0]) e |= ELC_GAME_EV_KEY_L;
  if (ev.key_click[1]) e |= ELC_GAME_EV_KEY_R;
  if (ev.left_hold) e |= ELC_GAME_EV_LEFT_HOLD;
  if (ev.right_hold) e |= ELC_GAME_EV_RIGHT_HOLD;
  if (ev.left_ring < 0) e |= ELC_GAME_EV_RING_L;
  if (ev.left_ring > 0) e |= ELC_GAME_EV_RING_R;
  _events |= e;

  // Every 50 ms, and at once for anything that happened (a knob step or a click should not wait).
  const bool due = !_was_forwarding || now_ms - _sent_ms >= kSendMs || _events || _left || _right;
  _was_forwarding = true;
  if (!due) return false;
  _sent_ms = now_ms;
  *out = ElcCanGameInput();
  out->flags = ELC_GAME_FORWARD;
  out->remote = (uint8_t)remote_down;
  out->left_steps = clamp8(_left);
  out->right_steps = clamp8(_right);
  out->events = _events;
  out->seq = ++_seq;
  _left = _right = 0;
  _events = 0;
  return true;
}
