#pragma once

// What the console's web page (fw_portal.h) shows and changes besides firmware: Diagnostics (the boards on the bus, CAN
// counters, sensors, GPS, audio, the active warnings) and Settings (the OLED menu's Display page and the audio card's
// equaliser). It reads ConsoleUi's state and changes settings the way the knobs do, so the page and the OLED menu cannot
// disagree. JSON text in and out, no Arduino code: host-tested (test/host/test_console_web.cpp).

#include <elc_can.h>
#include <elc_chan.h>
#include <elc_chan_msg.h>
#include <stdint.h>

#include <string>

#include "console_ui.h"
#include "sensor_test.h"

/** What only the board knows, filled in by the firmware for each request. */
struct ConsoleWebBoard {
  ElcCanStats can;
  const ElcCanNodeInfo *(*node)(uint8_t node) = nullptr;  // the last heartbeat of a node
  uint32_t heap_free = 0, heap_low = 0;                   // bytes, now and the lowest since boot
  const char *reset = "";                                 // why the last run ended
  const char *slot = "";                                  // the running app slot
};

class ConsoleWeb {
 public:
  ConsoleWeb(ConsoleUi &ui, ElcChannels &ch) : _ui(ui), _ch(ch) {}

  /** Every complete channel transfer: keeps the warnings the boards publish on ALERT. */
  void transfer(const ElcChTransfer &t, uint32_t now_ms);

  std::string diagnostics(const ConsoleWebBoard &b, uint32_t now_ms);
  std::string settings(uint32_t now_ms) const;
  /** The Test tab: made-up sensor readings (sensor_test.h). Asking for it also keeps them going. */
  std::string test(uint32_t now_ms);
  SensorTest &sensor_test() { return _test; }
  /** Changes one setting by its id from settings() or test(). Null when it was sent, else why not. */
  const char *set(const char *id, const char *value, uint32_t now_ms);

 private:
  static const int kTexts = 48;
  struct Text {
    uint8_t node = 0, alert = 0, severity = 0;  // node 0 = free
    char text[49] = {0};
  };
  struct Source {
    uint32_t ms = 0, active = 0, asked_ms = 0;
    uint8_t generation = 0;
  };
  const Text *find(uint8_t node, uint8_t alert) const;
  void ask(uint8_t node, uint32_t now_ms);
  const char *node_name(uint8_t node, char *buf, size_t n) const;

  ConsoleUi &_ui;
  ElcChannels &_ch;
  Text _text[kTexts];
  Source _src[32];
  const char *set_test(const char *id, int v, uint32_t now_ms);
  SensorTest _test;
};
