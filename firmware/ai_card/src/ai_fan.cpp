#include "ai_fan.h"

uint8_t AiFan::poll(const AiFanIn &in, uint32_t now_ms) {
  if (!in.buck_on) {
    _on = false;
    return 0;
  }
  const int card_c = in.card_x10 / 10;
  int want;  // duty before the kick, %
  if (!in.soc_valid) {
    want = kBlindDuty;  // booting or no PONG: run it rather than guess
    if (card_c >= kFullC) want = 100;
  } else {
    const int t = in.soc_c > card_c ? in.soc_c : card_c;
    if (_on ? t < kOffC : t < kOnC) {
      want = 0;
    } else if (t >= kFullC) {
      want = 100;
    } else {
      const int from = t < kOnC ? kOnC : t;  // between kOffC and kOnC while on: the minimum
      want = kMinDuty + (100 - kMinDuty) * (from - kOnC) / (kFullC - kOnC);
    }
  }
  if (want == 0) {
    _on = false;
    return 0;
  }
  if (!_on) {
    _on = true;
    _kick_until = now_ms + kKickMs;
  }
  return (int32_t)(now_ms - _kick_until) < 0 ? 100 : (uint8_t)want;
}
