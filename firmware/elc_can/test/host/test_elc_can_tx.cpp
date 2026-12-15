// ElcCan's transmit path (elc_can.cpp built as for the ESP32) against a fake TWAI driver with a bounded queue.
#include <cstdio>
#include <cstring>
#include <deque>
#include <vector>

#include <driver/twai.h>

#include "elc_can.h"

static int s_fail = 0;
#define CHECK(c)                                                  \
  do {                                                            \
    if (!(c)) {                                                   \
      std::printf("  FAIL %s:%d  %s\n", __FILE__, __LINE__, #c); \
      s_fail++;                                                   \
    }                                                             \
  } while (0)

// ---- the fake driver: a queue of tx_queue_len; bus(n) puts n frames on the wire
static uint32_t s_now = 5000, s_cap = 0;
static twai_state_t s_state = TWAI_STATE_STOPPED;
static std::deque<twai_message_t> s_txq;
static std::vector<twai_message_t> s_wire;
uint32_t millis() { return s_now; }
esp_err_t twai_driver_install(const twai_general_config_t *g, const twai_timing_config_t *, const twai_filter_config_t *) {
  s_cap = g->tx_queue_len;
  s_txq.clear();
  s_wire.clear();
  return ESP_OK;
}
esp_err_t twai_driver_uninstall() { return ESP_OK; }
esp_err_t twai_start() { s_state = TWAI_STATE_RUNNING; return ESP_OK; }
esp_err_t twai_transmit(const twai_message_t *m, uint32_t) {
  if (s_state != TWAI_STATE_RUNNING || s_txq.size() >= s_cap) return ESP_FAIL;
  s_txq.push_back(*m);
  return ESP_OK;
}
static std::deque<twai_message_t> s_rxq;
esp_err_t twai_receive(twai_message_t *m, uint32_t) {
  if (s_rxq.empty()) return ESP_FAIL;
  *m = s_rxq.front();
  s_rxq.pop_front();
  return ESP_OK;
}
esp_err_t twai_get_status_info(twai_status_info_t *s) {
  *s = {s_state, (uint32_t)s_txq.size(), 0, 0};
  return ESP_OK;
}
esp_err_t twai_initiate_recovery() {  // as the real one: the queue is emptied
  s_txq.clear();
  s_state = TWAI_STATE_RECOVERING;
  return ESP_OK;
}
// The classic ESP32's patched TWAI HAL counts ignored TX interrupts (branch claude/jolly-dirac-ikw3fr); a Mac linker
// wants the weak reference to it defined.
extern "C" uint32_t elc_twai_stray_tx_intr(void) { return 0; }
static void bus(size_t n) {
  while (n-- && !s_txq.empty()) {
    s_wire.push_back(s_txq.front());
    s_txq.pop_front();
  }
}

// ---- the fake USB link: frames from a relay in gateway mode
static bool s_gateway = false;
static std::deque<ElcCanFrame> s_usb;
void elc_usb_set_identity(uint8_t, ElcCanNodeType, uint8_t) {}
void elc_usb_set_can_running(bool) {}
void elc_usb_pump() {}
bool elc_usb_active() { return false; }
bool elc_usb_gateway() { return s_gateway; }
bool elc_usb_send_frame(const ElcCanFrame &) { return false; }
void elc_usb_describe(char *out, size_t n) { if (n) *out = 0; }
bool elc_usb_take_frame(ElcCanFrame &f) {
  if (s_usb.empty()) return false;
  f = s_usb.front();
  s_usb.pop_front();
  return true;
}

static ElcCanFrame frame(uint16_t id, uint16_t n) {
  ElcCanFrame f;
  f.id = id;
  f.len = 2;
  f.data[0] = (uint8_t)n;
  f.data[1] = (uint8_t)(n >> 8);
  return f;
}
/** The numbers of the frames with this id on the wire, in order. */
static std::vector<int> sent(uint16_t id) {
  std::vector<int> v;
  for (const auto &m : s_wire) if (m.identifier == id) v.push_back(m.data[0] | m.data[1] << 8);
  return v;
}
static bool in_order(const std::vector<int> &v, size_t count) {
  if (v.size() != count) return false;
  for (size_t i = 0; i < count; i++) if (v[i] != (int)i) return false;
  return true;
}
static void start(ElcCan &can) {
  s_gateway = false;
  s_usb.clear();
  CHECK(can.begin(1, 2, 0x14, ElcCanNodeType::AudioBridge));
  can.poll();  // the first heartbeat
  bus(99);
  s_wire.clear();
}
static void run(ElcCan &can, int passes) {
  while (passes--) { bus(16); can.poll(); }
  bus(99);
}

static void test_burst() {
  std::printf("a burst longer than the driver's queue goes out whole and in order\n");
  static ElcCan can;
  start(can);
  for (int i = 0; i < 110; i++) {
    CHECK(can.send(frame(0x321, (uint16_t)i)));
    if (i == 40) bus(5);  // room opens up mid-burst: later frames must not overtake the queued ones
  }
  CHECK(can.txFree() == 0);
  bus(3);
  CHECK(can.txFree() == 0);  // the driver has room, but frames wait
  run(can, 8);
  CHECK(in_order(sent(0x321), 110));
  CHECK(can.txFree() == 16);
  CHECK(can.stats().tx_fail == 0);
  for (const auto &m : s_wire) CHECK(m.ss == 1);
}

static void test_wrap_and_full() {
  std::printf("the ring wraps, and refuses only when full\n");
  static ElcCan can;
  start(can);
  int n = 0;
  for (int r = 0; r < 5; r++) {
    for (int i = 0; i < 150; i++) CHECK(can.send(frame(0x321, (uint16_t)n++)));
    run(can, 12);
  }
  CHECK(in_order(sent(0x321), 750));
  s_wire.clear();
  int ok = 0;
  for (int i = 0; i < 300; i++) ok += can.send(frame(0x321, (uint16_t)i));
  CHECK(ok == 16 + 192);
  CHECK(can.stats().tx_fail == 300 - 208);
  run(can, 14);
  CHECK(in_order(sent(0x321), 208));
}

static void test_bus_off() {
  std::printf("nothing from before a bus-off goes out after it\n");
  static ElcCan can;
  start(can);
  for (int i = 0; i < 100; i++) can.send(frame(0x321, (uint16_t)i));
  s_state = TWAI_STATE_BUS_OFF;
  CHECK(can.send(frame(0x321, 100)));  // not noticed yet
  can.poll();
  CHECK(can.stats().bus_off == 1 && can.txFree() == 0);
  CHECK(!can.send(frame(0x321, 101)));
  s_state = TWAI_STATE_STOPPED;  // recovery done
  can.poll();
  run(can, 10);
  CHECK(sent(0x321).empty());
  CHECK(can.send(frame(0x321, 0)));
  bus(1);
  CHECK(in_order(sent(0x321), 1));
}

static void test_bulk() {
  std::printf("BULK data is refused, not queued, when the driver is full\n");
  static ElcCan can;
  start(can);
  const uint16_t id = ELC_CH_BULK_DATA + 0x14;
  int ok = 0;
  for (int i = 0; i < 40; i++) ok += can.send(frame(id, (uint16_t)i));
  CHECK(ok == 16);
  CHECK(can.send(frame(0x321, 0)));       // an ordinary frame waits
  bus(4);
  CHECK(can.send(frame(id, 16)));         // the waiting frame went first, then there is room
  CHECK(sent(0x321).empty());
  run(can, 3);
  CHECK(in_order(sent(id), 17) && sent(0x321).size() == 1);
  CHECK(s_wire[16].identifier == 0x321);
  for (const auto &m : s_wire) CHECK(m.ss == (m.identifier == id ? 0u : 1u));
}

static void test_gateway() {
  std::printf("a USB gateway's burst goes out whole, BULK data too\n");
  static ElcCan can;
  start(can);
  s_gateway = true;
  for (int i = 0; i < 60; i++) {
    s_usb.push_back(frame(0x321, (uint16_t)i));
    s_usb.push_back(frame(ELC_CH_BULK_DATA + 0x1E, (uint16_t)i));
  }
  can.poll();
  run(can, 10);
  CHECK(in_order(sent(0x321), 60));
  CHECK(in_order(sent(ELC_CH_BULK_DATA + 0x1E), 60));
}

static void hear(ElcCan &can) {  // another node's heartbeat
  twai_message_t m = {};
  m.identifier = 0x701;
  m.data_length_code = 8;
  s_rxq.push_back(m);
  can.poll();
}

static void test_retry() {
  std::printf("channel frames are retried while another node is heard, and not kept for a dead bus\n");
  static ElcCan can;
  start(can);
  can.send(frame(0x321, 0));  // nobody heard yet
  hear(can);
  can.send(frame(0x321, 1));
  can.send(frame(0x220, 0));  // periodic: single shot always
  can.send(frame(0x715, 0));  // a heartbeat: retried
  can.send(frame(ELC_CAN_ID_GAME_INPUT, 0));  // clicks and knob steps beside an audio stream: retried
  can.send(frame(ELC_CH_AUDIO_STREAM + 1, 0));  // retried, from the loop or from the stream's own task
  CHECK(can.sendStreamFrame(frame(ELC_CH_AUDIO_STREAM + 1, 1), 10));
  bus(99);
  CHECK(s_wire.size() >= 4 && in_order(sent(0x321), 2));
  for (const auto &m : s_wire) {
    if (m.identifier == 0x714) continue;  // our own heartbeat from poll()
    CHECK(m.ss == (((m.identifier == 0x321 && m.data[0] == 1) || m.identifier == 0x715 || m.identifier == ELC_CAN_ID_GAME_INPUT ||
                  m.identifier == ELC_CH_AUDIO_STREAM + 1) ? 0u : 1u));
  }
  hear(can);
  for (int i = 0; i < 60; i++) can.send(frame(0x321, (uint16_t)i));
  s_wire.clear();
  s_now += 3500;  // the others are gone: the first frame is retried for ever
  can.poll();
  CHECK(!can.send(frame(0x220, 9)));
  CHECK(!can.sendStreamFrame(frame(ELC_CH_AUDIO_STREAM + 1, 2), 10));
  hear(can);  // they are back
  run(can, 10);
  CHECK(in_order(sent(0x321), 16));  // what the driver held, nothing that waited behind it
  CHECK(sent(0x220).empty());
  CHECK(can.send(frame(0x220, 0)));
}

int main() {
  test_burst();
  test_wrap_and_full();
  test_bus_off();
  test_bulk();
  test_gateway();
  test_retry();
  std::printf(s_fail ? "FAILED (%d)\n" : "all ok\n", s_fail);
  return s_fail ? 1 : 0;
}
