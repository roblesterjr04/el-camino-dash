// Host tests for console_game: the start code and forwarding the knobs and remote in 0x4C0.
#include <cstdio>
#include <initializer_list>

#include "console_game.h"

static int g_failures = 0;
#define CHECK(cond)                                                 \
  do {                                                              \
    if (!(cond)) {                                                  \
      std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);   \
      g_failures++;                                                 \
    }                                                               \
  } while (0)

static ConsoleInputEvents press(RemoteKey k) {
  ConsoleInputEvents ev;
  if (k == RemoteKey::Up || k == RemoteKey::Down) ev.remote.press = k;
  else ev.remote.click = k;
  return ev;
}

static void test_start_code() {
  ConsoleGame g;
  ElcCanGameInput gi;
  uint32_t t = 1000;
  const RemoteKey code[] = {RemoteKey::Up,   RemoteKey::Up,    RemoteKey::Down, RemoteKey::Down,  RemoteKey::Left,
                            RemoteKey::Right, RemoteKey::Left, RemoteKey::Right, RemoteKey::Select};
  // An extra Up first (up up up down ...) still counts.
  CHECK(!g.poll(press(RemoteKey::Up), RemoteKey::None, false, t, &gi));
  for (int i = 0; i < 9; i++) {
    t += 300;
    const bool sent = g.poll(press(code[i]), RemoteKey::None, false, t, &gi);
    CHECK(sent == (i == 8));  // only the last key completes it
  }
  CHECK(gi.flags == ELC_GAME_START);
  const uint8_t seq = gi.seq;
  int repeats = 1;
  while (g.poll(ConsoleInputEvents(), RemoteKey::None, false, t, &gi)) {
    CHECK(gi.flags == ELC_GAME_START && gi.seq == seq);  // the same request again
    repeats++;
  }
  CHECK(repeats == ConsoleGame::kStartRepeats);

  // Too slow between keys: no start.
  ConsoleGame slow;
  t = 1000;
  bool any = false;
  for (RemoteKey k : code) {
    t += ConsoleGame::kCodeGapMs + 1;
    any |= slow.poll(press(k), RemoteKey::None, false, t, &gi);
  }
  CHECK(!any);

  // A wrong key in the middle starts over.
  ConsoleGame wrong;
  t = 1000;
  any = false;
  for (int i = 0; i < 9; i++) {
    t += 100;
    any |= wrong.poll(press(i == 5 ? RemoteKey::Menu : code[i]), RemoteKey::None, false, t, &gi);
  }
  CHECK(!any);
}

static void test_forwarding() {
  ConsoleGame g;
  ElcCanGameInput gi;
  uint32_t t = 5000;
  // The first pass while forwarding sends at once.
  CHECK(g.poll(ConsoleInputEvents(), RemoteKey::Up, true, t, &gi));
  CHECK(gi.flags == ELC_GAME_FORWARD && gi.remote == (uint8_t)RemoteKey::Up && gi.events == 0);
  const uint8_t s0 = gi.seq;
  // Nothing new 10 ms later: wait for the 50 ms tick.
  CHECK(!g.poll(ConsoleInputEvents(), RemoteKey::Up, true, t + 10, &gi));
  CHECK(g.poll(ConsoleInputEvents(), RemoteKey::Up, true, t + 50, &gi));
  CHECK(gi.seq == (uint8_t)(s0 + 1));
  // A knob step and a click go at once, counted in that frame only.
  ConsoleInputEvents ev;
  ev.right_steps = -2;
  ev.right_click = true;
  ev.key_click[1] = true;
  ev.left_ring = -1;
  CHECK(g.poll(ev, RemoteKey::None, true, t + 55, &gi));
  CHECK(gi.right_steps == -2 && gi.left_steps == 0 && gi.remote == 0);
  CHECK(gi.events == (ELC_GAME_EV_RIGHT_CLICK | ELC_GAME_EV_KEY_R | ELC_GAME_EV_RING_L));
  CHECK(g.poll(ConsoleInputEvents(), RemoteKey::None, true, t + 110, &gi));
  CHECK(gi.right_steps == 0 && gi.events == 0);
  // The start code is not watched while forwarding.
  ConsoleGame h;
  bool start = false;
  for (RemoteKey k : {RemoteKey::Up, RemoteKey::Up, RemoteKey::Down, RemoteKey::Down, RemoteKey::Left, RemoteKey::Right,
                      RemoteKey::Left, RemoteKey::Right, RemoteKey::Select}) {
    t += 200;
    if (h.poll(press(k), k, true, t, &gi) && (gi.flags & ELC_GAME_START)) start = true;
  }
  CHECK(!start);
}

int main() {
  test_start_code();
  test_forwarding();
  if (g_failures) {
    std::printf("%d FAILED\n", g_failures);
    return 1;
  }
  std::printf("all console game tests passed\n");
  return 0;
}
