#pragma once

// The compute module heatsink's fan (J5, Q5 low-side on the module's 5 V; GPIO38, 25 kHz PWM). Host-tested.
// The fan follows the hotter of the module's SoC (reported in PONG) and the card's thermistor. It can only run while the
// module's buck is on (its 5 V comes from there), so the controller asks for 0 whenever the buck is off.

#include <stdint.h>

struct AiFanIn {
  bool buck_on = false;       // the module's 5 V is up (the fan has power)
  bool soc_valid = false;     // a PONG arrived recently: soc_c is current
  int8_t soc_c = 0;           // the module's SoC, °C
  int16_t card_x10 = 0;       // the card's thermistor, °C x 10
};

class AiFan {
 public:
  static const int kOnC = 50;            // starts at this temperature ...
  static const int kOffC = 44;           // ... and stops below this one (hysteresis)
  static const int kFullC = 70;          // 100 % from here up
  static const uint8_t kMinDuty = 35;    // % : below this a small 2-wire blower stalls
  static const uint8_t kBlindDuty = 60;  // % while the buck is on but the SoC's temperature is unknown (booting, link down)
  static const uint32_t kKickMs = 500;   // 100 % for this long whenever the fan starts from stopped

  /** Duty in %, 0-100. now_ms: millis(). */
  uint8_t poll(const AiFanIn &in, uint32_t now_ms);
  bool spinning() const { return _on; }

 private:
  bool _on = false;
  uint32_t _kick_until = 0;
};
