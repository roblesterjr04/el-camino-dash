// Minimal Arduino stand-in so sensor_packet.cpp can be unit-tested on the host (see run_tests.sh).
#pragma once

#include <cstddef>
#include <cstdint>
#include <deque>
#include <vector>

static const uint32_t SERIAL_8N1 = 0;
extern uint32_t g_millis;
inline uint32_t millis() { return g_millis; }

class HardwareSerial {
 public:
  void setRxBufferSize(size_t) {}
  void begin(unsigned long, uint32_t, int, int) {}
  int available() { return (int)rx.size(); }
  int read() {
    if (rx.empty()) {
      return -1;
    }
    const uint8_t c = rx.front();
    rx.pop_front();
    return c;
  }
  size_t write(uint8_t c) {
    tx.push_back(c);
    return 1;
  }
  void feed(const std::vector<uint8_t> &bytes) { rx.insert(rx.end(), bytes.begin(), bytes.end()); }

  std::deque<uint8_t> rx;
  std::vector<uint8_t> tx;
};
