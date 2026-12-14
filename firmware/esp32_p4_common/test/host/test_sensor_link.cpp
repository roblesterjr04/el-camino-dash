// Host tests for SensorLink: which source the gauges show (the sensor card's UART, the bus, test data). ./run_tests.sh

#include <sensor_link.h>

#include <cstdio>

uint32_t g_millis = 1000;
static int g_failures = 0;
#define CHECK(cond)                                                 \
  do {                                                              \
    if (!(cond)) {                                                  \
      std::printf("  FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
      g_failures++;                                                 \
    }                                                               \
  } while (0)

static std::vector<uint8_t> uart(uint32_t rpm, uint32_t odo) {
  std::vector<uint8_t> p;
  auto be = [&](uint32_t v, int bytes) {
    for (int i = bytes - 1; i >= 0; i--) p.push_back((uint8_t)(v >> (8 * i)));
  };
  for (int i = 0; i < 5; i++) be(500, 2);
  be(0, 4);
  be(rpm, 4);
  be(3, 1);
  be(0, 2);
  be(odo, 4);
  be(0, 2);
  be(0, 2);
  be(0, 4);
  uint8_t x = 0;
  for (uint8_t b : p) x ^= b;
  std::vector<uint8_t> f = {SENSOR_SYNC0, SENSOR_SYNC1};
  f.insert(f.end(), p.begin(), p.end());
  f.push_back(x);
  return f;
}

int main() {
  HardwareSerial ser;
  SensorLink l;
  l.begin(ser, 5, -1);
  ElcCanSensor bus, test;
  bus.engine_rpm = 1111;
  test.engine_rpm = 5000;

  ser.feed(uart(800, 12345));
  CHECK(l.poll() && l.last().engine_rpm == 800 && !l.testing());
  l.feedBus(bus);  // the UART wins over the bus
  CHECK(!l.poll() && l.last().engine_rpm == 800);

  // test data wins over the UART, which goes on arriving; the real odometer stays, and the center passes it on
  for (int i = 0; i < 20; i++) {
    g_millis += 100;
    l.feedTest(test);
    ser.feed(uart(800, 12346));
    l.feedBus(bus);
    CHECK(l.poll() && l.last().engine_rpm == 5000 && l.testing() && !l.fromBus());
  }
  float mi = 0;
  CHECK(l.odometerMiles(&mi) && mi > 1234.5f && mi < 1234.7f);

  // it stops: the real readings are back within about a second, and nothing is left over without them
  g_millis += 900;
  ser.feed(uart(810, 12346));
  l.poll();
  CHECK(l.testing() && l.last().engine_rpm == 5000 && !l.fresh());
  g_millis += 200;
  ser.feed(uart(820, 12346));
  CHECK(l.poll() && !l.testing() && l.last().engine_rpm == 820 && l.fresh());
  l.feedTest(test);
  l.poll();
  g_millis += 1100;
  CHECK(!l.poll() && !l.testing() && !l.fresh() && !l.derived().valid);

  // with no sensor card at all, and over the demo drive
  l.setDemo(true);
  l.feedTest(test);
  CHECK(l.poll() && l.last().engine_rpm == 5000);
  g_millis += 1100;
  CHECK(l.poll() && !l.testing() && l.last().engine_rpm < 1000);

  std::printf(g_failures ? "sensor link: %d FAILED\n" : "sensor link: all passed\n", g_failures);
  return g_failures ? 1 : 0;
}
