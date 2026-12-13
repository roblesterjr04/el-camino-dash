#pragma once

// The console as a game controller for the center screen (docs/protocols/can_bus.md, 0x4C0).
//
// At rest it watches the remote for the start code (up up down down left right left right select, each within 2 s of
// the last) and asks the center to start a game; the center decides whether it may (parked, no warning).
// While the center's status says a game runs (0x213 bit5) the console stops acting on its knobs and remote and sends
// them in 0x4C0 every 50 ms instead. No Arduino code: the host tests run it.

#include <stdint.h>

#include <elc_can_codec.h>

#include "console_input.h"

class ConsoleGame {
 public:
  static constexpr uint32_t kCodeGapMs = 2000;  // longest pause between two keys of the start code
  static constexpr uint32_t kSendMs = 50;
  static constexpr int kStartRepeats = 3;       // a start request goes out this many times (one sequence number)

  /**
   * One loop pass. forwarding: the center's status says a game runs. remote_down: the remote button held now.
   * Returns true when the caller should send *out now (forwarded input or a start request).
   * While forwarding the caller must not hand `ev` to the console UI.
   */
  bool poll(const ConsoleInputEvents &ev, RemoteKey remote_down, bool forwarding, uint32_t now_ms, ElcCanGameInput *out);

  /** Feed one remote key the console saw at rest (press or click); true when it completes the start code. */
  bool code_key(RemoteKey k, uint32_t now_ms);

 private:
  uint8_t _code_pos = 0;
  uint32_t _code_ms = 0;
  uint8_t _seq = 0;
  int _start_left = 0;     // start-request frames still to send
  uint32_t _sent_ms = 0;
  int _left = 0, _right = 0;
  uint8_t _events = 0;
  bool _was_forwarding = false;
};
