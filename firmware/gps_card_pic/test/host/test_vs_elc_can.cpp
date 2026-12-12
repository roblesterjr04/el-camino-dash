// The PIC card's CAN bytes against the C++ protocol library every other board runs (firmware/elc_can): transfer
// framing (single and multi-frame, CRC, tail bytes), the heartbeat, ANNOUNCE, SENSOR DEFINE / VALUE, slots. The C
// port's header uses macros that clash with the C++ constants, so its functions are declared here by hand.
#include <stdio.h>
#include <string.h>

#include "elc_can_codec.h"
#include "elc_chan.h"
#include "elc_chan_msg.h"

extern "C" {
struct c_frame {
  uint16_t id;
  uint8_t len;
  uint8_t data[8];
};
struct c_writer {
  uint8_t b[64];
  uint8_t n;
  bool over;
};
struct c_sensor_define {
  uint8_t sensor, quantity;
  int8_t exponent;
  uint8_t flags;
  uint16_t period_ms;
  int32_t disp_min, disp_max;
  const char *name;
};
typedef bool (*c_tx_fn)(const c_frame *f);
struct c_net_cfg {
  uint8_t type;
  uint16_t product, fw;
  uint32_t uid;
  uint32_t produces, consumes;
  uint32_t listens;
  uint8_t slot;
  const char *name;
  c_tx_fn tx;
  uint8_t (*tx_free)(void);
  void (*describe)(uint8_t what);
  void (*net_cmd)(uint8_t op, uint8_t arg);
  void (*on_transfer)(uint16_t base, uint8_t src, const uint8_t *p, uint8_t n, uint8_t total, uint32_t now);
};
uint8_t elc_node_for_slot(uint8_t slot);
uint8_t elc_slot_from_mv(uint16_t mv);
void elc_heartbeat(uint8_t node, uint8_t type, uint16_t fw, uint32_t uptime_s, c_frame *out);
uint16_t elc_ch_crc16(const uint8_t *p, uint8_t n);
uint8_t elc_ch_frames(uint16_t id, const uint8_t *payload, uint8_t len, uint8_t tid, c_frame *out);
void elc_w_init(c_writer *w);
void elc_sensor_encode_define(const c_sensor_define *d, c_writer *w);
void elc_sensor_encode_value(uint8_t sensor, int32_t value, uint8_t status, c_writer *w);
void elc_net_begin(uint8_t node, const c_net_cfg *cfg);
void elc_net_poll(uint32_t now_ms);
void gps_ui_describe(uint8_t what);
void gps_ui_poll(uint32_t now_ms);
}

static int g_fail = 0, g_checks = 0;
#define CHECK(c)                                                  \
  do {                                                            \
    g_checks++;                                                   \
    if (!(c)) {                                                   \
      printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #c);         \
      g_fail++;                                                   \
    }                                                             \
  } while (0)

static bool same(const c_frame &a, const ElcCanFrame &b) {
  return a.id == b.id && a.len == b.len && !memcmp(a.data, b.data, a.len);
}

static void test_frames() {
  uint8_t p[64];
  for (int i = 0; i < 64; i++) p[i] = (uint8_t)(i * 37 + 5);
  for (int len = 1; len <= 64; len++) {
    for (uint8_t tid = 0; tid < 32; tid += 7) {
      c_frame c[16];
      ElcCanFrame r[40];
      const uint8_t nc = elc_ch_frames(0x136, p, (uint8_t)len, tid, c);
      const size_t nr = ::elc_ch_frames(0x136, p, (size_t)len, tid, r, 40);
      CHECK(nc == nr);
      for (size_t k = 0; k < nr && k < nc; k++) CHECK(same(c[k], r[k]));
      // and the C++ receiver reassembles it
      ElcChRx rx;
      ElcChTransfer t;
      bool done = false;
      for (size_t k = 0; k < nr; k++) {
        ElcCanFrame f;
        f.id = c[k].id;
        f.len = c[k].len;
        memcpy(f.data, c[k].data, 8);
        done = rx.feed(f, 1000 + (uint32_t)k, t);
      }
      CHECK(done && t.len == (size_t)len && !memcmp(t.data, p, (size_t)len));
    }
  }
  CHECK(elc_ch_crc16(p, (uint8_t)64) == elc_ch_crc16(p, (size_t)64));
}

static void test_heartbeat() {
  c_frame c;
  elc_heartbeat(0x16, ELC_TYPE_SENSOR, 0x0102, 123456, &c);
  ElcCanHeartbeat h;
  h.node = 0x16;
  h.type = (ElcCanNodeType)ELC_TYPE_SENSOR;
  h.fw_version = 0x0102;
  h.uptime_s = 123456;
  h.flags = 1;
  ElcCanFrame r;
  elc_can_encode_heartbeat(h, r);
  CHECK(same(c, r));
}

static void test_sensor() {
  const c_sensor_define d = {2, ELC_Q_DISTANCE, 0, ELC_SENSOR_F_LOG, 1000, -100, 3000, "GPS altitude"};
  c_writer w;
  elc_w_init(&w);
  elc_sensor_encode_define(&d, &w);
  ElcSensorDefine rd;
  rd.sensor = 2;
  rd.quantity = ELC_Q_DISTANCE;
  rd.flags = ELC_SENSOR_F_LOG;
  rd.period_ms = 1000;
  rd.disp_min = -100;
  rd.disp_max = 3000;
  elc_ch_copy_text(rd.name, sizeof(rd.name), "GPS altitude");
  ElcChWriter rw;
  elc_sensor_encode(rd, rw);
  CHECK(!w.over && w.n == rw.size() && !memcmp(w.b, rw.data(), w.n));
  elc_w_init(&w);
  elc_sensor_encode_value(1, -1234567, ELC_SENSOR_NOT_READY, &w);
  ElcSensorValue v;
  v.sensor = 1;
  v.value = -1234567;
  v.status = ELC_SENSOR_NOT_READY;
  ElcChWriter vw;
  elc_sensor_encode(v, vw);
  CHECK(w.n == vw.size() && !memcmp(w.b, vw.data(), w.n));
}

static c_frame g_sent[64];
static int g_n = 0;
static bool cap(const c_frame *f) {
  if (g_n < 64) g_sent[g_n++] = *f;
  return true;
}

static void test_announce() {
  c_net_cfg cfg;
  memset(&cfg, 0, sizeof(cfg));
  cfg.type = ELC_TYPE_SENSOR;
  cfg.product = ELC_PRODUCT_GPS;
  cfg.fw = 3;
  cfg.uid = 0xDEADBEEF;
  cfg.produces = elc_ch_bit(ELC_CH_SENSOR);
  cfg.slot = 3;
  cfg.name = "GPS card";
  cfg.tx = cap;
  elc_net_begin(0x16, &cfg);
  elc_net_poll(5);  // the boot ANNOUNCE
  // the C++ receiver decodes it to what the STM32 card announces
  ElcChRx rx;
  ElcChTransfer t;
  bool done = false;
  for (int k = 0; k < g_n; k++) {
    ElcCanFrame f;
    f.id = g_sent[k].id;
    f.len = g_sent[k].len;
    memcpy(f.data, g_sent[k].data, 8);
    done = rx.feed(f, 10, t);
  }
  CHECK(done && t.base == ELC_CH_NET && t.src == 0x16);
  ElcNetAnnounce a;
  CHECK(elc_net_decode_announce(t.data, t.len, a));
  CHECK(a.type == ELC_TYPE_SENSOR && a.product == ELC_PRODUCT_GPS && a.fw == 3 && a.uid == 0xDEADBEEF);
  CHECK(a.produces == (elc_ch_bit(ELC_CH_SENSOR) | elc_ch_bit(ELC_CH_NET)));
  CHECK(a.consumes == elc_ch_bit(ELC_CH_NET));
  CHECK(a.slot() == 3 && !(a.flags & 1) && !strcmp(a.name, "GPS card") && a.generation == 1);
}

// the menu page (gps_ui.c): four read-only lines the center and console decode, then their values
static void test_ui() {
  c_net_cfg cfg;
  memset(&cfg, 0, sizeof(cfg));
  cfg.type = ELC_TYPE_SENSOR;
  cfg.product = ELC_PRODUCT_GPS;
  cfg.slot = 3;
  cfg.name = "GPS card";
  cfg.tx = cap;
  elc_net_begin(0x16, &cfg);
  g_n = 0;
  gps_ui_describe(0x08);  // ELC_NET_Q_ITEMS
  gps_ui_poll(100);
  ElcChRx rx;
  ElcChTransfer t;
  int items = 0, values = 0, texts = 0;
  char status[65] = {0};
  for (int k = 0; k < g_n; k++) {
    ElcCanFrame f;
    f.id = g_sent[k].id;
    f.len = g_sent[k].len;
    memcpy(f.data, g_sent[k].data, 8);
    if (!rx.feed(f, 100 + (uint32_t)k, t)) continue;
    CHECK(t.base == ELC_CH_UI && t.src == 0x16);
    ElcUiItem it;
    ElcUiValue v;
    ElcUiText x;
    if (elc_ui_decode(t, it)) {
      CHECK(it.item == items && it.parent == ELC_UI_TOP && (it.flags & ELC_UI_F_RO));
      if (it.item == 0) CHECK(!strcmp(it.label, "GPS status") && it.kind == ELC_UI_TEXTOUT);
      if (it.item == 2) CHECK(!strcmp(it.label, "Latitude") && it.exponent == -5 && !strcmp(it.unit, "deg"));
      items++;
    } else if (elc_ui_decode(t, x)) {
      strcpy(status, x.text);
      texts++;
    } else if (elc_ui_decode(t, v)) {
      values++;
    }
  }
  CHECK(items == 4 && texts == 1 && values == 3);
  CHECK(!strcmp(status, "No puck"));
}

static void test_slots() {
  for (uint16_t mv = 0; mv < 3400; mv++) CHECK(elc_slot_from_mv(mv) == elc_can_card_slot_from_mv(mv));
  for (uint8_t s = 0; s < 9; s++) CHECK(elc_node_for_slot(s) == elc_can_node_for_card_slot(s));
}

int main() {
  test_frames();
  test_heartbeat();
  test_sensor();
  test_announce();
  test_ui();
  test_slots();
  printf("%s: %d checks against elc_can, %d failed\n", g_fail ? "FAILED" : "ok", g_checks, g_fail);
  return g_fail ? 1 : 0;
}
