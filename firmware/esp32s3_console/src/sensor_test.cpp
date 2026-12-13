#include "sensor_test.h"

#include <elc_can_ids.h>
#include <elc_sensor_units.h>

#ifndef WHEEL_CIRCUMFERENCE_M
#define WHEEL_CIRCUMFERENCE_M 2.1f
#endif

const SensorTest::Def SensorTest::kDefs[kItems] = {
    {"speed", "Speed", " mph", 0, 120, 1, nullptr},
    {"rpm", "Engine", " rpm", 0, 6000, 100, nullptr},
    {"fuel", "Fuel", "%", 0, 100, 1, nullptr},
    {"temp", "Coolant", " \xC2\xB0" "F", 100, 280, 1, nullptr},
    {"oil", "Oil", " psi", 0, 100, 1, nullptr},
    {"amps", "Charge", "", -100, 100, 5, nullptr},
    {"ign", "Ignition", "", 0, 1, 1, "Off|On"},
    {"alt", "Alternator", "", 0, 1, 1, "Not charging|Charging"},
    {"fault", "Sender fault", "", 0, 7, 1,
     "None|Fuel open|Fuel short|Temp open|Temp short|Oil open|Oil short|Odometer not stored"},
};

const char *const SensorTest::kScenes =
    "Cruising|Idling|Overheating|Low oil pressure|Low fuel|Not charging|Key off|Sweep all gauges";

namespace {
const int16_t kValues[SensorTest::kSceneCount][SensorTest::kItems] = {
    // mph, rpm, fuel, temp, oil, amps, ign, alt, fault
    {55, 2200, 60, 195, 45, 40, 1, 1, 0},
    {0, 700, 60, 190, 20, 20, 1, 1, 0},
    {45, 2000, 60, 255, 40, 40, 1, 1, 0},
    {45, 2000, 60, 200, 4, 40, 1, 1, 0},
    {45, 2000, 6, 195, 45, 40, 1, 1, 0},
    {45, 2000, 60, 195, 45, -40, 1, 0, 0},
    {0, 0, 60, 150, 0, 0, 0, 0, 0},
    {0, 0, 0, 100, 0, -100, 1, 1, 0},
};
// the bits of the sensor card's fault word (sensor_uart.md), in the pick list's order
const uint16_t kFaultBits[] = {0, 1u << 0, 1u << 1, 1u << 2, 1u << 3, 1u << 4, 1u << 5, 1u << 15};
const uint32_t kSweepMs = 20000;  // all the way up and back
}  // namespace

void SensorTest::scene(int n) {
  if (n < 0 || n >= kSceneCount) return;
  _scene = n;
  for (int i = 0; i < kItems; i++) _v[i] = kValues[n][i];
}

bool SensorTest::set(int item, int value) {
  if (item < 0 || item >= kItems || value < kDefs[item].min || value > kDefs[item].max) return false;
  _v[item] = (int16_t)value;
  _scene = -1;
  return true;
}

void SensorTest::start(uint32_t now_ms) {
  if (!_on) _next_ms = _start_ms = now_ms;
  _on = true;
  _touch_ms = now_ms;
}

bool SensorTest::poll(uint32_t now_ms, ElcCanFrame out[ELC_CAN_SENSOR_FRAMES]) {
  if (_on && (int32_t)(now_ms - _touch_ms) > (int32_t)kLeaseMs) _on = false;
  if (!_on || (int32_t)(now_ms - _next_ms) < 0) return false;
  _next_ms = now_ms + kPeriodMs;
  if (_scene == kSweep) {
    const uint32_t t = (now_ms - _start_ms) % kSweepMs, half = kSweepMs / 2;
    const uint32_t up = t < half ? t : kSweepMs - t;
    for (int i = Speed; i <= Amps; i++) {
      _v[i] = (int16_t)(kDefs[i].min + (int32_t)(kDefs[i].max - kDefs[i].min) * (int32_t)up / (int32_t)half);
    }
  }
  ElcCanSensor s;
  s.speed_rpm = (uint32_t)((float)_v[Speed] / 2.236936f / WHEEL_CIRCUMFERENCE_M * 60.0f + 0.5f);
  s.engine_rpm = (uint32_t)_v[Rpm];
  s.pot_adc = elc_units_adc_for(_v[Fuel], 0.0f, 100.0f);
  s.therm_adc = elc_units_adc_for_f(_v[Coolant]);
  s.pressure_adc = elc_units_adc_for(_v[Oil], 0.0f, 100.0f);
  s.voltage_adc = elc_units_adc_for(_v[Amps], -100.0f, 100.0f);
  s.ambient_adc = elc_units_adc_for_f(72.0f);
  s.flags = (uint8_t)((_v[Ignition] ? ELC_SENSOR_FLAG_IGN_ON : 0) | (_v[Charging] ? ELC_SENSOR_FLAG_ALT_OK : 0));
  s.faults = kFaultBits[_v[Fault]];
  s.mpg_average_x10 = 172;
  s.mpg_instant_x10 = _v[Speed] ? 185 : 0;
  s.dte_tenths_mile = (uint32_t)_v[Fuel] * 344u / 10u;  // 20 gallons at 17.2 mpg
  s.has_fuel_economy = true;
  s.seq = _seq++;
  elc_can_encode_sensor(s, out, ELC_CAN_SENSOR_TEST_OFFSET);  // the odometer stays the real one
  return true;
}
