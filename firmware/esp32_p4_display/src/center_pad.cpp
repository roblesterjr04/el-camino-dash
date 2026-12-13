#include "center_pad.h"

#if defined(ELC_DOOM) && ELC_DOOM

#include <Arduino.h>
#include <BLEDevice.h>
#include <BLESecurity.h>
#include <Preferences.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <string.h>

#include "center_doom.h"
#include "pad_hid.h"

namespace {

// ---- Shared between the BLE task (connect, notifications) and the loop task ------------------------------------

portMUX_TYPE s_mux = portMUX_INITIALIZER_UNLOCKED;

// The latest report per report ID, as raw bytes (decoded in the loop task).
struct RawReport {
  uint8_t id = 0, len = 0;
  bool fresh = false;
  uint8_t data[64];
};
constexpr int kMaxReports = 6;
RawReport s_raw[kMaxReports];

// Report characteristic handle -> report ID (from its Report Reference descriptor).
struct HandleId {
  uint16_t handle;
  uint8_t id;
};
HandleId s_handles[kMaxReports];
int s_nhandles = 0;

PadHid s_hid;                    // written by the BLE task before any report is subscribed
volatile bool s_connected = false;
volatile bool s_pair_req = false, s_forget_req = false;
volatile bool s_task_started = false;

char s_status[80] = "no pad paired";
char s_name[32] = "";
char s_addr[20] = "";  // remembered pad ("" = none)
uint8_t s_addr_type = 0;

BLEClient *s_client = nullptr;
Preferences s_prefs;

void set_status(const char *fmt, const char *arg = "") {
  char b[sizeof(s_status)];
  snprintf(b, sizeof(b), fmt, arg);
  portENTER_CRITICAL(&s_mux);
  memcpy(s_status, b, sizeof(b));
  portEXIT_CRITICAL(&s_mux);
  Serial.printf("[pad] %s\n", b);
}

void on_report(BLERemoteCharacteristic *c, uint8_t *data, size_t len, bool) {
  const uint16_t h = c->getHandle();
  uint8_t id = 0;
  for (int i = 0; i < s_nhandles; i++) {
    if (s_handles[i].handle == h) id = s_handles[i].id;
  }
  if (len > sizeof(s_raw[0].data)) len = sizeof(s_raw[0].data);
  portENTER_CRITICAL(&s_mux);
  RawReport *slot = nullptr;
  for (auto &r : s_raw) {
    if (r.len && r.id == id) slot = &r;
  }
  if (!slot) {
    for (auto &r : s_raw) {
      if (!r.len) {
        slot = &r;
        break;
      }
    }
  }
  if (slot) {
    slot->id = id;
    slot->len = (uint8_t)len;
    memcpy(slot->data, data, len);
    slot->fresh = true;
  }
  portEXIT_CRITICAL(&s_mux);
}

class ClientCb : public BLEClientCallbacks {
  void onConnect(BLEClient *) override {}
  void onDisconnect(BLEClient *) override { s_connected = false; }
};
ClientCb s_client_cb;

// ---- The BLE task -------------------------------------------------------------------------------------------------

bool setup_hid(BLEClient *c) {
  BLERemoteService *svc = c->getService(BLEUUID((uint16_t)0x1812));
  if (!svc) {
    set_status("no HID service");
    return false;
  }
  BLERemoteCharacteristic *map = svc->getCharacteristic(BLEUUID((uint16_t)0x2A4B));
  if (!map) {
    set_status("no report map");
    return false;
  }
  const String desc = map->readValue();
  if (!s_hid.parse((const uint8_t *)desc.c_str(), desc.length())) {
    set_status("not a gamepad (report map of %s bytes)", String(desc.length()).c_str());
    return false;
  }
  // Report mode (the boot protocol has no gamepad).
  if (BLERemoteCharacteristic *pm = svc->getCharacteristic(BLEUUID((uint16_t)0x2A4E))) {
    uint8_t one = 1;
    pm->writeValue(&one, 1, false);
  }
  s_nhandles = 0;
  for (auto &r : s_raw) r = RawReport();
  int subscribed = 0;
  auto *chars = svc->getCharacteristicsByHandle();
  if (!chars) return false;
  for (auto &kv : *chars) {
    BLERemoteCharacteristic *ch = kv.second;
    if (!ch || !ch->getUUID().equals(BLEUUID((uint16_t)0x2A4D)) || !ch->canNotify()) continue;
    uint8_t id = 0;
    if (BLERemoteDescriptor *ref = ch->getDescriptor(BLEUUID((uint16_t)0x2908))) {
      const String v = ref->readValue();
      if (v.length() >= 2) {
        if ((uint8_t)v[1] != 1) continue;  // not an input report
        id = (uint8_t)v[0];
      }
    }
    if (s_nhandles < kMaxReports) s_handles[s_nhandles++] = {ch->getHandle(), id};
    ch->registerForNotify(on_report, true);
    subscribed++;
  }
  if (!subscribed) {
    set_status("no input reports");
    return false;
  }
  return true;
}

bool connect_to(const char *addr, uint8_t type) {
  if (!s_client) {
    s_client = BLEDevice::createClient();
    s_client->setClientCallbacks(&s_client_cb);
  }
  set_status("connecting to %s", addr);
  if (!s_client->connect(BLEAddress(String(addr), type), type, 8000)) {
    set_status("%s: no connection", addr);
    return false;
  }
  // HID needs an encrypted link: bond on the first connection, re-encrypt with the stored keys after that.
  if (!s_client->secureConnection()) {
    set_status("%s: pairing / encryption failed", addr);
    s_client->disconnect();
    return false;
  }
  if (!setup_hid(s_client)) {
    s_client->disconnect();
    return false;
  }
  s_connected = true;
  set_status("connected: %s", s_name[0] ? s_name : addr);
  return true;
}

bool scan_for(bool pairing, uint32_t seconds) {
  BLEScan *scan = BLEDevice::getScan();
  scan->setActiveScan(true);
  scan->setInterval(100);
  scan->setWindow(90);
  BLEScanResults *res = scan->start(seconds, false);
  int best = -1, best_rssi = -999;
  if (res) {
    for (int i = 0; i < res->getCount(); i++) {
      BLEAdvertisedDevice d = res->getDevice(i);
      if (pairing) {
        const bool hid = d.isAdvertisingService(BLEUUID((uint16_t)0x1812));
        const bool pad_look = d.haveAppearance() && (d.getAppearance() & 0xFFC0) == 0x03C0;  // HID category
        if (!(hid || pad_look) || !d.isConnectable()) continue;
        if (d.getRSSI() > best_rssi) {
          best = i;
          best_rssi = d.getRSSI();
        }
      } else if (d.getAddress().toString().equalsIgnoreCase(s_addr)) {
        best = i;
        break;
      }
    }
  }
  if (best < 0) {
    scan->clearResults();
    return false;
  }
  BLEAdvertisedDevice d = res->getDevice(best);
  if (pairing) {
    snprintf(s_addr, sizeof(s_addr), "%s", d.getAddress().toString().c_str());
    s_addr_type = d.getAddressType();
    snprintf(s_name, sizeof(s_name), "%s", d.getName().c_str());
    s_prefs.putString("addr", s_addr);
    s_prefs.putUChar("type", s_addr_type);
    s_prefs.putString("name", s_name);
    Serial.printf("[pad] pairing with %s (%s, %d dBm)\n", s_addr, s_name, best_rssi);
  }
  scan->clearResults();
  return true;
}

void pad_task(void *) {
  BLEDevice::init("ElCamino");
  // Bond (pads refuse HID to an unbonded host), Secure Connections, no display or keys here: Just Works.
  BLESecurity::setAuthenticationMode(true, false, true);
  BLESecurity::setCapability(BLE_HS_IO_NO_INPUT_OUTPUT);
  set_status(s_addr[0] ? "looking for %s" : "no pad paired", s_addr);
  for (;;) {
    if (s_forget_req) {
      s_forget_req = false;
      if (s_client && s_client->isConnected()) s_client->disconnect();
      s_connected = false;
      ble_store_clear();  // the only bonds this board makes are pads
      s_prefs.clear();
      s_addr[0] = s_name[0] = '\0';
      set_status("no pad paired");
    }
    if (s_pair_req) {
      s_pair_req = false;
      if (s_client && s_client->isConnected()) s_client->disconnect();
      s_connected = false;
      set_status("pairing: put the pad in pairing mode (20 s)");
      if (scan_for(true, 20)) {
        connect_to(s_addr, s_addr_type);
      } else {
        set_status(s_addr[0] ? "pairing: no pad found; looking for %s" : "pairing: no pad found", s_addr);
      }
    }
    if (!s_connected && s_addr[0]) {
      // A sleeping pad does not advertise: look for 3 s, rest 5 s (the pad wakes on its Home button and advertises
      // for a while; this catches it within a few seconds).
      if (scan_for(false, 3)) connect_to(s_addr, s_addr_type);
      else {
        char b[sizeof(s_status)];
        snprintf(b, sizeof(b), "looking for %s", s_name[0] ? s_name : s_addr);
        portENTER_CRITICAL(&s_mux);
        memcpy(s_status, b, sizeof(b));
        portEXIT_CRITICAL(&s_mux);
      }
      for (int i = 0; i < 50 && !s_pair_req && !s_forget_req; i++) vTaskDelay(pdMS_TO_TICKS(100));
      continue;
    }
    vTaskDelay(pdMS_TO_TICKS(200));
  }
}

void start_task() {
  if (s_task_started) return;
  s_task_started = true;
  xTaskCreatePinnedToCore(pad_task, "pad", 8192, nullptr, 2, nullptr, 0);
}

PadReport s_state;

}  // namespace

void center_pad_begin() {
  s_prefs.begin("pad", false);
  snprintf(s_addr, sizeof(s_addr), "%s", s_prefs.getString("addr", "").c_str());
  snprintf(s_name, sizeof(s_name), "%s", s_prefs.getString("name", "").c_str());
  s_addr_type = s_prefs.getUChar("type", 0);
  if (s_addr[0]) start_task();  // nothing (not even the radio) until a pad has been paired
}

void center_pad_loop() {
  static bool s_was = false;
  const bool conn = s_connected;
  if (!conn && !s_was) return;
  if (conn) {
    RawReport r[kMaxReports];
    portENTER_CRITICAL(&s_mux);
    for (int i = 0; i < kMaxReports; i++) {
      r[i] = s_raw[i];
      s_raw[i].fresh = false;
    }
    portEXIT_CRITICAL(&s_mux);
    for (auto &x : r) {
      if (x.len && x.fresh) s_hid.apply(x.id, x.data, x.len, s_state);
    }
  } else {
    s_state = PadReport();
  }
  s_was = conn;

  DoomPadState d;
  d.connected = conn;
  d.lx = s_state.lx;
  d.ly = s_state.ly;
  d.rx = s_state.rx;
  const int h = s_state.hat;
  d.up = h == 7 || h == 0 || h == 1;
  d.right = h >= 1 && h <= 3;
  d.down = h >= 3 && h <= 5;
  d.left = h >= 5 && h <= 7;
  auto btn = [&](int n) { return (s_state.buttons >> (n - 1)) & 1u; };
  // Xbox / Android layout: 1 A, 2 B, 4 X, 5 Y, 7 LB, 8 RB, 11 View, 12 Menu, 13 Home, 14 left stick.
  d.fire = s_state.rt > 0.5f || btn(4);
  d.use = btn(1) || btn(5);
  d.run = s_state.lt > 0.5f || btn(2) || btn(14);
  d.prev_weapon = btn(7);
  d.next_weapon = btn(8);
  d.select = btn(11);
  d.start = btn(12);
  d.home = s_state.home;
  center_doom_pad(d);
}

bool center_pad_command(const char *line, char *reply, size_t n) {
  if (strncmp(line, "pad", 3) != 0 || (line[3] != '\0' && line[3] != ' ')) return false;
  const char *arg = line[3] ? line + 4 : "";
  if (!strcmp(arg, "pair")) {
    s_pair_req = true;
    start_task();
    snprintf(reply, n, "pad: pairing for 20 s: hold the pad's pairing button now (Xbox: the button on top)");
  } else if (!strcmp(arg, "forget")) {
    s_forget_req = true;
    snprintf(reply, n, "pad: forgetting %s", s_addr[0] ? s_addr : "(none)");
  } else if (!strcmp(arg, "") || !strcmp(arg, "status")) {
    char st[sizeof(s_status)];
    portENTER_CRITICAL(&s_mux);
    memcpy(st, s_status, sizeof(st));
    portEXIT_CRITICAL(&s_mux);
    snprintf(reply, n, "pad: %s%s%s", st, s_addr[0] ? "; paired: " : "", s_addr[0] ? (s_name[0] ? s_name : s_addr) : "");
  } else {
    snprintf(reply, n, "pad [status] | pad pair | pad forget");
  }
  return true;
}

#endif
