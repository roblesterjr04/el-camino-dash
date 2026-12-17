// Host tests for the console's web page data (console_web.cpp): the diagnostics and settings JSON, and changes sent the
// way the knobs send them. `test_console_web --serve` answers one request per line on stdin with a simulated car, for
// tools/console_preview/web.py. Run: ./run_tests.sh

#include <accessory_can.h>

#include <cstdio>
#include <cstring>
#include <iostream>
#include <string>
#include <vector>

#include "console_web.h"

static int g_failures = 0;
#define CHECK(cond)                                                 \
  do {                                                              \
    if (!(cond)) {                                                  \
      std::printf("  FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
      g_failures++;                                                 \
    }                                                               \
  } while (0)

static uint32_t T = 10000;
static ElcCanNodeInfo g_hb[32];
static const ElcCanNodeInfo *hb(uint8_t n) { return &g_hb[n & 31]; }

static bool capture(const ElcCanFrame &f, void *ctx) {
  ((std::vector<ElcCanFrame> *)ctx)->push_back(f);
  return true;
}

/** The console, a center (node 1) and an audio card with an equaliser (node 0x14). */
struct Car {
  ConsoleUi ui;
  ElcChannels con, center, sink;
  ConsoleWeb web{ui, con};
  std::vector<ElcCanFrame> con_out, center_out, sink_out;
  ElcCanClusterState cl;
  ElcCanTime tm;
  int eq[1 + ELC_EQ_BANDS] = {4, 5, 4, 2, 0, -1, 0, 2, 3, 4, 4};

  Car() {
    ElcNetAnnounce me;
    me.type = ELC_TYPE_CONSOLE;
    con.begin(ELC_CAN_NODE_CONSOLE, me, capture, &con_out);
    con.onTransfer(
        [](const ElcChTransfer &t, void *c) {
          accessory_can_transfer(t, T);
          ((Car *)c)->ui.transfer(t, T);
          ((Car *)c)->web.transfer(t, T);
        },
        this);
    accessory_can_begin(&con);
    ui.attach(&con);
    ui.tick(T);
    T += ConsoleUi::kBootMs + 300;
    cl.brightness = 80;
    tm.utc = 1790712987u;
    tm.offset_min = -240;
    tm.flags = ELC_CAN_TIME_VALID | ELC_CAN_TIME_GPS;
  }
  void from(std::vector<ElcCanFrame> &b) {
    for (const ElcCanFrame &f : b) con.feed(f, T);
    b.clear();
  }
  void beat(uint8_t node, uint32_t up) {
    g_hb[node].seen = true;
    g_hb[node].last_ms = T;
    g_hb[node].hb.node = node;
    g_hb[node].hb.fw_version = 1;
    g_hb[node].hb.uptime_s = up;
  }
  void hear_center() {
    ElcCanFrame f;
    elc_can_encode_cluster_state(cl, f);
    ui.feed(f, T);
    elc_can_encode_time(tm, f);
    ui.feed(f, T);
    ElcCanCenterStatus cs;
    cs.flags = ELC_CAN_STATUS_GPS_FIX | ELC_CAN_STATUS_GPS_NMEA;
    elc_can_encode_center_status(cs, f);
    ui.feed(f, T);
    beat(ELC_CAN_NODE_CENTER, T / 1000);
  }
  void sensors() {
    ElcCanSensor s;
    s.engine_rpm = 2200;
    s.pot_adc = 593;
    s.pressure_adc = 409;
    s.therm_adc = 560;
    s.flags = 0x03;
    s.odometer_tenths_mile = 966486;
    ElcCanFrame f[ELC_CAN_SENSOR_FRAMES];
    elc_can_encode_sensor(s, f);
    for (auto &x : f) ui.feed(x, T);
  }
  void add_center() {
    ElcNetAnnounce a;
    std::strcpy(a.name, "Center \"3.4\"");
    a.fw = 1;
    a.build = 1797170947;
    center.begin(ELC_CAN_NODE_CENTER, a, capture, &center_out);
    center.poll(0);
    from(center_out);
  }
  void alert(uint32_t active, uint8_t generation = 1) {
    ElcChWriter w;
    ElcAlertState s;
    s.active = active;
    s.generation = generation;
    elc_alert_encode(s, w);
    center.send(ELC_CH_ALERT, w);
    from(center_out);
  }
  void alert_text(uint8_t n, uint8_t sev, const char *text) {
    ElcChWriter w;
    ElcAlertDefine d;
    d.alert = n;
    d.severity = sev;
    std::snprintf(d.text, sizeof(d.text), "%s", text);
    elc_alert_encode(d, w);
    center.send(ELC_CH_ALERT, w);
    from(center_out);
  }
  void eq_values() {
    for (int i = 0; i <= ELC_EQ_BANDS; i++) {
      ElcChWriter w;
      elc_ui_encode(ElcUiValue{(uint8_t)(ELC_SINK_ITEM_EQ_PRESET + i), eq[i]}, w);
      sink.send(ELC_CH_UI, w);
    }
    from(sink_out);
  }
  void add_sink() {
    ElcNetAnnounce a;
    a.type = ELC_TYPE_AUDIO_SINK;
    a.product = ELC_PRODUCT_AUDIO_CARD;
    a.fw = 1;
    a.produces = elc_ch_bit(ELC_CH_UI);
    std::strcpy(a.name, "Audio card");
    sink.begin(0x14, a, capture, &sink_out);
    sink.poll(0);
    from(sink_out);
    for (int i = 0; i <= ELC_EQ_BANDS; i++) {
      ElcUiItem d;
      d.item = (uint8_t)(ELC_SINK_ITEM_EQ_PRESET + i);
      d.parent = ELC_SINK_ITEM_EQ;
      d.kind = i ? ELC_UI_NUMBER : ELC_UI_CHOICE;
      d.min = i ? -ELC_EQ_MAX_DB : 0;
      d.max = i ? ELC_EQ_MAX_DB : ELC_EQ_PRESET_CUSTOM;
      d.step = 1;
      std::strcpy(d.label, i ? elc_eq_band_label(i - 1) : "Preset");
      if (!i) std::strcpy(d.options, ELC_EQ_PRESETS);
      ElcChWriter w;
      elc_ui_encode(d, w);
      sink.send(ELC_CH_UI, w);
    }
    from(sink_out);
    eq_values();
    beat(0x14, 754);
  }
  ConsoleWebBoard board() {
    ConsoleWebBoard b;
    b.can.running = true;
    b.can.rx = 51234;
    b.can.tx_ok = 8123;
    b.can.tx_fail = 3;
    b.node = hb;
    b.heap_free = 151 * 1024;
    b.heap_low = 120 * 1024;
    b.reset = "power-up";
    b.slot = "app1";
    return b;
  }
  std::string diag() { return web.diagnostics(board(), T); }
  std::string settings() { return web.settings(T); }

  /** What the console sent, answered as the center and the audio card do. The last setting sent, 0xFFFF for none. */
  int answer() {
    int last = 0xFFFF;
    ConsoleAction a;
    while (ui.pop_action(a)) {
      ElcCanSettingRequest r;
      if (!elc_can_decode_setting_request(a.frame, r)) continue;
      last = (r.setting << 8) | r.value;
      if (r.setting == ELC_CAN_SET_THEME) cl.theme = r.value;
      if (r.setting == ELC_CAN_SET_CENTER_VIEW) cl.center_subview = r.value;
      if (r.setting == ELC_CAN_SET_BRIGHTNESS) cl.brightness = r.value;
      if (r.setting == ELC_CAN_SET_INTERFACE_SCREEN) cl.interface_screen = r.value;
      if (r.setting == ELC_CAN_SET_MEDIA_SCREEN) cl.media_screen = r.value;
      if (r.setting == ELC_CAN_SET_TIME_ZONE) {
        tm.zone = r.value;
        tm.offset_min = r.value == 2 ? -300 : -240;
      }
      auto bit = [&](uint8_t m) { cl.flags = (uint8_t)(r.value ? cl.flags | m : cl.flags & ~m); };
      if (r.setting == ELC_CAN_SET_DIM_WITH_LIGHTS) bit(ELC_CAN_CLUSTER_DIM_WITH_LIGHTS);
      if (r.setting == ELC_CAN_SET_RIGHT_LAYOUT) bit(ELC_CAN_CLUSTER_RIGHT_LAYOUT2);
      if (r.setting == ELC_CAN_SET_RIG_RED) cl.flags = elc_can_with_red_mode(cl.flags, r.value);
    }
    ElcChRx rx;
    ElcChTransfer t;
    bool eq_changed = false;
    for (const ElcCanFrame &f : con_out) {
      ElcUiSet s;
      if (!rx.feed(f, T, t) || !elc_ui_decode(t, s) || s.dest != 0x14) continue;
      const int i = s.item - ELC_SINK_ITEM_EQ_PRESET;
      if (i < 0 || i > ELC_EQ_BANDS) continue;
      eq[i] = s.value;
      if (i) eq[0] = ELC_EQ_PRESET_CUSTOM;
      else if (!s.value) std::memset(eq, 0, sizeof(eq));
      eq_changed = true;
    }
    con_out.clear();
    if (eq_changed) eq_values();
    return last;
  }
};

static bool has(const std::string &s, const char *t) { return s.find(t) != std::string::npos; }

static void test_nothing_heard() {
  std::printf("web: nothing on the bus\n");
  Car c;
  const std::string d = c.diag(), s = c.settings();
  CHECK(has(d, "[\"Data\",\"No data\",2]") && has(d, "\"warnings\":[]") && has(d, "\"name\":\"Console\""));
  CHECK(has(s, "\"center\":false") && !has(s, "\"eq\""));
  CHECK(has(s, "\"id\":\"drive\"") && has(s, "\"on\":true"));  // the OLED's own settings still work
  CHECK(c.web.set("theme", "1", T) != nullptr);               // nobody to change it
  CHECK(c.web.set("eq", "1", T) != nullptr);
  CHECK(c.web.set("drive", "80", T) == nullptr && c.ui.oled_drive() == 80 && c.ui.take_persist_dirty());
}

static void test_diagnostics() {
  std::printf("web: boards, warnings, readings\n");
  Car c;
  c.hear_center();
  CHECK(has(c.diag(), "NO SENSOR DATA"));  // no warnings published: the console's own
  c.add_center();
  c.sensors();
  c.con_out.clear();
  c.alert(1u << 2);  // active, its text not heard yet: asked for, once
  CHECK(has(c.diag(), "\"text\":\"Warning 2\""));
  CHECK(!c.con_out.empty());
  const size_t asked = c.con_out.size();
  c.alert(1u << 2);
  CHECK(c.con_out.size() == asked);
  c.alert_text(2, ELC_SEV_CAUTION, "Engine hot");
  c.beat(ELC_CAN_NODE_CENTER, 12);
  const std::string d = c.diag();
  CHECK(has(d, "\"text\":\"Engine hot\",\"from\":\"Center \\\"3.4\\\"\""));  // names are escaped
  CHECK(has(d, "\"fw\":\"v1\",\"built\":1797170947"));
  CHECK(has(d, "\"up\":\"12 s\",\"ok\":true") && has(d, "[\"GPS\",\"Fix\",0]") && has(d, "(UTC-4)"));
  CHECK(has(d, "[\"Sender faults\",\"None\",0]") && has(d, "[\"Odometer\",\"96648.6 mi\",1]"));
  c.alert(0);
  CHECK(has(c.diag(), "\"warnings\":[]"));
  T += 5000;  // the center goes silent
  CHECK(has(c.diag(), "\"up\":\"silent for 5 s\",\"ok\":false"));
}

static void test_service_versions() {
  std::printf("menu: the Service page lists every board's version\n");
  Car c;
  c.hear_center();
  c.tm.offset_min = -300;
  c.hear_center();
  c.add_center();
  c.add_sink();
  c.ui.right_click(T);
  const ConsoleRow *r = nullptr;
  int n = c.ui.menu_rows(&r), at = -1;
  for (int i = 0; i < n; i++) {
    if (!std::strcmp(r[i].label, "Service")) at = i;
  }
  CHECK(at >= 0);
  c.ui.right_turn(at - c.ui.menu_sel(), T);
  c.ui.right_click(T);
  n = c.ui.menu_rows(&r);
  bool center = false, sink = false, self = false;
  for (int i = 0; i < n; i++) {
    center |= !std::strcmp(r[i].label, "Center \"3.4\"") && !std::strcmp(r[i].value, "Dec 13, 9:09 AM");
    sink |= !std::strcmp(r[i].label, "Audio card") && !std::strcmp(r[i].value, "Firmware 1");
    self |= !std::strcmp(r[i].label, "Console");
  }
  CHECK(center && sink && self);
}

static void test_settings() {
  std::printf("web: settings go out as the knobs send them, bad ones do not\n");
  Car c;
  c.hear_center();
  c.sensors();
  c.add_sink();
  c.answer();
  CHECK(has(c.settings(), "\"id\":\"zone\",\"label\":\"Time zone\",\"value\":-1,\"text\":\"UTC-4\""));
  CHECK(c.web.set("zone", "0", T) == nullptr && c.answer() == ((ELC_CAN_SET_TIME_ZONE << 8) | 1));
  CHECK(c.web.set("theme", "3", T) == nullptr && c.answer() == ((ELC_CAN_SET_THEME << 8) | 2));  // Modern is 2 on the wire
  CHECK(c.web.set("theme", "5", T) == nullptr && c.answer() == ((ELC_CAN_SET_THEME << 8) | 3));  // Hellfire
  CHECK(has(c.settings(), "\"Hellfire\""));
  CHECK(c.web.set("red", "1", T) != nullptr);  // Hunter only
  CHECK(c.web.set("theme", "1", T) == nullptr && c.answer() == ((ELC_CAN_SET_THEME << 8) | 6));  // 70s
  CHECK(c.web.set("theme", "2", T) == nullptr && c.answer() == ((ELC_CAN_SET_THEME << 8) | 4));  // 80s
  CHECK(c.web.set("theme", "6", T) == nullptr && c.answer() == ((ELC_CAN_SET_THEME << 8) | 5));  // Hunter
  CHECK(has(c.settings(), "\"id\":\"red\",\"label\":\"Rig for red (Hunter)\",\"value\":0,\"text\":\"Auto\",\"on\":true"));
  CHECK(c.web.set("red", "2", T) == nullptr && c.answer() == ((ELC_CAN_SET_RIG_RED << 8) | 2));
  CHECK(has(c.settings(), "\"value\":2,\"text\":\"Off\"") && c.web.set("red", "3", T) != nullptr);
  CHECK(c.web.set("layout", "1", T) != nullptr);  // Classic only
  CHECK(c.web.set("theme", "7", T) == nullptr && c.answer() == ((ELC_CAN_SET_THEME << 8) | 7));  // BTTF
  CHECK(c.web.set("theme", "8", T) == nullptr && c.answer() == ((ELC_CAN_SET_THEME << 8) | 8));  // KITT
  CHECK(c.web.set("theme", "9", T) == nullptr && c.answer() == ((ELC_CAN_SET_THEME << 8) | 9));  // Iron Man (last in the menu too)
  CHECK(has(c.settings(), "\"Iron Man\"") && c.web.set("theme", "10", T) != nullptr);
  CHECK(c.web.set("bright", "45", T) == nullptr && c.answer() == ((ELC_CAN_SET_BRIGHTNESS << 8) | 45));
  CHECK(has(c.settings(), "\"value\":45"));
  CHECK(c.web.set("follow", "0", T) == nullptr && c.web.set("bright", "45", T) == nullptr);  // no change: nothing sent
  for (const char *bad : {"", "x", "5", "101", "1e2", "-10", "99999999999"}) CHECK(c.web.set("bright", bad, T) != nullptr);
  CHECK(c.web.set("theme", "10", T) != nullptr && c.web.set("theme", "-1", T) != nullptr);
  CHECK(c.web.set("nope", "1", T) != nullptr);

  CHECK(has(c.settings(), "\"eq\":{\"preset\":4,\"presets\":[\"Flat\",\"Bass\""));
  CHECK(c.web.set("eq9", "-12", T) == nullptr);
  c.answer();
  CHECK(has(c.settings(), "\"eq\":{\"preset\":6") && has(c.settings(), "\"db\":-12"));
  CHECK(c.web.set("eq0", "13", T) != nullptr && c.web.set("eq10", "1", T) != nullptr && c.web.set("eqx", "1", T) != nullptr);
  CHECK(c.web.set("eq", "7", T) != nullptr);
  CHECK(has(c.settings(), "\"refused\":false"));
  CHECK(c.web.set("eq0", "3", T) == nullptr);  // the card does not answer
  T += 2000;
  accessory_can_poll(T);
  CHECK(has(c.settings(), "\"refused\":true"));
}

static void test_sensor_test() {
  std::printf("web: test sensor data\n");
  Car c;
  ElcCanFrame f[ELC_CAN_SENSOR_FRAMES];
  SensorTest &t = c.web.sensor_test();
  CHECK(!t.poll(T, f) && has(c.web.test(T), "\"on\":false") && has(c.web.test(T), "\"options\":[\"Cruising\""));
  CHECK(c.web.set("t.temp", "255", T) == nullptr && c.web.set("t.rpm", "3000", T) == nullptr);
  CHECK(c.web.set("t.speed", "70", T) == nullptr && c.web.set("t.oil", "4", T) == nullptr);
  CHECK(has(c.web.test(T), "\"scene\":-1"));
  CHECK(c.web.set("t.rpm", "6001", T) && c.web.set("t.fault", "8", T) && c.web.set("t.scene", "8", T) && c.web.set("t.x", "1", T));
  CHECK(c.web.set("t.on", "1", T) == nullptr && t.poll(T, f) && !t.poll(T + 50, f) && t.poll(T + 100, f));
  CHECK(f[0].id == 0x108 && f[4].id == 0x10C);
  ElcCanSensorDecoder real, test(ELC_CAN_SENSOR_TEST_OFFSET);
  for (auto &x : f) CHECK(!real.feed(x) && test.feed(x));
  CHECK(test.complete() && test.value().odometer_tenths_mile == 0xFFFFFFFFu);
  // The console shows the test values, whatever the sensor card (a parked car, the real odometer) and the center (the
  // test values again) send on 0x100..0x104 meanwhile.
  ElcCanSensor parked;
  parked.pot_adc = parked.therm_adc = parked.pressure_adc = parked.voltage_adc = 512;
  parked.odometer_tenths_mile = 966486;
  ElcCanFrame rf[ELC_CAN_SENSOR_FRAMES], p[ELC_CAN_SENSOR_FRAMES];
  elc_can_encode_sensor(parked, rf);
  elc_can_encode_sensor(test.value(), p);
  for (auto &x : rf) c.ui.feed(x, T);
  CHECK(has(c.diag(), "0 mph, 0 rpm"));
  for (int i = 0; i < 20; i++) {
    for (auto &x : f) c.ui.feed(x, T);
    const ConsoleAlert *a = c.ui.alert(T);
    CHECK(a && !strcmp(a->id, "oil"));
    for (auto &x : rf) {
      c.ui.feed(x, T);
      a = c.ui.alert(T);
      CHECK(a && !strcmp(a->id, "oil"));
    }
    for (auto &x : p) c.ui.feed(x, T);
    CHECK(has(c.diag(), "96648.6 mi"));
    T += 100;
  }
  const std::string d = c.diag();
  CHECK(has(d, "70 mph, 3000 rpm") && has(d, "\"Oil pressure\",\"4 psi\""));
  CHECK(has(d, "\"Coolant\",\"255 ") || has(d, "\"Coolant\",\"254 ") || has(d, "\"Coolant\",\"256 "));
  CHECK(c.web.set("t.on", "0", T) == nullptr && !t.on());
  CHECK(c.web.set("t.on", "1", T) != nullptr);  // 70 mph: moving, as far as the console knows
  T += 2000;
  for (auto &x : rf) c.ui.feed(x, T);  // the test is over: the real readings are back
  CHECK(has(c.diag(), "0 mph, 0 rpm"));
  CHECK(c.web.set("t.on", "1", T) == nullptr);
  CHECK(t.poll(T + SensorTest::kLeaseMs, f) && !t.poll(T + SensorTest::kLeaseMs + 200, f) && !t.on());  // the page is gone
  for (int s = 0; s < SensorTest::kSceneCount; s++) t.scene(s);
  t.start(T);
  for (uint32_t ms = 0; ms <= 20000; ms += 100) {
    t.touch(T + ms);
    CHECK(t.poll(T + ms, f));
    for (int i = 0; i < SensorTest::kItems; i++) CHECK(t.value(i) >= SensorTest::kDefs[i].min && t.value(i) <= SensorTest::kDefs[i].max);
    if (ms == 10000) CHECK(t.value(SensorTest::Speed) == 120 && t.value(SensorTest::Rpm) == 6000);
  }
}

static int serve() {
  Car c;
  c.hear_center();
  c.add_center();
  c.add_sink();
  c.alert_text(5, ELC_SEV_ADVISORY, "Low fuel");
  c.beat(ELC_CAN_NODE_SPEEDO, 300);
  std::string op, id, v;
  while (std::cin >> op) {
    T += 1500;
    c.hear_center();
    c.sensors();
    c.beat(0x14, T / 1000);
    c.alert(1u << 5);
    if (op == "set") {
      std::cin >> id >> v;
      const char *why = c.web.set(id.c_str(), v.c_str(), T);
      c.answer();
      c.hear_center();
      std::cout << (why ? why : "ok") << std::endl;
    } else {
      std::cout << (op == "diag" ? c.diag() : op == "test" ? c.web.test(T) : c.settings()) << std::endl;
    }
  }
  return 0;
}

int main(int argc, char **argv) {
  if (argc > 1 && !std::strcmp(argv[1], "--serve")) return serve();
  test_nothing_heard();
  std::memset(g_hb, 0, sizeof(g_hb));
  test_diagnostics();
  std::memset(g_hb, 0, sizeof(g_hb));
  test_settings();
  std::memset(g_hb, 0, sizeof(g_hb));
  test_service_versions();
  std::memset(g_hb, 0, sizeof(g_hb));
  test_sensor_test();
  if (g_failures) {
    std::printf("%d FAILED\n", g_failures);
    return 1;
  }
  std::printf("web: all passed\n");
  return 0;
}
