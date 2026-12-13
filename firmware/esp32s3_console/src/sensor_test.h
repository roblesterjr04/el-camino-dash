#pragma once

// Made-up sensor readings for trying the gauges and warnings (the web page's Test tab). While it runs the console sends
// them as test frames (0x108..0x10C, can_bus.md) 10 times a second; the screens show them over the real sensors with a
// TEST DATA badge, and go back to the real ones a second after they stop. No Arduino code: host-tested.

#include <elc_can_codec.h>
#include <stdint.h>

class SensorTest {
 public:
  enum Item : uint8_t { Speed, Rpm, Fuel, Coolant, Oil, Amps, Ignition, Charging, Fault, kItems };
  struct Def {
    const char *id, *label, *unit;
    int16_t min, max, step;
    const char *options;  // "a|b|c" for a pick list, else null
  };
  static const Def kDefs[kItems];
  static const char *const kScenes;  // "Cruising|Idling|..."
  static const int kSceneCount = 8;
  static const int kSweep = 7;       // the scene that moves by itself
  static const uint32_t kPeriodMs = 100;
  static const uint32_t kLeaseMs = 30000;  // stops by itself when the page has not asked for this long

  SensorTest() { scene(0); }
  bool on() const { return _on; }
  int value(int item) const { return _v[item]; }
  int scene() const { return _scene; }  // -1 once a value was changed by hand
  void scene(int n);
  /** False if out of range. */
  bool set(int item, int value);
  void start(uint32_t now_ms);
  void stop() { _on = false; }
  /** The page is still open. */
  void touch(uint32_t now_ms) { _touch_ms = now_ms; }
  /** True when a set of frames is due: send all of them. */
  bool poll(uint32_t now_ms, ElcCanFrame out[ELC_CAN_SENSOR_FRAMES]);

 private:
  int16_t _v[kItems] = {0};
  int _scene = 0;
  bool _on = false;
  uint8_t _seq = 0;
  uint32_t _touch_ms = 0, _next_ms = 0, _start_ms = 0;
};
