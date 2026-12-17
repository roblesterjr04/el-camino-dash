#pragma once

// Other modules' firmware updates, as the console overhears them, for the progress band at the bottom of its screen
// (main.cpp, draw_fw_watch). Whoever sends the update (the laptop through this console's USB, a USB-CAN adapter on
// J16), every receiver says what it is doing on its own BULK control ID (docs/protocols/can_channels.md, BULK):
//   INFO (accepted)  the size of what it takes: the number of chunks
//   WANT             the first chunk it still misses: how far it has got
//   END              done (0) or failed (anything else)
// so the console follows any module's update without being part of it. Its own update is drawn by main.cpp
// (elc_fw_esp32), not here: its own frames never come back to it.
// No Arduino dependency: host-tested (test/host/test_fw_watch.cpp).

#include <stddef.h>
#include <stdint.h>

#include <elc_chan.h>

class OledGfx;
struct _lv_font_t;
typedef struct _lv_font_t lv_font_t;

class FwWatch {
 public:
  static const int kMax = 4;
  static const uint32_t kQuietMs = 10000;  // nothing from a receiver this long: it is gone (the writer gives up at 6 s)
  static const uint32_t kShowEndMs = 4000;  // "updated" / "failed" stays this long

  enum class State : uint8_t { Free, Receiving, Done, Failed };
  struct Row {
    State state = State::Free;
    uint8_t node = 0;
    uint8_t session = 0;
    uint32_t chunks = 0;
    uint32_t done = 0;  // chunks received in order (the highest WANT first chunk)
    uint32_t heard_ms = 0;
    /** 0..1000 */
    uint16_t permille() const;
  };

  /** Every complete channel transfer (main.cpp's on_transfer). */
  void transfer(const ElcChTransfer &t, uint32_t now_ms);
  /** Drops receivers that went quiet and finished rows that have been shown long enough. */
  void tick(uint32_t now_ms);
  /** True while any row is to be shown. */
  bool active() const;
  /** The rows to show, receiving first; returns how many. */
  int rows(Row out[kMax]) const;

 private:
  Row *find(uint8_t node);
  Row _r[kMax];
};

/** A module's name for the band, from its node number. */
using FwNameFn = void (*)(uint8_t node, char *out, size_t n);
/** Draws the band along the bottom of the screen (fw_watch_draw.cpp) when w has anything to show. */
void fw_watch_draw(OledGfx &g, const FwWatch &w, const lv_font_t *font, FwNameFn name_of);
