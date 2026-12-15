#include "console_web.h"

#include <accessory_can.h>
#include <elc_time_zones.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

namespace {

const uint32_t kNodeGoneMs = 3000;   // heartbeats are 1 Hz
const uint32_t kAlertGoneMs = 3000;  // so is ALERT STATE
const uint32_t kAskMs = 2000;        // a node is asked for its warnings' texts at most this often
const uint32_t kResultMs = 5000;     // a refused equaliser change is reported this long

/** Just enough JSON: commas between members, strings escaped. */
class Json {
 public:
  std::string s;
  Json &open(char c, const char *key = nullptr) {
    name(key);
    s += c;
    _first = true;
    return *this;
  }
  Json &close(char c) {
    s += c;
    _first = false;
    return *this;
  }
  Json &str(const char *key, const char *v) {
    name(key);
    quote(v);
    return *this;
  }
  Json &num(const char *key, long v) {
    name(key);
    char b[16];
    snprintf(b, sizeof(b), "%ld", v);
    s += b;
    return *this;
  }
  Json &flag(const char *key, bool v) {
    name(key);
    s += v ? "true" : "false";
    return *this;
  }

 private:
  bool _first = true;
  void name(const char *key) {
    if (!_first) s += ',';
    _first = false;
    if (key) {
      quote(key);
      s += ':';
    }
  }
  void quote(const char *v) {
    s += '"';
    for (; *v; v++) {
      const unsigned char c = (unsigned char)*v;
      if (c == '"' || c == '\\') {
        s += '\\';
        s += *v;
      } else if (c < 0x20) {
        char b[8];
        snprintf(b, sizeof(b), "\\u%04x", c);
        s += b;
      } else {
        s += *v;
      }
    }
    s += '"';
  }
};

void uptime(uint32_t s, char *out, size_t n) {
  if (s < 60) snprintf(out, n, "%lu s", (unsigned long)s);
  else if (s < 3600) snprintf(out, n, "%lu min", (unsigned long)(s / 60));
  else snprintf(out, n, "%lu h %02lu min", (unsigned long)(s / 3600), (unsigned long)(s / 60 % 60));
}

/** The Display page's settings by the name the page uses, in the OLED menu's order. */
struct Def {
  const char *id;
  uint16_t row;
  const char *label;
  bool center;  // the center keeps it (the OLED's own two are kept here)
};
const Def kDefs[] = {
    {"view", ConsoleUi::kRView, "Center view", true},
    {"theme", ConsoleUi::kRTheme, "Theme", true},
    {"bright", ConsoleUi::kRBright, "Brightness", true},
    {"follow", ConsoleUi::kRFollow, "Dim with lights", true},
    {"iface", ConsoleUi::kRIface, "Menu on", true},
    {"media", ConsoleUi::kRMedia, "Media on", true},
    {"layout", ConsoleUi::kRLayout, "Right layout (60s)", true},
    {"red", ConsoleUi::kRRed, "Rig for red (Hunter)", true},
    {"zone", ConsoleUi::kRZone, "Time zone", true},
    {"contrast", ConsoleUi::kRContrast, "Console contrast", false},
    {"drive", ConsoleUi::kRDrive, "Console brightness", false},
};

}  // namespace

// ---- warnings from the ALERT channel ----

const ConsoleWeb::Text *ConsoleWeb::find(uint8_t node, uint8_t alert) const {
  for (const Text &t : _text) {
    if (t.node == node && t.alert == alert) return &t;
  }
  return nullptr;
}

void ConsoleWeb::ask(uint8_t node, uint32_t now_ms) {
  Source &s = _src[node & 31];
  if (s.asked_ms && now_ms - s.asked_ms < kAskMs) return;
  s.asked_ms = now_ms ? now_ms : 1;
  _ch.query(node, ELC_NET_Q_ALERTS);
}

void ConsoleWeb::transfer(const ElcChTransfer &t, uint32_t now_ms) {
  if (t.base != ELC_CH_ALERT || !t.src) return;
  ElcAlertDefine d;
  ElcAlertState st;
  if (elc_alert_decode(t, d)) {
    Text *to = const_cast<Text *>(find(t.src, d.alert));
    for (Text &x : _text) {
      if (!to && !x.node) to = &x;
    }
    if (!to) return;
    to->node = t.src;
    to->alert = d.alert;
    to->severity = d.severity;
    snprintf(to->text, sizeof(to->text), "%s", d.text);
  } else if (elc_alert_decode(t, st)) {
    Source &s = _src[t.src & 31];
    bool missing = s.ms && st.generation != s.generation;  // a text changed: its DEFINE may have been lost
    s.ms = now_ms ? now_ms : 1;
    s.active = st.active;
    s.generation = st.generation;
    for (uint8_t i = 0; i < 32 && !missing; i++) missing = ((st.active >> i) & 1u) && !find(t.src, i);
    if (missing) ask(t.src, now_ms);
  }
}

const char *ConsoleWeb::node_name(uint8_t node, char *buf, size_t n) const {
  const ElcChannels::Node &nd = _ch.nodeInfo(node);
  if (node == _ch.node()) snprintf(buf, n, "Console");
  else if (nd.announced && nd.a.name[0]) snprintf(buf, n, "%s", nd.a.name);
  else if (node == ELC_CAN_NODE_CENTER) snprintf(buf, n, "Center screen");
  else if (node == ELC_CAN_NODE_SPEEDO) snprintf(buf, n, "Left screen");
  else if (node == ELC_CAN_NODE_TSPS) snprintf(buf, n, "Right screen");
  else snprintf(buf, n, "Board 0x%02X", (unsigned)node);
  return buf;
}

// ---- diagnostics ----

std::string ConsoleWeb::diagnostics(const ConsoleWebBoard &b, uint32_t now_ms) {
  char v[96], nm[32];
  Json j;
  j.s.reserve(4096);
  j.open('{');

  // The boards' own warnings; the console's (the same limits) when the center is not publishing any.
  j.open('[', "warnings");
  const Source &center = _src[ELC_CAN_NODE_CENTER];
  const bool published = center.ms && now_ms - center.ms < kAlertGoneMs;
  for (uint8_t n = 1; n < 32; n++) {
    const Source &s = _src[n];
    if (!s.ms || now_ms - s.ms >= kAlertGoneMs) continue;
    for (uint8_t i = 0; i < 32; i++) {
      if (!((s.active >> i) & 1u)) continue;
      const Text *t = find(n, i);
      if (!t) snprintf(v, sizeof(v), "Warning %u", (unsigned)i);
      j.open('{').num("sev", t ? t->severity : 1).str("text", t ? t->text : v).str("from", node_name(n, nm, sizeof(nm))).close('}');
    }
  }
  if (!published) {
    _ui.build_alerts(now_ms);
    for (int i = 0; i < _ui._n_alerts; i++) {
      snprintf(v, sizeof(v), "%s: %s", _ui._alerts[i].title, _ui._alerts[i].line);
      j.open('{').num("sev", 2).str("text", v).str("from", "Console").close('}');
    }
  }
  j.close(']');

  j.open('[', "boards");
  for (uint8_t n = 1; n < 32; n++) {
    const bool self = n == _ch.node();
    const ElcChannels::Node &nd = _ch.nodeInfo(n);
    const ElcCanNodeInfo *hb = b.node && !self ? b.node(n) : nullptr;
    const bool seen = hb && hb->seen;
    if (!self && !seen && !nd.announced) continue;
    const bool ok = self || (seen && now_ms - hb->last_ms < kNodeGoneMs);
    const unsigned fw = self ? ELC_CAN_FW_VERSION : (nd.announced ? nd.a.fw : hb->hb.fw_version);
    j.open('{').str("name", node_name(n, nm, sizeof(nm)));
    snprintf(v, sizeof(v), "0x%02X", (unsigned)n);
    j.str("node", v);
    snprintf(v, sizeof(v), fw ? "v%u" : "not reported", fw);
    j.str("fw", v).num("built", (long)(self ? elc_build_time : (nd.announced ? nd.a.build : 0)));
    if (self) uptime(now_ms / 1000, v, sizeof(v));
    else if (ok) uptime(hb->hb.uptime_s, v, sizeof(v));
    else if (seen) {
      char a[24];
      uptime((now_ms - hb->last_ms) / 1000, a, sizeof(a));
      snprintf(v, sizeof(v), "silent for %s", a);
    } else {
      snprintf(v, sizeof(v), "no heartbeat");
    }
    j.str("up", v).flag("ok", ok).close('}');
  }
  j.close(']');

  // name, value, level: 0 good, 1 plain or not there, 2 bad
  const char *group = nullptr;
  auto section = [&](const char *title) {
    if (group) j.close(']').close('}');
    group = title;
    j.open('{').str("title", title).open('[', "rows");
  };
  auto row = [&](const char *k, int level, const char *value) {
    j.open('[').str(nullptr, k).str(nullptr, value).num(nullptr, level).close(']');
  };
  j.open('[', "groups");

  section("CAN bus");
  row("Controller", b.can.running ? 0 : 2, b.can.running ? "Running" : "Off");
  snprintf(v, sizeof(v), "%lu received, %lu sent", (unsigned long)b.can.rx, (unsigned long)b.can.tx_ok);
  row("Frames", b.can.rx ? 0 : 2, v);
  snprintf(v, sizeof(v), "%lu", (unsigned long)b.can.tx_fail);
  row("Failed sends", b.can.tx_fail ? 1 : 0, v);
  snprintf(v, sizeof(v), "%lu", (unsigned long)b.can.bus_off);
  row("Bus-off restarts", b.can.bus_off ? 2 : 0, v);
  snprintf(v, sizeof(v), "send %lu, receive %lu", (unsigned long)b.can.tec, (unsigned long)b.can.rec);
  row("Error counters", b.can.tec >= 128 || b.can.rec >= 128 ? 2 : (b.can.tec || b.can.rec ? 1 : 0), v);
  snprintf(v, sizeof(v), "%lu", (unsigned long)_ch.dropped());
  row("Messages lost", _ch.dropped() ? 1 : 0, v);

  section("Sensors");
  const bool fresh = _ui._sensor_ms && now_ms - _ui._sensor_ms < 1000;
  row("Data", fresh ? 0 : 2, fresh ? "Arriving" : "No data");
  if (fresh) {
    const ConsoleSensors &s = _ui._s;
    snprintf(v, sizeof(v), "%.0f mph, %.0f rpm", (double)s.mph, (double)s.rpm);
    row("Speed, engine", 1, v);
    snprintf(v, sizeof(v), "%.0f psi", (double)s.oil);
    row("Oil pressure", 1, v);
    snprintf(v, sizeof(v), "%.0f \xC2\xB0" "F", (double)s.coolant);
    row("Coolant", 1, v);
    snprintf(v, sizeof(v), "%.0f%%", (double)s.fuel);
    row("Fuel", 1, v);
    row("Charging", s.charging == 0 && s.rpm > 400 ? 2 : 1, s.charging < 0 ? "Key off" : (s.charging ? "Yes" : "No"));
    if (s.odo_valid) snprintf(v, sizeof(v), "%.1f mi", s.odo_tenths * 0.1);
    row("Odometer", s.odo_valid ? 1 : 2, s.odo_valid ? v : "Not stored");
    const unsigned faults = _ui._s.faults;
    snprintf(v, sizeof(v), "0x%04X", faults);
    row("Sender faults", faults ? 2 : 0, faults ? v : "None");
  }

  section("GPS and time");
  const bool cs = _ui._cs_ms && now_ms - _ui._cs_ms < 3000;
  const bool fix = cs && (_ui._cs.flags & ELC_CAN_STATUS_GPS_FIX), nmea = cs && (_ui._cs.flags & ELC_CAN_STATUS_GPS_NMEA);
  row("GPS", fix ? 0 : (nmea ? 1 : 2), !cs ? "Center not heard" : (fix ? "Fix" : (nmea ? "Receiving, no fix yet" : "No data")));
  const ElcCanTime &tm = _ui._time;
  const bool timed = _ui._time_ms && now_ms - _ui._time_ms < 10000 && (tm.flags & ELC_CAN_TIME_VALID);
  if (timed) {
    char z[16];
    elc_time_zone_text(tm.zone, tm.offset_min, z, sizeof(z));
    const unsigned m = (unsigned)(((int64_t)tm.utc / 60 + tm.offset_min) % 1440), h = m / 60;
    snprintf(v, sizeof(v), "%u:%02u %s (%s)", h % 12 ? h % 12 : 12, m % 60, h < 12 ? "AM" : "PM", z);
  }
  row("Clock", timed ? 0 : 1, timed ? v : "Not set");
  row("Clock source", timed && (tm.flags & ELC_CAN_TIME_GPS) ? 0 : 1, !timed ? "None" : (tm.flags & ELC_CAN_TIME_GPS) ? "GPS" : "Not GPS");

  section("Audio");
  const uint8_t sink = _ui.sink();
  row("Audio card", sink ? 0 : 1, sink ? "Connected" : "Not heard");
  row("Source", 1, _ui.source_name(_ui.source(now_ms)));
  const bool ph = _ui.phone_fresh(now_ms) && (_ui._ph.flags & ELC_CAN_PHONE_CONNECTED);
  const char *pn = _ui._ph_connected.valid() ? _ui._ph_connected.text() : "";
  row("Phone", ph ? 0 : 1, !ph ? "Not connected" : (pn[0] ? pn : "Connected"));
  row("Radio card", _ui.radio() ? 0 : 1, _ui.radio() ? "Connected" : "Not heard");

  section("This console");
  row("Last restart", 1, b.reset);
  row("Running from", 1, b.slot);
  snprintf(v, sizeof(v), "%lu KB free, lowest %lu KB", (unsigned long)(b.heap_free / 1024), (unsigned long)(b.heap_low / 1024));
  row("Memory", b.heap_low < 16 * 1024 ? 2 : 1, v);

  j.close(']').close('}').close(']').close('}');
  return j.s;
}

// ---- settings ----

std::string ConsoleWeb::settings(uint32_t now_ms) const {
  const bool center = _ui.alive(now_ms) && _ui._have_cl;
  char v[40];
  Json j;
  j.s.reserve(2048);
  j.open('{').flag("center", center).open('[', "items");
  for (const Def &d : kDefs) {
    const int val = _ui.setting_get(d.row), n = _ui.setting_count(d.row);
    const bool idle = _ui.setting_only(d.row) != nullptr;
    _ui.setting_text(d.row, val, v, sizeof(v));
    j.open('{').str("id", d.id).str("label", d.label).num("value", val).str("text", v);
    j.flag("on", (center || !d.center) && !idle);
    if (n) {
      j.open('[', "options");
      for (int i = 0; i < n; i++) {
        _ui.setting_text(d.row, i, v, sizeof(v));
        j.str(nullptr, v);
      }
      j.close(']');
    }
    j.close('}');
  }
  j.close(']');

  const uint8_t sink = _ui.sink();
  const AccItem *pr = sink ? accessory_can_item(sink, ELC_SINK_ITEM_EQ_PRESET) : nullptr;
  if (pr && pr->defined && pr->has_value) {
    bool refused = false;
    auto check = [&](const AccItem *it) {
      refused = refused || (it->result && it->result_ms && now_ms - it->result_ms < kResultMs);
    };
    check(pr);
    j.open('{', "eq").num("preset", pr->value).open('[', "presets");
    for (int i = 0; i < pr->d.option_count(); i++) {
      if (pr->d.option(i, v, sizeof(v))) j.str(nullptr, v);
    }
    j.close(']').open('[', "bands");
    for (int i = 0; i < ELC_EQ_BANDS; i++) {
      const AccItem *it = accessory_can_item(sink, (uint8_t)(ELC_SINK_ITEM_EQ_BAND0 + i));
      if (!it || !it->defined || !it->has_value) continue;
      check(it);
      j.open('{').num("i", i).str("label", elc_eq_band_label(i)).num("db", it->value).close('}');
    }
    j.close(']').flag("refused", refused).close('}');
  }
  j.close('}');
  return j.s;
}

// ---- test sensor data ----

static void options(Json &j, const char *list) {  // "a|b|c"
  std::string one;
  j.open('[', "options");
  for (const char *c = list;; c++) {
    if (*c && *c != '|') {
      one += *c;
      continue;
    }
    j.str(nullptr, one.c_str());
    one.clear();
    if (!*c) break;
  }
  j.close(']');
}

std::string ConsoleWeb::test(uint32_t now_ms) {
  _test.touch(now_ms);
  Json j;
  j.s.reserve(1536);
  j.open('{').flag("on", _test.on()).num("scene", _test.scene());
  options(j, SensorTest::kScenes);
  j.open('[', "items");
  for (int i = 0; i < SensorTest::kItems; i++) {
    const SensorTest::Def &d = SensorTest::kDefs[i];
    j.open('{').str("id", d.id).str("label", d.label).str("unit", d.unit).num("value", _test.value(i));
    j.num("min", d.min).num("max", d.max).num("step", d.step);
    if (d.options) options(j, d.options);
    j.close('}');
  }
  j.close(']').close('}');
  return j.s;
}

const char *ConsoleWeb::set_test(const char *id, int v, uint32_t now_ms) {
  if (!strcmp(id, "on")) {
    if (v != 0 && v != 1) return "Out of range";
    if (!v) _test.stop();
    else if (!_test.on()) {
      const bool fresh = _ui._sensor_ms && now_ms - _ui._sensor_ms < 1000;
      if (fresh && _ui._s.mph > 3.0f) return "Not while the car is moving";
      _test.start(now_ms);
    }
    return nullptr;
  }
  if (!strcmp(id, "scene")) {
    if (v < 0 || v >= SensorTest::kSceneCount) return "Out of range";
    _test.scene(v);
    return nullptr;
  }
  for (int i = 0; i < SensorTest::kItems; i++) {
    if (!strcmp(id, SensorTest::kDefs[i].id)) return _test.set(i, v) ? nullptr : "Out of range";
  }
  return "No such setting";
}

const char *ConsoleWeb::set(const char *id, const char *value, uint32_t now_ms) {
  char *end = nullptr;
  const long v = strtol(value, &end, 10);
  if (end == value || *end || v < -10000 || v > 10000) return "Not a number";
  if (strncmp(id, "t.", 2) == 0) return set_test(id + 2, (int)v, now_ms);
  for (const Def &d : kDefs) {
    if (strcmp(id, d.id) != 0) continue;
    if (d.center && !(_ui.alive(now_ms) && _ui._have_cl)) return "The center screen is not heard";
    if (_ui.setting_only(d.row)) return d.row == ConsoleUi::kRRed ? "Only in the Hunter theme" : "Only in the 60s theme";
    const int n = _ui.setting_count(d.row);
    if (n ? (v < 0 || v >= n) : (v < 10 || v > 100)) return "Out of range";
    if (v != _ui.setting_get(d.row)) _ui.setting_set(d.row, (int)v, now_ms);
    return nullptr;
  }
  if (strncmp(id, "eq", 2) == 0) {  // "eq" the preset, "eq0".."eq9" a band
    int item = ELC_SINK_ITEM_EQ_PRESET;
    if (id[2]) {
      if (id[2] < '0' || id[2] > '9' || id[3]) return "No such setting";
      item = ELC_SINK_ITEM_EQ_BAND0 + (id[2] - '0');
    }
    const uint8_t sink = _ui.sink();
    const AccItem *it = sink ? accessory_can_item(sink, (uint8_t)item) : nullptr;
    if (!it || !it->defined) return "The audio card is not heard";
    if (v < it->d.min || v > it->d.max) return "Out of range";
    return accessory_can_set(sink, (uint8_t)item, (int32_t)v) ? nullptr : "Could not send it";
  }
  return "No such setting";
}
