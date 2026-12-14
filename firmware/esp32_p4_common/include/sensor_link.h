#pragma once

#include <Arduino.h>

#include <demo_drive.h>
#include <elc_can_codec.h>
#include <sensor_packet.h>

// A frame older than this counts as "no data" (sensor_pack sends every 50 ms).
#ifndef SENSOR_PACKET_STALE_MS
#define SENSOR_PACKET_STALE_MS 400u
#endif

// Only ONE board should send the 0xA5 keepalive back to the sensor pack (the center): three push-pull TX pins
// tied to one RX would fight. This is the default; the unified display firmware sets it at run time
// (setKeepalive) from the board's position. Boards with it off never write to the UART.
#ifndef SENSOR_LINK_KEEPALIVE
#define SENSOR_LINK_KEEPALIVE 0
#endif
#ifndef SENSOR_LINK_KEEPALIVE_MS
#define SENSOR_LINK_KEEPALIVE_MS 350u
#endif

// Test data older than this is dropped, and the real sensors are back.
#ifndef SENSOR_TEST_STALE_MS
#define SENSOR_TEST_STALE_MS 1000u
#endif

/**
 * Owns the sensor_pack UART on a gauge board: parses frames, keeps the last good one, tracks
 * staleness, and (optionally) sends the keepalive byte. Replaces the per-app copies of this logic.
 */
class SensorLink {
 public:
  void begin(HardwareSerial &ser, int rx_pin, int tx_pin);

  /** Drain the UART; returns true if at least one new frame arrived. Safe to call several times per loop. */
  bool poll();

  /** A frame arrived within SENSOR_PACKET_STALE_MS. */
  bool fresh() const;
  bool everReceived() const { return _have; }
  uint32_t ageMs() const { return _have ? (millis() - _last_ms) : UINT32_MAX; }

  /** Last good frame (may be stale — check fresh()). */
  const SensorPacketValues &last() const { return _held; }

  /** Derived gauge values; when stale, valid=false and values are at rest (0 / cold). */
  SensorDerived derived() const;

  /** Odometer from the sensor pack, if fresh and known. */
  bool odometerMiles(float *out) const;

  /** Frames received in the last full second. */
  uint32_t framesPerSec() const { return _fps; }
  const SensorPacketParser &parser() const { return _parser; }

  bool takeTextLine(char *out, size_t cap) { return _parser.takePendingTextLine(out, cap); }

  /** Bench demo: replace sensor-pack frames with a simulated 60 s drive cycle (20 Hz). The UART is still
   *  drained so nothing piles up; real frames are ignored until demo is switched off. */
  void setDemo(bool on);
  bool demo() const { return _demo; }

  /** Sensor frames from the bus (0x100..0x104: the center re-sending its UART, or a USB relay): used only while
   *  this board's own UART is silent, so the UART always wins. The next poll() reports them as a new frame. */
  void feedBus(const ElcCanSensor &s);
  /** The frame last() holds came from the bus (the center must not send it back out). */
  bool fromBus() const { return _from_bus; }

  /** Test data from the bus (0x108..0x10C). Wins over everything, the UART too, until none came for
   *  SENSOR_TEST_STALE_MS. An unknown odometer keeps showing the real one. */
  void feedTest(const ElcCanSensor &s);
  /** The values are test data: the screen must say so. */
  bool testing() const { return _testing; }

  /** Send the 0xA5 keepalive (the center only). */
  void setKeepalive(bool on) { _keepalive = on; }

 private:
  DemoDrive _drive;
  uint32_t _fps = 0;
  uint32_t _fps_count = 0;
  uint32_t _fps_t0 = 0;
  bool _demo = false;
  uint32_t _demo_next_ms = 0;
  SensorPacketParser _parser;
  HardwareSerial *_ser = nullptr;
  SensorPacketValues _held{};
  uint32_t _last_ms = 0;
  uint32_t _last_keepalive_ms = 0;
  bool _have = false;
  uint32_t _uart_ms = 0;
  bool _have_uart = false;
  SensorPacketValues _test{};
  uint32_t _test_ms = 0;
  bool _test_pending = false;
  bool _testing = false;
  uint32_t _real_odo = ODOMETER_UNKNOWN;
  SensorPacketValues _bus{};
  bool _bus_pending = false;
  bool _from_bus = false;
  bool _keepalive = SENSOR_LINK_KEEPALIVE;
};
