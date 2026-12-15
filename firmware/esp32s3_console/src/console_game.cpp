#include "console_game.h"

namespace {

// The Sirius remote has no Select or Play: in a game its SEL is Select (fire, OK in Doom's menus)
// and its MUTE is Play (use / open).
RemoteKey game_key(RemoteKey k) {
  if (k == RemoteKey::Sel) return RemoteKey::Select;
  if (k == RemoteKey::Mute) return RemoteKey::Play;
  return k;
}

int8_t clamp8(int v) { return (int8_t)(v > 127 ? 127 : v < -127 ? -127 : v); }

}  // namespace

bool ConsoleGame::poll(const ConsoleInputEvents &ev, RemoteKey remote_down, bool forwarding, uint32_t now_ms,
                       ElcCanGameInput *out) {
  if (!forwarding) {
    _was_forwarding = false;
    _left = _right = 0;
    _events = 0;
    return false;
  }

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
  out->remote = (uint8_t)game_key(remote_down);
  out->left_steps = clamp8(_left);
  out->right_steps = clamp8(_right);
  out->events = _events;
  out->seq = ++_seq;
  _left = _right = 0;
  _events = 0;
  return true;
}
