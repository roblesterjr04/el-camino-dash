// Host tests for console_game: forwarding the knobs and remote in 0x4C0.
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
  ev.remote.press = k;
  return ev;
}

// At rest nothing goes out, whatever is pressed: the game starts from the speedometer, not the remote.
static void test_at_rest() {
  ConsoleGame g;
  ElcCanGameInput gi;
  uint32_t t = 1000;
  for (RemoteKey k : {RemoteKey::Up, RemoteKey::Up, RemoteKey::Down, RemoteKey::Down, RemoteKey::Left, RemoteKey::Right,
                      RemoteKey::Left, RemoteKey::Right, RemoteKey::Select}) {
    CHECK(!g.poll(press(k), k, false, t += 200, &gi));
  }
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
  // The Sirius remote's SEL fires and its MUTE opens doors.
  ConsoleGame sirius;
  CHECK(sirius.poll(ConsoleInputEvents(), RemoteKey::Sel, true, t, &gi) && gi.remote == (uint8_t)RemoteKey::Select);
  CHECK(sirius.poll(ConsoleInputEvents(), RemoteKey::Mute, true, t + 50, &gi) && gi.remote == (uint8_t)RemoteKey::Play);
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
}

int main() {
  test_at_rest();
  test_forwarding();
  if (g_failures) {
    std::printf("%d FAILED\n", g_failures);
    return 1;
  }
  std::printf("all console game tests passed\n");
  return 0;
}
