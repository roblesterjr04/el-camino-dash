#pragma once

// The console as a game controller for the center screen (docs/protocols/can_bus.md, 0x4C0).
//
// While the center's status says a game runs (0x213 bit5) the console stops acting on its knobs and remote and sends
// them in 0x4C0 every 50 ms instead. No Arduino code: the host tests run it.

#include <stdint.h>

#include <elc_can_codec.h>

#include "console_input.h"

class ConsoleGame {
 public:
  static constexpr uint32_t kSendMs = 50;

  /**
   * One loop pass. forwarding: the center's status says a game runs. remote_down: the remote button held now.
   * Returns true when the caller should send *out now (forwarded input; never at rest).
   * While forwarding the caller must not hand `ev` to the console UI.
   */
  bool poll(const ConsoleInputEvents &ev, RemoteKey remote_down, bool forwarding, uint32_t now_ms, ElcCanGameInput *out);

 private:
  uint8_t _seq = 0;
  uint32_t _sent_ms = 0;
  int _left = 0, _right = 0;
  uint8_t _events = 0;
  bool _was_forwarding = false;
};
