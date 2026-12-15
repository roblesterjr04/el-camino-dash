#include "heading_can.h"

#include <elc_can_ids.h>
#include <math.h>

namespace {
constexpr float kMinSpeedMps = 2.0f;        // 4.5 mph: slower courses wander
constexpr uint32_t kHoldWithoutFixMs = 30000;
bool s_have = false;
float s_deg = 0;
uint32_t s_center_s = 0;  // the center's uptime
uint32_t s_fix_ms = 0;  // the last frame with a fix
}  // namespace

void heading_can_frame(const ElcCanFrame &f, uint32_t now_ms) {
  ElcCanHeartbeat hb;
  if (elc_can_decode_heartbeat(f, hb) && hb.node == ELC_CAN_NODE_CENTER) s_center_s = hb.uptime_s;
  ElcCanGpsMotion m;
  if (!elc_can_decode_gps_motion(f, m) || m.fix_type < 2) return;
  if (s_have && now_ms - s_fix_ms > kHoldWithoutFixMs) s_have = false;
  s_fix_ms = now_ms;
  if (m.speed_mps < kMinSpeedMps) return;
  s_have = true;
  s_deg = m.heading_deg;
}

void heading_can_center_uptime(uint32_t s) { s_center_s = s; }

float heading_can_made_up() {
  const float t = (float)(s_center_s % 240u) / 240.0f * 6.2831853f;
  return fmodf(312.0f + 120.0f * sinf(t) + 360.0f, 360.0f);
}

bool heading_can_get(float *deg, uint32_t now_ms) {
  if (s_have && now_ms - s_fix_ms > kHoldWithoutFixMs) s_have = false;
  *deg = s_deg;
  return s_have;
}
