// Host tests for the console as the car's head unit (console_ui.cpp): the control map (left knob volume / mute /
// power / source, right knob tune or skip / seek / OK, the four stateful soft keys), the OLED menu (display settings
// with live edit and undo, sources, the phone, accessory pages from the UI channel, confirmations), pairing and calls,
// warnings.
// Run: ./run_tests.sh

#include <cstdio>
#include <cstring>
#include <vector>

#include <accessory_can.h>

#include "console_ui.h"

static int g_failures = 0;
#define CHECK(cond)                                                 \
  do {                                                              \
    if (!(cond)) {                                                  \
      std::printf("  FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
      g_failures++;                                                 \
    }                                                               \
  } while (0)

static uint32_t T = 10000;

// ---- the bus around the console: its own channel node, and other nodes that talk to it

struct Bus {
  std::vector<ElcCanFrame> frames;
};
static bool capture(const ElcCanFrame &f, void *ctx) {
  ((Bus *)ctx)->frames.push_back(f);
  return true;
}

struct Rig {
  ConsoleUi ui;
  ElcChannels con;   // the console's channel node
  Bus out;           // what the console sent on the channels
  ElcChannels sink;  // a simulated audio card (node 0x14) and radio (0x15)
  ElcChannels radio;
  Bus sink_out, radio_out;

  Rig() {
    ElcNetAnnounce me;
    me.type = ELC_TYPE_CONSOLE;
    me.product = ELC_PRODUCT_CONSOLE;
    std::strcpy(me.name, "Console");
    con.begin(ELC_CAN_NODE_CONSOLE, me, capture, &out);
    con.onTransfer(
        [](const ElcChTransfer &t, void *c) {
          accessory_can_transfer(t, T);
          ((ConsoleUi *)c)->transfer(t, T);
        },
        &ui);
    accessory_can_begin(&con);
    ui.attach(&con);
  }

  /** Frames a node sent, delivered to the console's channel node. */
  void deliver(Bus &b) {
    for (const ElcCanFrame &f : b.frames) con.feed(f, T);
    b.frames.clear();
  }

  void add_sink() {
    ElcNetAnnounce a;
    a.type = ELC_TYPE_AUDIO_SINK;
    a.product = ELC_PRODUCT_AUDIO_CARD;
    a.consumes = elc_ch_bit(ELC_CH_AUDIO_CMD);
    std::strcpy(a.name, "Audio");
    sink.begin(0x14, a, capture, &sink_out);
    sink.poll(0);
    deliver(sink_out);
  }

  void add_radio() {
    ElcNetAnnounce a;
    a.type = ELC_TYPE_RADIO;
    a.product = ELC_PRODUCT_RADIO;
    a.produces = elc_ch_bit(ELC_CH_UI);
    std::strcpy(a.name, "Radio");
    radio.begin(0x15, a, capture, &radio_out);
    radio.poll(0);
    deliver(radio_out);
  }

  void status(uint8_t source, uint8_t volume = 60) {
    ElcChWriter w;
    elc_audio_encode(ElcAudioStatus{volume, 0, 0, 0, 15, source, source == ELC_SRC_RADIO ? (uint8_t)0x15 : (uint8_t)0x14}, w);
    sink.send(ELC_CH_AUDIO_CMD, w);
    deliver(sink_out);
  }

  /** The console's channel messages since the last call, reassembled. */
  std::vector<std::vector<uint8_t>> sent(uint16_t base) {
    std::vector<std::vector<uint8_t>> r;
    ElcChRx rx;
    ElcChTransfer t;
    for (const ElcCanFrame &f : out.frames) {
      if (rx.feed(f, 0, t) && t.base == base) r.emplace_back(t.data, t.data + t.len);
    }
    out.frames.clear();
    return r;
  }
};

static void center(ConsoleUi &ui, uint8_t view = 0) {
  ElcCanFrame f;
  f.id = ELC_CAN_ID_HEARTBEAT_BASE + ELC_CAN_NODE_CENTER;
  f.len = 8;
  ui.feed(f, T);
  ElcCanClusterState c;
  c.center_subview = view;
  elc_can_encode_cluster_state(c, f);
  ui.feed(f, T);
}

static void sensors(ConsoleUi &ui, uint16_t oil_adc = 409) {
  ElcCanSensor s;
  s.engine_rpm = 2200;
  s.pot_adc = 593;
  s.pressure_adc = oil_adc;
  s.therm_adc = 560;
  s.flags = 0x03;
  s.odometer_tenths_mile = 1000;
  ElcCanFrame f[ELC_CAN_SENSOR_FRAMES];
  elc_can_encode_sensor(s, f);
  for (auto &x : f) ui.feed(x, T);
}

/** The console has booted and hears the center and the sensors. */
static void boot(ConsoleUi &ui) {
  ui.tick(T);
  T += ConsoleUi::kBootMs + 300;  // past the power-up bowtie
  center(ui);
  sensors(ui);
  ui.tick(T);
}

static void bridge(ConsoleUi &ui) {
  ElcCanHeartbeat hb;
  hb.node = ELC_CAN_NODE_SLOT0;
  hb.type = ElcCanNodeType::AudioBridge;
  ElcCanFrame f;
  elc_can_encode_heartbeat(hb, f);
  ui.feed(f, T);
}

static void phone(ConsoleUi &ui, uint8_t flags, uint8_t call = ELC_CAN_CALL_IDLE, uint8_t paired = 0) {
  bridge(ui);
  ElcCanPhoneStatus ps;
  ps.flags = flags;
  ps.call = call;
  ps.paired = paired;
  ps.list_serial = 3;
  ps.connected_index = (flags & ELC_CAN_PHONE_CONNECTED) ? 0 : ELC_CAN_PHONE_NONE;
  ElcCanFrame f;
  elc_can_encode_phone_status(0, ps, f);
  ui.feed(f, T);
}

static bool pop(ConsoleUi &ui, ElcCanFrame &f) {
  ConsoleAction a;
  if (!ui.pop_action(a)) return false;
  f = a.frame;
  return true;
}

static void drain(ConsoleUi &ui) {
  ElcCanFrame f;
  while (pop(ui, f)) {
  }
}

/** The next phone command the console queued (command 0 when none). */
static ElcCanPhoneCommandMsg next_phone(ConsoleUi &ui) {
  ElcCanFrame f;
  ElcCanPhoneCommandMsg c;
  c.command = 0;
  while (pop(ui, f)) {
    if (elc_can_decode_phone_command(f, c)) return c;
  }
  c.command = 0;
  return c;
}

/** Select the menu row labelled `label` with the right knob and push it. */
static bool pick(ConsoleUi &ui, const char *label) {
  const ConsoleRow *rows = nullptr;
  const int n = ui.menu_rows(&rows);
  for (int i = 0; i < n; i++) {
    if (!std::strcmp(rows[i].label, label)) {
      ui.right_turn(i - ui.menu_sel(), T);
      ui.right_click(T);
      return true;
    }
  }
  return false;
}

/** The soft key labelled `label` (its index 0..3, top to bottom), -1 when no key says it. */
static int key(ConsoleUi &ui, const char *label) {
  ConsoleKey k[ConsoleUi::kKeys];
  ui.keys(k, T);
  for (int i = 0; i < ConsoleUi::kKeys; i++) {
    if (!std::strcmp(k[i].label, label)) return i;
  }
  return -1;
}

/** Click (or hold) the soft key labelled `label`; false when no key says it. */
static bool press(ConsoleUi &ui, const char *label, bool hold = false) {
  const int i = key(ui, label);
  if (i < 0) return false;
  hold ? ui.key_hold(i, T) : ui.key_click(i, T);
  return true;
}

static const ConsoleRow *row(ConsoleUi &ui, const char *label) {
  const ConsoleRow *rows = nullptr;
  const int n = ui.menu_rows(&rows);
  for (int i = 0; i < n; i++) {
    if (!std::strcmp(rows[i].label, label)) return &rows[i];
  }
  return nullptr;
}

// ---- tests

static void test_drive_pages_and_menu() {
  std::printf("drive pages, menu open / back / exit, display settings live edit and undo\n");
  Rig r;
  ConsoleUi &ui = r.ui;
  boot(ui);
  CHECK(ui.alive(T) && ui.mode() == ConsoleMode::Drive && ui.page() == kPageMedia);
  CHECK(key(ui, "Trip") == 1);  // the right soft key names the next page
  CHECK(press(ui, "Trip") && ui.page() == kPageTrip);
  CHECK(key(ui, "Reset") == 0 && key(ui, "Engine") == 1);  // the trip page's own key on the left
  CHECK(press(ui, "Engine") && press(ui, "Clock") && press(ui, "Media"));
  CHECK(ui.page() == kPageMedia);  // wraps

  ui.right_click(T);  // the right knob push at rest: the menu
  CHECK(ui.mode() == ConsoleMode::Menu && ui.menu_page() == ConsoleUi::kMHome);
  CHECK(key(ui, "Exit") == 0 && key(ui, "Back") < 0);  // on the top page the left key leaves
  CHECK(press(ui, "Exit") && ui.mode() == ConsoleMode::Drive);
  ui.right_click(T);
  CHECK(row(ui, "Source") && row(ui, "Phone") && row(ui, "Display") && row(ui, "Service"));
  CHECK(!row(ui, "Radio"));  // no radio card heard
  CHECK(pick(ui, "Display") && ui.menu_page() == ConsoleUi::kMDisplay);
  CHECK(key(ui, "Back") == 0 && key(ui, "Exit") == 1);
  drain(ui);
  CHECK(pick(ui, "Theme") && ui.mode() == ConsoleMode::Edit);
  CHECK(key(ui, "Undo") == 0 && key(ui, "Done") == 1);
  ui.right_turn(1, T);  // live: the setting goes out as it turns
  ElcCanFrame f;
  ElcCanSettingRequest req;
  CHECK(pop(ui, f) && elc_can_decode_setting_request(f, req) && req.setting == ELC_CAN_SET_THEME && req.value == 2);
  CHECK(press(ui, "Undo"));  // puts it back
  CHECK(pop(ui, f) && elc_can_decode_setting_request(f, req) && req.value == 0 && ui.mode() == ConsoleMode::Menu);
  CHECK(pick(ui, "Theme"));
  ui.right_turn(1, T);
  CHECK(press(ui, "Done") && ui.mode() == ConsoleMode::Menu);  // keeps it
  drain(ui);
  CHECK(press(ui, "Back") && ui.menu_page() == ConsoleUi::kMHome);
  CHECK(pick(ui, "Display"));
  CHECK(press(ui, "Exit") && ui.mode() == ConsoleMode::Drive);  // straight out from any depth
  ui.right_click(T);
  CHECK(pick(ui, "Display"));
  CHECK(press(ui, "Back", true) && ui.mode() == ConsoleMode::Drive);  // Back held: out
  ui.right_click(T);
  CHECK(pick(ui, "Display"));
  ui.right_hold(T);  // the right knob held again: out
  CHECK(ui.mode() == ConsoleMode::Drive);

  // the left knob is the volume in the menu too, never the selection
  ui.right_click(T);
  const int sel = ui.menu_sel();
  ui.left_turn(2, T);
  CHECK(ui.menu_sel() == sel && ui.volume() == 2);
}

static void test_sources_and_radio() {
  std::printf("source cycle, radio tuning, presets, seek, mute and store from the controls\n");
  Rig r;
  ConsoleUi &ui = r.ui;
  boot(ui);
  ui.left_hold(T);  // no audio card: nothing to send
  CHECK(r.sent(ELC_CH_AUDIO_CMD).empty());
  r.add_sink();
  r.add_radio();
  r.status(ELC_SRC_BLUETOOTH);
  CHECK(ui.source(T) == ELC_SRC_BLUETOOTH);

  ui.left_hold(T);  // the left knob held: the next source, by name
  auto m = r.sent(ELC_CH_AUDIO_CMD);
  CHECK(m.size() == 1 && m[0][0] == ELC_AUDIO_SOURCE && m[0][1] == 0x14 && m[0][2] == ELC_SRC_RADIO);
  r.status(ELC_SRC_RADIO);
  CHECK(ui.radio_is_source(T));
  CHECK(key(ui, "Presets") == 0 && key(ui, "Trip") == 1);
  ui.left_hold(T);  // then off ...
  m = r.sent(ELC_CH_AUDIO_CMD);
  CHECK(m.size() == 1 && m[0][2] == ELC_SRC_REQ_OFF);
  r.status(ELC_SRC_OFF);
  ui.left_hold(T);  // ... and round to Bluetooth
  m = r.sent(ELC_CH_AUDIO_CMD);
  CHECK(m.size() == 1 && m[0][2] == ELC_SRC_BLUETOOTH);
  r.status(ELC_SRC_RADIO);

  ui.right_turn(2, T);  // right knob: tune, one step per detent
  m = r.sent(ELC_CH_AUDIO_CMD);
  CHECK(m.size() == 2 && m[0][0] == ELC_AUDIO_MEDIA && m[0][1] == 0x14 && m[0][2] == ELC_MEDIA_TUNE_UP);
  ui.right_turn(-1, T);
  m = r.sent(ELC_CH_AUDIO_CMD);
  CHECK(m.size() == 1 && m[0][2] == ELC_MEDIA_TUNE_DOWN);
  // the preset list: presets 1 and 3 stored (the radio's items 15..26, kHz)
  for (const ElcUiValue &pv : {ElcUiValue{15, 94700}, ElcUiValue{17, 1070}}) {
    ElcUiItem it;
    it.item = pv.item;
    it.kind = ELC_UI_NUMBER;
    it.parent = 14;
    std::snprintf(it.label, sizeof(it.label), "Preset %d", pv.item - 14);
    ElcChWriter iw, vw;
    elc_ui_encode(it, iw);
    elc_ui_encode(pv, vw);
    r.radio.send(ELC_CH_UI, iw);
    r.radio.send(ELC_CH_UI, vw);
  }
  r.deliver(r.radio_out);
  uint32_t khz = 0;
  CHECK(ui.preset_khz(0, &khz) && khz == 94700 && !ui.preset_khz(1, nullptr) && ui.preset_khz(2, &khz) && khz == 1070);
  CHECK(press(ui, "Presets"));  // the preset list, on slot 1
  CHECK(ui.presets_shown() && ui.preset_sel() == 0 && r.sent(ELC_CH_AUDIO_CMD).empty());
  CHECK(key(ui, "Close") == 0 && key(ui, "Store") == 1);
  ui.right_turn(1, T);  // slot 2 is empty: nothing to tune
  CHECK(ui.preset_sel() == 1 && r.sent(ELC_CH_AUDIO_CMD).empty());
  CHECK(press(ui, "Store"));  // a click only says to hold it
  CHECK(r.sent(ELC_CH_AUDIO_CMD).empty());
  CHECK(press(ui, "Store", true));  // held: store the station in slot 2
  m = r.sent(ELC_CH_AUDIO_CMD);
  CHECK(m.size() == 1 && m[0][2] == ELC_MEDIA_PRESET_STORE && m[0][3] == 2);
  ui.right_turn(1, T);  // slot 3 holds 1070 AM: only the highlight moves
  CHECK(ui.preset_sel() == 2 && r.sent(ELC_CH_AUDIO_CMD).empty());
  ui.right_turn(-4, T);  // wraps to slot 11
  CHECK(ui.preset_sel() == 10);
  ui.right_turn(4, T);  // back on slot 3
  ui.right_click(T);  // the push tunes to it and closes the list
  m = r.sent(ELC_CH_AUDIO_CMD);
  CHECK(!ui.presets_shown() && m.size() == 1 && m[0][2] == ELC_MEDIA_PRESET_RECALL && m[0][3] == 3);
  CHECK(ui.mode() == ConsoleMode::Drive);
  ui.remote_click(RemoteKey::Digit1, T);  // a remote's number key: that preset, straight away
  m = r.sent(ELC_CH_AUDIO_CMD);
  CHECK(m.size() == 1 && m[0][2] == ELC_MEDIA_PRESET_RECALL && m[0][3] == 1);
  ui.remote_click(RemoteKey::Digit5, T);  // an empty slot: says so, sends nothing
  CHECK(r.sent(ELC_CH_AUDIO_CMD).empty());
  CHECK(press(ui, "Presets"));
  CHECK(ui.presets_shown() && ui.preset_sel() == 0);  // reopens on slot 1 (no preset reported playing)
  CHECK(press(ui, "Close") && !ui.presets_shown() && r.sent(ELC_CH_AUDIO_CMD).empty());  // Close does not tune
  ui.key_click(0, T + 5);  // an input stamped just after the clock of the next pass (the serial console) ...
  ui.tick(T);
  CHECK(ui.presets_shown());  // ... does not count as long untouched
  T += ConsoleUi::kPresetsIdleMs + 100;
  center(ui);  // the center and the audio card are still there
  sensors(ui);
  r.status(ELC_SRC_RADIO);
  ui.tick(T);
  CHECK(!ui.presets_shown());  // closes by itself when left alone ...
  CHECK(r.sent(ELC_CH_AUDIO_CMD).empty());  // ... without changing the station
  ui.left_ring(1, T);  // the left ring: seek
  m = r.sent(ELC_CH_AUDIO_CMD);
  CHECK(m.size() == 1 && m[0][2] == ELC_MEDIA_SEEK_UP);
  ui.left_ring(-1, T);
  m = r.sent(ELC_CH_AUDIO_CMD);
  CHECK(m.size() == 1 && m[0][2] == ELC_MEDIA_SEEK_DOWN);
  ui.left_click(T);  // the left knob push: mute
  m = r.sent(ELC_CH_AUDIO_CMD);
  CHECK(m.size() == 1 && m[0][2] == ELC_MEDIA_TOGGLE);
  CHECK(press(ui, "Presets", true));  // Presets held: store in the next free slot (0)
  m = r.sent(ELC_CH_AUDIO_CMD);
  CHECK(m.size() == 1 && m[0][2] == ELC_MEDIA_PRESET_STORE && m[0][3] == 0 && !ui.presets_shown());
  ui.right_hold(T);  // held with the radio playing: the voice assistant, not the list or the menu
  CHECK(!ui.presets_shown() && ui.mode() == ConsoleMode::Drive && r.sent(ELC_CH_AUDIO_CMD).empty());
  drain(ui);
  ElcCanFrame f;
  CHECK(!pop(ui, f));  // nothing went to the Bluetooth bridge while the radio plays

  // NOW PLAYING from the radio shows on the media page
  ElcAudioNow np;
  np.source = ELC_SRC_RADIO;
  np.preset = 2;
  std::strcpy(np.line1, "94.7 FM  THE WAVE");
  std::strcpy(np.line2, "Now: Sea Breeze");
  ElcChWriter w;
  elc_audio_encode(np, w);
  r.radio.send(ELC_CH_AUDIO_CMD, w);
  r.deliver(r.radio_out);
  char d[600];
  ui.describe(d, sizeof(d), T);
  CHECK(std::strstr(d, "94.7 FM  THE WAVE") != nullptr);

  // off (from the menu's Source page here): tuning and seeking do nothing, and a push puts the radio back
  r.status(ELC_SRC_OFF);
  CHECK(ui.audio_off(T) && key(ui, "Audio on") == 0);
  r.sent(ELC_CH_AUDIO_CMD);
  ui.right_turn(1, T);
  ui.left_ring(1, T);
  ui.right_hold(T);  // (the voice assistant: no phone here)
  CHECK(r.sent(ELC_CH_AUDIO_CMD).empty() && !ui.presets_shown());
  ui.left_click(T);
  m = r.sent(ELC_CH_AUDIO_CMD);
  CHECK(m.size() == 1 && m[0][0] == ELC_AUDIO_SOURCE && m[0][2] == ELC_SRC_RADIO);
  r.status(ELC_SRC_RADIO);
  r.deliver(r.radio_out);
  ui.remote_click(RemoteKey::Power, T);  // the remote's power: the audio off ...
  m = r.sent(ELC_CH_AUDIO_CMD);
  CHECK(m.size() == 1 && m[0][0] == ELC_AUDIO_SOURCE && m[0][2] == ELC_SRC_REQ_OFF);
  r.status(ELC_SRC_OFF);
  ui.remote_click(RemoteKey::Power, T);  // ... and again: the radio it had back
  m = r.sent(ELC_CH_AUDIO_CMD);
  CHECK(m.size() == 1 && m[0][0] == ELC_AUDIO_SOURCE && m[0][2] == ELC_SRC_RADIO);
  r.status(ELC_SRC_RADIO);
  r.deliver(r.radio_out);

  // the Source page picks one directly
  ui.right_click(T);
  CHECK(row(ui, "Radio") && pick(ui, "Source") && ui.menu_page() == ConsoleUi::kMSource);
  CHECK(row(ui, "Radio") && !std::strcmp(row(ui, "Radio")->value, "Playing"));
  CHECK(row(ui, "Off") != nullptr);
  CHECK(pick(ui, "Bluetooth"));
  m = r.sent(ELC_CH_AUDIO_CMD);
  CHECK(m.size() == 1 && m[0][0] == ELC_AUDIO_SOURCE && m[0][2] == ELC_SRC_BLUETOOTH && ui.mode() == ConsoleMode::Drive);

  // volume: the left knob, to the bridge (0..15) and the audio card (0..100)
  r.status(ELC_SRC_BLUETOOTH, 60);
  phone(ui, ELC_CAN_PHONE_CONNECTED);
  drain(ui);
  ui.left_turn(1, T);
  ElcCanPhoneCommandMsg c = next_phone(ui);
  CHECK(c.command == ELC_CAN_PHONE_CMD_MEDIA_VOLUME && c.arg == 10);
  m = r.sent(ELC_CH_AUDIO_CMD);
  CHECK(m.size() == 1 && m[0][0] == ELC_AUDIO_VOLUME && m[0][2] == 0 && m[0][3] == 67);
}

static void transport(ConsoleUi &ui, uint16_t elapsed, bool playing = true) {
  bridge(ui);
  ElcCanAudioTransport t;
  t.connected = true;
  t.playing = playing;
  t.elapsed_s = elapsed;
  t.duration_s = 200;
  ElcCanFrame f;
  elc_can_encode_audio_transport(0, t, f);
  ui.feed(f, T);
}

static void test_bluetooth_follows_source() {
  std::printf("Bluetooth on the bridge pauses when the source leaves it and plays when it comes back\n");
  Rig r;
  ConsoleUi &ui = r.ui;
  boot(ui);
  r.add_sink();
  r.add_radio();
  r.status(ELC_SRC_BLUETOOTH);
  transport(ui, 10);  // playing: the elapsed time moves
  T += 1000;
  transport(ui, 11);
  center(ui);
  drain(ui);
  r.status(ELC_SRC_RADIO);
  ElcCanPhoneCommandMsg c = next_phone(ui);
  CHECK(c.command == ELC_CAN_PHONE_CMD_MEDIA && c.arg == 4);
  r.status(ELC_SRC_BLUETOOTH);
  c = next_phone(ui);
  CHECK(c.command == ELC_CAN_PHONE_CMD_MEDIA && c.arg == 3);
  // paused before leaving: it stays paused on return
  T += 5000;
  center(ui);
  r.status(ELC_SRC_BLUETOOTH);  // the audio card's 1 Hz STATUS
  transport(ui, 11, false);
  drain(ui);
  r.status(ELC_SRC_RADIO);
  CHECK(next_phone(ui).arg == 4);
  r.status(ELC_SRC_BLUETOOTH);
  CHECK(next_phone(ui).command == 0);
}

static void test_bluetooth_controls() {
  std::printf("Bluetooth: tracks, play / pause, redial, voice assistant, the center view\n");
  Rig r;
  ConsoleUi &ui = r.ui;
  boot(ui);
  phone(ui, ELC_CAN_PHONE_CONNECTED | ELC_CAN_PHONE_HFP);
  drain(ui);
  ui.right_turn(1, T);
  CHECK(next_phone(ui).command == ELC_CAN_PHONE_CMD_MEDIA);
  ui.right_turn(-1, T);
  ElcCanPhoneCommandMsg c = next_phone(ui);
  CHECK(c.command == ELC_CAN_PHONE_CMD_MEDIA && c.arg == 2);
  ui.left_ring(1, T);  // the left ring skips tracks
  c = next_phone(ui);
  CHECK(c.command == ELC_CAN_PHONE_CMD_MEDIA && c.arg == 1);
  ui.left_ring(-1, T);
  c = next_phone(ui);
  CHECK(c.command == ELC_CAN_PHONE_CMD_MEDIA && c.arg == 2);
  CHECK(key(ui, "Redial") == 0 && key(ui, "Trip") == 1);  // a phone for calls: Redial (play / pause is the push)
  CHECK(press(ui, "Redial"));
  CHECK(next_phone(ui).command == ELC_CAN_PHONE_CMD_REDIAL);
  ui.left_click(T);  // the left knob push plays / pauses
  c = next_phone(ui);
  CHECK(c.command == ELC_CAN_PHONE_CMD_MEDIA && c.arg == 0);
  phone(ui, ELC_CAN_PHONE_CONNECTED);  // audio only (no hands-free): the phone page instead
  CHECK(key(ui, "Phone") == 0 && key(ui, "Redial") < 0);
  phone(ui, ELC_CAN_PHONE_CONNECTED | ELC_CAN_PHONE_HFP);
  ui.right_hold(T);  // the right knob held: the voice assistant
  c = next_phone(ui);
  CHECK(c.command == ELC_CAN_PHONE_CMD_VOICE && c.arg == 1 && !ui.presets_shown());
  CHECK(press(ui, "Trip", true));  // the page key held: the next center view
  ElcCanFrame f;
  ElcCanSettingRequest req;
  CHECK(pop(ui, f) && elc_can_decode_setting_request(f, req) && req.setting == ELC_CAN_SET_CENTER_VIEW);
}

static void test_phone_menu_and_pairing() {
  std::printf("phone page: pair, paired list, connect, forget with a confirmation; the pairing code\n");
  Rig r;
  ConsoleUi &ui = r.ui;
  boot(ui);
  phone(ui, ELC_CAN_PHONE_CONNECTED | ELC_CAN_PHONE_HFP, ELC_CAN_CALL_IDLE, 2);
  ElcCanFrame tf[ELC_CAN_PHONE_TEXT_CHUNKS];
  elc_can_encode_phone_text(0, ELC_CAN_PHONE_TEXT_PAIRED + 1, 3, "Rob's iPad", tf);
  for (auto &x : tf) ui.feed(x, T);
  CHECK(!std::strcmp(ui.phone_paired_name(1), "Rob's iPad"));
  drain(ui);
  ui.right_click(T);
  CHECK(pick(ui, "Phone") && ui.menu_page() == ConsoleUi::kMPhone);
  CHECK(pick(ui, "Pair new phone"));
  ElcCanPhoneCommandMsg c = next_phone(ui);
  CHECK(c.command == ELC_CAN_PHONE_CMD_PAIRING && c.arg == 1);
  CHECK(row(ui, "Phone 1") && !std::strcmp(row(ui, "Phone 1")->value, "Connected"));
  CHECK(pick(ui, "Rob's iPad") && ui.menu_page() == ConsoleUi::kMPhoneOne);
  CHECK(pick(ui, "Connect"));
  c = next_phone(ui);
  CHECK(c.command == ELC_CAN_PHONE_CMD_CONNECT && c.arg == 1 && c.list_serial == 3);
  CHECK(pick(ui, "Rob's iPad") && pick(ui, "Forget") && ui.menu_page() == ConsoleUi::kMConfirm);
  CHECK(ui.menu_sel() == 1);  // Cancel first
  CHECK(key(ui, "No") == 0 && key(ui, "Yes") == 1);
  CHECK(press(ui, "No") && ui.menu_page() == ConsoleUi::kMPhoneOne);
  CHECK(pick(ui, "Forget"));
  drain(ui);
  CHECK(press(ui, "Yes"));
  c = next_phone(ui);
  CHECK(c.command == ELC_CAN_PHONE_CMD_FORGET && c.arg == 1 && ui.menu_page() == ConsoleUi::kMPhone);

  // a phone asks to pair: the code takes over, the soft keys reject / pair
  phone(ui, ELC_CAN_PHONE_PAIRING | ELC_CAN_PHONE_CONFIRM);
  ElcCanFrame pf;
  elc_can_encode_phone_pairing(0, 123456, 90, pf);
  ui.feed(pf, T);
  CHECK(ui.pair_shown(T));
  CHECK(key(ui, "Reject") == 0 && key(ui, "Pair") == 1);
  drain(ui);
  ui.right_click(T);  // the knob does not accept a code by accident
  CHECK(next_phone(ui).command == 0);
  CHECK(press(ui, "Pair"));
  c = next_phone(ui);
  CHECK(c.command == ELC_CAN_PHONE_CMD_CONFIRM && c.arg == 1);
  CHECK(press(ui, "Reject"));
  c = next_phone(ui);
  CHECK(c.command == ELC_CAN_PHONE_CMD_CONFIRM && c.arg == 0);
}

static void test_accessory_pages() {
  std::printf("accessory pages from the UI channel: the radio's page, a number editor, a choice, a confirmation\n");
  Rig r;
  ConsoleUi &ui = r.ui;
  boot(ui);
  r.add_sink();
  r.add_radio();
  ElcUiItem on;
  on.item = 0;
  on.kind = ELC_UI_TOGGLE;
  std::strcpy(on.label, "Radio on");
  ElcUiItem fq;
  fq.item = 2;
  fq.kind = ELC_UI_NUMBER;
  fq.exponent = -1;
  fq.min = 875;
  fq.max = 1080;
  fq.step = 1;
  std::strcpy(fq.label, "Frequency");
  std::strcpy(fq.unit, "MHz");
  ElcUiItem st;
  st.item = 10;
  st.kind = ELC_UI_CHOICE;
  st.flags = ELC_UI_F_CONFIRM;
  std::strcpy(st.label, "Store as preset");
  std::strcpy(st.options, "1  --\n2  --");
  for (const ElcUiItem *it : {&on, &fq, &st}) {
    ElcChWriter w;
    elc_ui_encode(*it, w);
    r.radio.send(ELC_CH_UI, w);
  }
  ElcChWriter v1, v2;
  elc_ui_encode(ElcUiValue{0, 1}, v1);
  elc_ui_encode(ElcUiValue{2, 947}, v2);
  r.radio.send(ELC_CH_UI, v1);
  r.radio.send(ELC_CH_UI, v2);
  r.deliver(r.radio_out);
  r.sent(ELC_CH_UI);

  ui.right_click(T);
  CHECK(pick(ui, "Radio") && ui.menu_page() == ConsoleUi::kMAccPage);
  CHECK(row(ui, "Frequency") && !std::strcmp(row(ui, "Frequency")->value, "94.7 MHz"));
  CHECK(row(ui, "Radio on") && !std::strcmp(row(ui, "Radio on")->value, "On"));
  CHECK(pick(ui, "Frequency") && ui.mode() == ConsoleMode::Edit);
  ui.right_turn(3, T);  // the right knob changes values in an editor
  ui.right_click(T);    // and its push sends it
  auto m = r.sent(ELC_CH_UI);
  bool set = false;
  for (auto &p : m) set |= p[0] == ELC_UI_SET && p[1] == 0x15 && p[2] == 2 && p[3] == 0xB6 && p[4] == 0x03;  // 950
  CHECK(set && ui.mode() == ConsoleMode::Menu);
  CHECK(pick(ui, "Radio on"));  // a toggle: SET 0 at once
  m = r.sent(ELC_CH_UI);
  set = false;
  for (auto &p : m) set |= p[0] == ELC_UI_SET && p[2] == 0 && p[3] == 0;
  CHECK(set);
  CHECK(pick(ui, "Store as preset") && ui.menu_page() == ConsoleUi::kMAccChoice);
  CHECK(pick(ui, "2  --") && ui.menu_page() == ConsoleUi::kMConfirm);  // the item asks to confirm
  r.sent(ELC_CH_UI);
  CHECK(press(ui, "No") && ui.menu_page() == ConsoleUi::kMAccPage && r.sent(ELC_CH_UI).empty());
  CHECK(pick(ui, "Store as preset") && pick(ui, "2  --"));
  CHECK(pick(ui, "OK"));
  m = r.sent(ELC_CH_UI);
  set = false;
  for (auto &p : m) set |= p[0] == ELC_UI_SET && p[2] == 10 && p[3] == 1;
  CHECK(set && ui.menu_page() == ConsoleUi::kMAccPage);
}

static void test_alerts() {
  std::printf("warnings: shown at rest, acknowledged with the OK key, re-armed when clear\n");
  Rig r;
  ConsoleUi &ui = r.ui;
  boot(ui);
  sensors(ui, 50);  // low oil pressure at 2200 rpm
  const ConsoleAlert *a = ui.alert(T);
  CHECK(a && !std::strcmp(a->id, "oil"));
  CHECK(key(ui, "OK") == 1 && key(ui, "Trip") < 0);
  CHECK(press(ui, "OK"));
  CHECK(!ui.alert(T));
  sensors(ui);  // clears
  CHECK(!ui.alert(T));
  sensors(ui, 50);
  CHECK(ui.alert(T) != nullptr);
}

static void test_calls() {
  std::printf("calls: the ring answers / declines / mutes / ends, the push moves the audio, the left knob is the call volume\n");
  Rig r;
  ConsoleUi &ui = r.ui;
  boot(ui);
  phone(ui, ELC_CAN_PHONE_CONNECTED | ELC_CAN_PHONE_HFP, ELC_CAN_CALL_INCOMING);
  drain(ui);
  CHECK(ui.call_shown(T));
  CHECK(key(ui, "Decline") == 0 && key(ui, "Answer") == 1);
  CHECK(press(ui, "Answer"));
  CHECK(next_phone(ui).command == ELC_CAN_PHONE_CMD_ANSWER);
  ui.right_click(T);  // the right knob push answers too
  CHECK(next_phone(ui).command == ELC_CAN_PHONE_CMD_ANSWER);
  CHECK(press(ui, "Decline"));
  CHECK(next_phone(ui).command == ELC_CAN_PHONE_CMD_END);
  phone(ui, ELC_CAN_PHONE_CONNECTED | ELC_CAN_PHONE_HFP | ELC_CAN_PHONE_CALL_AUDIO, ELC_CAN_CALL_ACTIVE);
  drain(ui);
  CHECK(key(ui, "End") == 0 && key(ui, "Mute") == 1);
  CHECK(press(ui, "Mute"));
  ElcCanPhoneCommandMsg c = next_phone(ui);
  CHECK(c.command == ELC_CAN_PHONE_CMD_MIC_MUTE && c.arg == 1);
  ui.right_click(T);  // the push in a call: its audio to the phone
  c = next_phone(ui);
  CHECK(c.command == ELC_CAN_PHONE_CMD_AUDIO_ROUTE && c.arg == 0);
  ui.left_turn(1, T);
  CHECK(next_phone(ui).command == ELC_CAN_PHONE_CMD_CALL_VOLUME);
  ui.right_hold(T);  // no menu, no source change in a call
  ui.left_ring(1, T);
  ui.left_hold(T);
  CHECK(ui.mode() == ConsoleMode::Drive && next_phone(ui).command == 0);
  phone(ui, ELC_CAN_PHONE_CONNECTED | ELC_CAN_PHONE_HFP | ELC_CAN_PHONE_MIC_MUTED, ELC_CAN_CALL_WAITING);
  drain(ui);
  CHECK(key(ui, "Ignore") == 0 && key(ui, "Answer") == 1);
  CHECK(press(ui, "Answer"));  // holds the active call
  c = next_phone(ui);
  CHECK(c.command == ELC_CAN_PHONE_CMD_CALL_WAITING && c.arg == 2);
  phone(ui, ELC_CAN_PHONE_CONNECTED | ELC_CAN_PHONE_HFP | ELC_CAN_PHONE_MIC_MUTED, ELC_CAN_CALL_HELD);
  CHECK(key(ui, "End") == 0 && key(ui, "Swap") == 1);
  ui.left_click(T);  // the left knob push: the microphone
  c = next_phone(ui);
  CHECK(c.command == ELC_CAN_PHONE_CMD_MIC_MUTE && c.arg == 0);
}

static void test_call_keeps_source() {
  std::printf("a call: the source it found comes back when it ends\n");
  Rig r;
  ConsoleUi &ui = r.ui;
  boot(ui);
  r.add_sink();
  r.add_radio();
  r.status(ELC_SRC_OFF);
  phone(ui, ELC_CAN_PHONE_CONNECTED | ELC_CAN_PHONE_HFP, ELC_CAN_CALL_INCOMING);
  ui.tick(T);
  r.status(ELC_SRC_RADIO);  // something changed it during the call
  phone(ui, ELC_CAN_PHONE_CONNECTED | ELC_CAN_PHONE_HFP, ELC_CAN_CALL_ACTIVE);
  ui.tick(T);
  r.sent(ELC_CH_AUDIO_CMD);
  phone(ui, ELC_CAN_PHONE_CONNECTED | ELC_CAN_PHONE_HFP, ELC_CAN_CALL_IDLE);
  ui.tick(T);
  auto m = r.sent(ELC_CH_AUDIO_CMD);
  CHECK(m.size() == 1 && m[0][0] == ELC_AUDIO_SOURCE && m[0][2] == ELC_SRC_REQ_OFF);
  // unchanged during the call: nothing to send
  r.status(ELC_SRC_BLUETOOTH);
  phone(ui, ELC_CAN_PHONE_CONNECTED | ELC_CAN_PHONE_HFP, ELC_CAN_CALL_ACTIVE);
  ui.tick(T);
  phone(ui, ELC_CAN_PHONE_CONNECTED | ELC_CAN_PHONE_HFP, ELC_CAN_CALL_IDLE);
  ui.tick(T);
  CHECK(r.sent(ELC_CH_AUDIO_CMD).empty());
}

static void test_trip_reset() {
  std::printf("trip page: Reset is a held key, a click only says so\n");
  Rig r;
  ConsoleUi &ui = r.ui;
  boot(ui);
  CHECK(press(ui, "Trip") && key(ui, "Reset") == 0);
  CHECK(press(ui, "Reset") && !ui.trip_set());
  CHECK(press(ui, "Reset", true) && ui.trip_set() && ui.trip_base() == 1000 && ui.take_persist_dirty());
}

static void test_firmware_update_entry() {
  std::printf("service page: Firmware update asks first, and only while the car stands still\n");
  Rig r;
  ConsoleUi &ui = r.ui;
  boot(ui);
  ui.right_click(T);
  CHECK(pick(ui, "Service") && row(ui, "Firmware update") && !row(ui, "Firmware update")->dim);
  CHECK(pick(ui, "Firmware update") && ui.menu_page() == ConsoleUi::kMConfirm);
  CHECK(!ui.take_fw_request());
  CHECK(pick(ui, "OK") && ui.mode() == ConsoleMode::Drive);  // the menu closes for the update page
  CHECK(ui.take_fw_request() && !ui.take_fw_request());

  // moving: the row is dimmed and a click only says why
  ElcCanSensor s;
  s.speed_rpm = 575;
  s.engine_rpm = 2200;
  s.flags = 0x03;
  ElcCanFrame f[ELC_CAN_SENSOR_FRAMES];
  elc_can_encode_sensor(s, f);
  for (auto &x : f) ui.feed(x, T);
  CHECK(!ui.stopped(T));
  ui.right_click(T);
  CHECK(pick(ui, "Service") && row(ui, "Firmware update") && row(ui, "Firmware update")->dim);
  CHECK(pick(ui, "Firmware update") && ui.menu_page() != ConsoleUi::kMConfirm && !ui.take_fw_request());
  T += 5000;  // the sensors go quiet: no data counts as standing still
  CHECK(ui.stopped(T));
}

static void test_sensor_card_page() {
  std::printf("sensor card: Show advanced reaches advanced items inside groups; its tank size sets the gallons\n");
  Rig r;
  ConsoleUi &ui = r.ui;
  boot(ui);
  ElcChannels card;
  Bus card_out;
  ElcNetAnnounce a;
  a.type = ELC_TYPE_SENSOR;
  a.product = ELC_PRODUCT_SENSOR_CARD;
  a.produces = elc_ch_bit(ELC_CH_UI);
  std::strcpy(a.name, "Sensors");
  card.begin(0x12, a, capture, &card_out);
  card.poll(0);
  ElcUiItem fuel;  // a group on the top page, with a plain item and an advanced one inside
  fuel.item = 0;
  fuel.kind = ELC_UI_GROUP;
  std::strcpy(fuel.label, "Fuel");
  ElcUiItem tank;
  tank.item = 12;
  tank.parent = 0;
  tank.kind = ELC_UI_NUMBER;
  tank.exponent = -1;
  tank.min = 50;
  tank.max = 400;
  std::strcpy(tank.label, "Tank capacity");
  ElcUiItem raw;
  raw.item = 11;
  raw.parent = 0;
  raw.kind = ELC_UI_READOUT;
  raw.flags = ELC_UI_F_RO | ELC_UI_F_ADVANCED;
  std::strcpy(raw.label, "Fuel raw");
  for (const ElcUiItem *it : {&fuel, &tank, &raw}) {
    ElcChWriter w;
    elc_ui_encode(*it, w);
    card.send(ELC_CH_UI, w);
  }
  CHECK(ConsoleUi::tank_gal() == 20.0f);  // no value yet: the default
  ElcChWriter v;
  elc_ui_encode(ElcUiValue{12, 155}, v);
  card.send(ELC_CH_UI, v);
  r.deliver(card_out);
  CHECK(ConsoleUi::tank_gal() > 15.49f && ConsoleUi::tank_gal() < 15.51f);

  ui.right_click(T);
  CHECK(pick(ui, "Accessories") && pick(ui, "Sensors") && ui.menu_page() == ConsoleUi::kMAccPage);
  CHECK(row(ui, "Fuel") && row(ui, "Show advanced"));  // offered on the top page though only a group holds them
  CHECK(pick(ui, "Fuel") && row(ui, "Tank capacity") && !row(ui, "Fuel raw"));
  CHECK(press(ui, "Back") && pick(ui, "Show advanced"));
  CHECK(pick(ui, "Fuel") && row(ui, "Fuel raw"));  // and it holds inside the group
}

static void test_no_center() {
  std::printf("no center: the controls do nothing\n");
  Rig r;
  ConsoleUi &ui = r.ui;
  ui.tick(T);
  T += ConsoleUi::kBootMs + 300;
  ui.tick(T);
  CHECK(!ui.alive(T));
  ConsoleKey k[ConsoleUi::kKeys];
  ui.keys(k, T);
  for (auto &x : k) CHECK(!x.label[0]);
  ui.right_hold(T);
  ui.key_click(1, T);
  ui.left_turn(3, T);
  ui.left_ring(1, T);
  CHECK(ui.mode() == ConsoleMode::Drive && ui.page() == kPageMedia);
  ElcCanFrame f;
  CHECK(!pop(ui, f));
}

/** STATUS from the audio card with its flags (aux fitted, muted). */
static void card_status(Rig &r, uint8_t source, uint8_t flags) {
  ElcChWriter w;
  const uint8_t node = source == ELC_SRC_RADIO ? 0x15 : (source ? 0x14 : 0);
  elc_audio_encode(ElcAudioStatus{60, flags, 0, 0, 15, source, node}, w);
  r.sink.send(ELC_CH_AUDIO_CMD, w);
  r.deliver(r.sink_out);
}

static void test_card_is_bridge() {
  std::printf("the audio card is the Bluetooth bridge too: one command each, aux in as a source\n");
  Rig r;
  ConsoleUi &ui = r.ui;
  boot(ui);
  r.add_sink();
  // the card's Bluetooth frames come from its own node, 0x14 (index 4 of the old numbering)
  ElcCanHeartbeat hb;
  hb.node = 0x14;
  hb.type = ElcCanNodeType::AudioBridge;
  ElcCanFrame f;
  elc_can_encode_heartbeat(hb, f);
  ui.feed(f, T);
  ElcCanPhoneStatus ps;
  ps.flags = ELC_CAN_PHONE_CONNECTED | ELC_CAN_PHONE_HFP;
  ps.connected_index = 0;
  elc_can_encode_phone_status(4, ps, f);
  ui.feed(f, T);
  card_status(r, ELC_SRC_BLUETOOTH, ELC_AUDIO_F_AUX);
  CHECK(ui.sink_is_bridge());
  drain(ui);
  r.sent(ELC_CH_AUDIO_CMD);
  auto count = [&](uint8_t op) {
    int n = 0;
    for (auto &m : r.sent(ELC_CH_AUDIO_CMD)) n += m[0] == op;
    return n;
  };
  ui.left_turn(1, T);  // the volume: AUDIO_CMD only, not phone command 15 as well
  CHECK(next_phone(ui).command == 0 && count(ELC_AUDIO_VOLUME) == 1);
  ui.left_click(T);  // play / pause: once, as MEDIA
  CHECK(next_phone(ui).command == 0 && count(ELC_AUDIO_MEDIA) == 1);
  ui.right_turn(1, T);  // a track: once
  CHECK(next_phone(ui).command == 0 && count(ELC_AUDIO_MEDIA) == 1);
  ui.left_ring(-1, T);
  CHECK(next_phone(ui).command == 0 && count(ELC_AUDIO_MEDIA) == 1);
  card_status(r, ELC_SRC_OFF, ELC_AUDIO_F_AUX);  // the card pauses its own Bluetooth: no old-frame pause
  CHECK(next_phone(ui).command == 0);
  card_status(r, ELC_SRC_BLUETOOTH, ELC_AUDIO_F_AUX);
  CHECK(next_phone(ui).command == 0);
  ui.left_hold(T);  // no radio: Bluetooth -> aux in
  auto m = r.sent(ELC_CH_AUDIO_CMD);
  CHECK(m.size() == 1 && m[0][0] == ELC_AUDIO_SOURCE && m[0][2] == ELC_SRC_AUX);
  card_status(r, ELC_SRC_AUX, ELC_AUDIO_F_AUX);
  CHECK(ui.aux_is_source(T));
  ui.right_turn(2, T);  // nothing to tune or skip
  ui.left_ring(1, T);
  CHECK(r.sent(ELC_CH_AUDIO_CMD).empty() && next_phone(ui).command == 0);
  ui.left_click(T);  // push: the card mutes
  m = r.sent(ELC_CH_AUDIO_CMD);
  CHECK(m.size() == 1 && m[0][0] == ELC_AUDIO_VOLUME && m[0][2] == 2);
  ui.right_click(T);
  CHECK(pick(ui, "Source"));
  CHECK(row(ui, "Aux in") && !std::strcmp(row(ui, "Aux in")->value, "Playing"));
  card_status(r, ELC_SRC_AUX, 0);  // a card with no aux (a DevKit): not offered
  CHECK(!row(ui, "Aux in"));
}

static void test_equalizer() {
  std::printf("the Equalizer: Sound on the menu, the bars, a band edited live and undone, the presets\n");
  Rig r;
  ConsoleUi &ui = r.ui;
  boot(ui);
  r.add_sink();
  card_status(r, ELC_SRC_BLUETOOTH, 0);
  // the card's page, as sink.cpp describes it
  std::vector<ElcUiItem> items;
  ElcUiItem chime;
  chime.item = ELC_SINK_ITEM_CHIME_VOL;
  chime.kind = ELC_UI_NUMBER;
  chime.min = 1;
  chime.max = 15;
  chime.step = 1;
  std::strcpy(chime.label, "Chime volume");
  items.push_back(chime);
  ElcUiItem grp;
  grp.item = ELC_SINK_ITEM_EQ;
  grp.kind = ELC_UI_GROUP;
  std::strcpy(grp.label, "Equalizer");
  items.push_back(grp);
  ElcUiItem pr;
  pr.item = ELC_SINK_ITEM_EQ_PRESET;
  pr.parent = ELC_SINK_ITEM_EQ;
  pr.kind = ELC_UI_CHOICE;
  pr.max = ELC_EQ_PRESET_CUSTOM;
  std::strcpy(pr.label, "Preset");
  std::strcpy(pr.options, ELC_EQ_PRESETS);
  items.push_back(pr);
  for (int b = 0; b < ELC_EQ_BANDS; b++) {
    ElcUiItem band;
    band.item = (uint8_t)(ELC_SINK_ITEM_EQ_BAND0 + b);
    band.parent = ELC_SINK_ITEM_EQ;
    band.kind = ELC_UI_NUMBER;
    band.min = -12;
    band.max = 12;
    band.step = 1;
    std::snprintf(band.label, sizeof(band.label), "%s Hz", elc_eq_band_label(b));
    items.push_back(band);
  }
  const int rock[10] = {5, 4, 2, -1, -2, -1, 1, 3, 4, 4};
  for (const ElcUiItem &it : items) {
    ElcChWriter w;
    elc_ui_encode(it, w);
    r.sink.send(ELC_CH_UI, w);
  }
  r.deliver(r.sink_out);
  for (int b = 0; b <= ELC_EQ_BANDS; b++) {
    ElcChWriter w;
    if (b == ELC_EQ_BANDS) elc_ui_encode(ElcUiValue{ELC_SINK_ITEM_EQ_PRESET, 4}, w);
    else elc_ui_encode(ElcUiValue{(uint8_t)(ELC_SINK_ITEM_EQ_BAND0 + b), rock[b]}, w);
    r.sink.send(ELC_CH_UI, w);
    r.deliver(r.sink_out);
  }
  ui.tick(T);
  ui.right_click(T);  // the menu: Sound says the preset
  CHECK(row(ui, "Sound") && !std::strcmp(row(ui, "Sound")->value, "Rock"));
  CHECK(pick(ui, "Sound") && ui.menu_page() == ConsoleUi::kMAccPage);
  CHECK(pick(ui, "Equalizer") && ui.menu_page() == ConsoleUi::kMEq);  // its own screen, not a list
  const ConsoleRow *rows = nullptr;
  CHECK(ui.menu_rows(&rows) == 10 && !std::strcmp(rows[5].label, "1k") && !std::strcmp(rows[5].value, "-1 dB"));
  int db = 0;
  CHECK(ui.eq_band(0, &db) && db == 5);
  CHECK(key(ui, "Back") == 0 && key(ui, "Presets") == 1);
  ui.right_turn(5, T);  // the right knob moves along the bands
  CHECK(ui.menu_sel() == 5);
  ui.right_turn(20, T);
  CHECK(ui.menu_sel() == 9);
  ui.right_turn(-4, T);
  ui.right_click(T);  // push: edit 1 kHz
  CHECK(ui.mode() == ConsoleMode::Edit && key(ui, "Undo") == 0 && key(ui, "Done") == 1);
  r.sent(ELC_CH_UI);
  ui.right_turn(3, T);  // live: a SET as it turns
  ui.right_turn(20, T);  // stops at +12
  int sets = 0, last = 99;
  for (auto &p : r.sent(ELC_CH_UI)) {
    if (p[0] == ELC_UI_SET && p[1] == 0x14 && p[2] == ELC_SINK_ITEM_EQ_BAND0 + 5) {
      sets++;
      last = (int8_t)p[3];
    }
  }
  CHECK(sets == 2 && last == 12);
  CHECK(ui.menu_rows(&rows) == 10 && !std::strcmp(rows[5].value, "+12 dB"));
  CHECK(press(ui, "Undo") && ui.mode() == ConsoleMode::Menu);  // back to where it was
  sets = 0;
  for (auto &p : r.sent(ELC_CH_UI)) {
    if (p[0] == ELC_UI_SET && p[2] == ELC_SINK_ITEM_EQ_BAND0 + 5) {
      sets++;
      last = (int8_t)p[3];
    }
  }
  CHECK(sets == 1 && last == -1);
  CHECK(press(ui, "Presets") && ui.menu_page() == ConsoleUi::kMAccChoice);
  CHECK(pick(ui, "Flat") && ui.menu_page() == ConsoleUi::kMEq);  // picked: back on the bars
  bool flat = false;
  for (auto &p : r.sent(ELC_CH_UI)) flat |= p[0] == ELC_UI_SET && p[2] == ELC_SINK_ITEM_EQ_PRESET && p[3] == 0;
  CHECK(flat);
  CHECK(press(ui, "Back") && ui.menu_page() == ConsoleUi::kMAccPage);
}

// ---- the Apple remote: NEC decoding, presses / clicks / holds, and what each button does

/** The marks and spaces the TSOP puts out for one NEC frame (lengths a little off, as a real remote's are). */
static std::vector<std::pair<bool, uint32_t>> nec_frame(uint32_t code) {
  std::vector<std::pair<bool, uint32_t>> v = {{false, 40000}, {true, 9100}, {false, 4400}};
  for (int i = 0; i < 32; i++) {
    v.push_back({true, 600});
    v.push_back({false, (code >> i) & 1 ? 1650u : 520u});
  }
  v.push_back({true, 600});
  return v;
}
static uint32_t apple(uint8_t cmd, uint8_t id = 0x4A) { return 0x87EEu | (uint32_t)cmd << 16 | (uint32_t)id << 24; }

static void test_ir_remote() {
  std::printf("IR remotes (Apple, Sirius): NEC frames and repeats, presses, clicks, holds, the buttons on the console\n");
  NecDecoder d;
  uint32_t code = 0;
  int frames = 0;
  for (auto &e : nec_frame(apple(0x0B))) frames += d.feed(e.first, e.second, &code) == NecDecoder::kFrame;
  CHECK(frames == 1 && code == apple(0x0B) && remote_key(code) == RemoteKey::Up);
  // a repeat: 9 ms mark, 2.25 ms space, a mark
  CHECK(d.feed(false, 96000, &code) == NecDecoder::kNothing && d.feed(true, 9000, &code) == NecDecoder::kNothing);
  CHECK(d.feed(false, 2250, &code) == NecDecoder::kNothing && d.feed(true, 560, &code) == NecDecoder::kRepeat);
  // a broken frame (a space that fits nothing) gives nothing, and the next one decodes
  auto bad = nec_frame(apple(0x02));
  bad[20].second = 3000;
  frames = 0;
  for (auto &e : bad) frames += d.feed(e.first, e.second, &code) == NecDecoder::kFrame;
  for (auto &e : nec_frame(apple(0x03))) frames += d.feed(e.first, e.second, &code) == NecDecoder::kFrame;
  CHECK(frames == 1 && remote_key(code) == RemoteKey::Menu);
  // either value of bit 0, the aluminum remote's own codes, and other remotes
  CHECK(remote_key(apple(0x0A)) == RemoteKey::Up && remote_key(apple(0x0C)) == RemoteKey::Down);
  CHECK(remote_key(apple(0x08)) == RemoteKey::Left && remote_key(apple(0x07)) == RemoteKey::Right);
  CHECK(remote_key(apple(0x04)) == RemoteKey::Select && remote_key(apple(0x5D)) == RemoteKey::Select);
  CHECK(remote_key(apple(0x5E)) == RemoteKey::Play && remote_key(0x00FF02FDu) == RemoteKey::None);
  // the Sirius radio remote (address 0x01, codes read off one), and a frame whose command check fails
  CHECK(remote_key(0xFD02FE01u) == RemoteKey::Up && remote_key(0xFB04FE01u) == RemoteKey::Down);
  CHECK(remote_key(0xFC03FE01u) == RemoteKey::Sel && remote_key(0xF906FE01u) == RemoteKey::Left);
  CHECK(remote_key(0xFA05FE01u) == RemoteKey::Right && remote_key(0xF708FE01u) == RemoteKey::Menu);
  CHECK(remote_key(0xF50AFE01u) == RemoteKey::VolUp && remote_key(0xF10EFE01u) == RemoteKey::VolDown);
  CHECK(remote_key(0xE31CFE01u) == RemoteKey::Mute && remote_key(0xF30CFE01u) == RemoteKey::Band);
  CHECK(remote_key(0xEF10FE01u) == RemoteKey::Digit1 && remote_key(0xEB14FE01u) == RemoteKey::Digit4);
  CHECK(remote_key(0xE718FE01u) == RemoteKey::Digit7 && remote_key(0xE51AFE01u) == RemoteKey::Digit9);
  CHECK(remote_key(0xEC13FE01u) == RemoteKey::None && remote_key(0xE21DFE01u) == RemoteKey::None);  // a gap; 0
  CHECK(remote_key(0xFC02FE01u) == RemoteKey::None);
  CHECK(remote_key(0xFC03FB04u) == RemoteKey::None);  // another remote's (a TV's) code

  uint32_t t = 1000;
  IrRemote rm(650);
  RemoteEvents ev;
  // Up: a step at once, then auto-repeat once held past the delay
  rm.frame(apple(0x0B), t);
  rm.poll(ev, t);
  CHECK(ev.press == RemoteKey::Up && ev.click == RemoteKey::None);
  int steps = 0;
  for (int i = 1; i <= 8; i++) {  // 864 ms of repeats
    t += 108;
    rm.repeat(t);
    rm.poll(ev, t);
    steps += ev.step == RemoteKey::Up;
  }
  CHECK(steps >= 3 && steps <= 5);
  t += 250;
  rm.poll(ev, t);
  CHECK(rm.down() == RemoteKey::None && ev.click == RemoteKey::None);  // Up / Down have no click
  // Select tapped: a click once the repeats stop
  rm.frame(apple(0x04), t);
  rm.poll(ev, t);
  CHECK(ev.press == RemoteKey::Select && ev.click == RemoteKey::None);
  t += 108;
  rm.repeat(t);
  t += 210;
  rm.poll(ev, t);
  CHECK(ev.click == RemoteKey::Select && ev.hold == RemoteKey::None);
  // Menu held: one hold, no click; the hold only counts what the repeats show
  rm.frame(apple(0x03), t);
  rm.poll(ev, t);
  int holds = 0;
  for (int i = 1; i <= 5; i++) {  // 540 ms: not yet
    t += 108;
    rm.repeat(t);
    rm.poll(ev, t);
    holds += ev.hold == RemoteKey::Menu;
  }
  t += 150;
  rm.poll(ev, t);
  CHECK(holds == 0 && ev.hold == RemoteKey::None);  // the clock passed 650 ms but no repeat said it was still down
  for (int i = 1; i <= 4; i++) {
    t += 108;
    rm.repeat(t);
    rm.poll(ev, t);
    holds += ev.hold == RemoteKey::Menu;
  }
  t += 250;
  rm.poll(ev, t);
  CHECK(holds == 1 && ev.click == RemoteKey::None);
  // the aluminum remote's play, then the white remote's select for old receivers: one play
  rm.frame(apple(0x5F), t);
  rm.poll(ev, t);
  rm.frame(apple(0x05), t + 40);
  rm.poll(ev, t + 40);
  CHECK(ev.press == RemoteKey::None && rm.down() == RemoteKey::Play);
  t += 300;
  rm.poll(ev, t);
  CHECK(ev.click == RemoteKey::Play);

  // on the console
  Rig r;
  ConsoleUi &ui = r.ui;
  boot(ui);
  ui.remote_click(RemoteKey::Menu, T);  // at rest: the menu
  CHECK(ui.mode() == ConsoleMode::Menu && ui.menu_page() == ConsoleUi::kMHome && ui.menu_sel() == 0);
  ui.remote_press(RemoteKey::Down, T);  // down the list
  ui.remote_press(RemoteKey::Down, T);
  CHECK(ui.menu_sel() == 2);
  ui.remote_press(RemoteKey::Up, T);
  CHECK(ui.menu_sel() == 1);
  CHECK(row(ui, "Display"));
  int display = -1;
  const ConsoleRow *rows = nullptr;
  for (int i = 0, n = ui.menu_rows(&rows); i < n; i++) {
    if (!std::strcmp(rows[i].label, "Display")) display = i;
  }
  while (ui.menu_sel() < display) ui.remote_press(RemoteKey::Down, T);
  ui.remote_click(RemoteKey::Select, T);  // OK
  CHECK(ui.menu_page() == ConsoleUi::kMDisplay);
  ui.remote_click(RemoteKey::Menu, T);  // Back
  CHECK(ui.mode() == ConsoleMode::Menu && ui.menu_page() == ConsoleUi::kMHome);
  ui.remote_click(RemoteKey::Menu, T);  // on the top page: Exit
  CHECK(ui.mode() == ConsoleMode::Drive);
  ui.remote_click(RemoteKey::Menu, T);
  CHECK(pick(ui, "Display"));
  ui.remote_hold(RemoteKey::Menu, T);  // held: straight out
  CHECK(ui.mode() == ConsoleMode::Drive);
  // the Sirius SEL: at rest the left knob's push (play / pause, mute), not the menu; in the menu OK
  r.add_sink();
  r.add_radio();
  r.status(ELC_SRC_RADIO);
  r.sent(ELC_CH_AUDIO_CMD);
  ui.remote_click(RemoteKey::Sel, T);
  std::vector<std::vector<uint8_t>> sel = r.sent(ELC_CH_AUDIO_CMD);
  CHECK(ui.mode() == ConsoleMode::Drive && sel.size() == 1 && sel[0][2] == ELC_MEDIA_TOGGLE);
  ui.remote_click(RemoteKey::Sel, T);  // and back
  drain(ui);
  ui.remote_click(RemoteKey::Menu, T);
  ui.remote_click(RemoteKey::Sel, T);  // OK: into the highlighted row's page
  CHECK(ui.mode() == ConsoleMode::Menu && ui.menu_page() != ConsoleUi::kMHome);
  ui.remote_hold(RemoteKey::Sel, T);  // held in the menu: out
  CHECK(ui.mode() == ConsoleMode::Drive);
  CHECK(key(ui, "Trip") == 1);
  ui.remote_click(RemoteKey::Right, T);  // the right soft key: the next page
  CHECK(ui.page() == kPageTrip);
  CHECK(remote_key(0xFE01FE01u) == RemoteKey::Display && remote_key(0xFF00FE01u) == RemoteKey::Power);
  ui.remote_click(RemoteKey::Display, T);  // DISPLAY: the next page too
  CHECK(ui.page() == kPageEngine);
  ui.remote_click(RemoteKey::Menu, T);
  ui.remote_click(RemoteKey::Display, T);  // not over the menu
  CHECK(ui.mode() == ConsoleMode::Menu && ui.page() == kPageEngine);
  ui.remote_hold(RemoteKey::Menu, T);
  drain(ui);
  const int vol = ui.volume();
  ui.remote_press(RemoteKey::VolUp, T);  // Vol +: the left knob's turn, the volume
  ui.remote_press(RemoteKey::VolUp, T);
  ui.remote_press(RemoteKey::VolDown, T);
  CHECK(ui.volume() == vol + 1);
  drain(ui);
}

static void test_oled_drive() {
  std::printf("OLED drive: the panel current on the Display page, live, undone, kept\n");
  Rig r;
  ConsoleUi &ui = r.ui;
  ui.restore(false, 0, ConsoleContrast::Auto, 200);  // out of range from the store: clamped
  CHECK(ui.oled_drive() == 100);
  ui.restore(false, 0, ConsoleContrast::Auto);
  CHECK(ui.oled_drive() == ConsoleUi::kDriveDefault);
  boot(ui);
  ui.take_persist_dirty();
  ui.right_click(T);
  CHECK(pick(ui, "Display") && row(ui, "OLED drive"));
  CHECK(pick(ui, "OLED drive") && ui.mode() == ConsoleMode::Edit);
  ui.right_turn(2, T);  // live: two steps of 5 %
  CHECK(ui.oled_drive() == 70 && ui.take_persist_dirty());
  CHECK(press(ui, "Undo") && ui.oled_drive() == 60);
  CHECK(pick(ui, "OLED drive"));
  ui.right_turn(20, T);  // tops out at 100 %
  CHECK(press(ui, "Done") && ui.oled_drive() == 100 && ui.take_persist_dirty());
  CHECK(pick(ui, "OLED drive"));
  ui.right_turn(-30, T);  // and bottoms out at 10 %
  CHECK(press(ui, "Done") && ui.oled_drive() == 10);
  drain(ui);
}

/** The center's 0x210 with black panel on or off (and its level). */
static void center_black(ConsoleUi &ui, bool on, uint8_t level = ELC_CAN_BLACK_LEVEL_DEFAULT) {
  ElcCanFrame f;
  f.id = ELC_CAN_ID_HEARTBEAT_BASE + ELC_CAN_NODE_CENTER;
  f.len = 8;
  ui.feed(f, T);
  ElcCanClusterState c;
  if (on) c.flags |= ELC_CAN_CLUSTER_BLACK_PANEL;
  c.black_level = level;
  elc_can_encode_cluster_state(c, f);
  ui.feed(f, T);
}

/** Time passes in black panel, the center and the sensors still talking (stale sensors would be a warning). */
static void later(ConsoleUi &ui, uint32_t ms = ConsoleUi::kBlackWakeMs) {
  T += ms;
  center_black(ui, true);
  sensors(ui);
}

static void test_black_panel() {
  std::printf("black panel: the long hold asks the center, the OLED goes dark and wakes for controls, calls, warnings\n");
  Rig r;
  ConsoleUi &ui = r.ui;
  boot(ui);
  drain(ui);
  CHECK(!ui.black_panel(T) && !ui.oled_dark(T));
  ui.black_hold(T);  // the right ring held left 3 s: a toggle to the center, which owns it
  ElcCanFrame f;
  ElcCanSettingRequest req;
  CHECK(pop(ui, f) && elc_can_decode_setting_request(f, req) && req.setting == ELC_CAN_SET_BLACK_PANEL && req.value == 2);
  CHECK(!pop(ui, f));
  center_black(ui, true);  // the center's answer
  CHECK(ui.black_panel(T) && ui.oled_dark(T));  // dark at once: no wake after the hold itself
  CHECK(ui.level_scale() <= 0.35f);

  ui.left_turn(1, T);  // a control: the OLED shows (dimmed) for a while, and the volume still changes
  CHECK(!ui.oled_dark(T) && ui.volume() == 1);
  later(ui);
  CHECK(ui.oled_dark(T));

  ui.right_click(T);  // the menu stays lit while it is open
  CHECK(ui.mode() == ConsoleMode::Menu);
  later(ui, ConsoleUi::kBlackWakeMs * 2);
  CHECK(!ui.oled_dark(T));
  CHECK(pick(ui, "Display") && row(ui, "Black panel") && row(ui, "Black panel level"));
  drain(ui);
  CHECK(pick(ui, "Black panel level") && ui.mode() == ConsoleMode::Edit);
  ui.right_turn(3, T);  // live, one raw level a detent
  CHECK(pop(ui, f) && elc_can_decode_setting_request(f, req) && req.setting == ELC_CAN_SET_BLACK_LEVEL);
  CHECK(req.value == ELC_CAN_BLACK_LEVEL_DEFAULT + 3);
  drain(ui);
  ui.right_turn(-100, T);  // bottoms out at the minimum
  CHECK(pop(ui, f) && elc_can_decode_setting_request(f, req) && req.value == ELC_CAN_BLACK_LEVEL_MIN);
  CHECK(press(ui, "Undo") && pop(ui, f) && elc_can_decode_setting_request(f, req) &&
        req.value == ELC_CAN_BLACK_LEVEL_DEFAULT);
  ui.right_hold(T);  // out of the menu
  CHECK(ui.mode() == ConsoleMode::Drive);
  later(ui);
  CHECK(ui.oled_dark(T));

  sensors(ui, 50);  // a warning lights the OLED until it is acknowledged
  CHECK(ui.alert(T) && !ui.oled_dark(T));
  CHECK(press(ui, "OK"));
  later(ui);
  CHECK(ui.oled_dark(T));

  phone(ui, ELC_CAN_PHONE_CONNECTED | ELC_CAN_PHONE_HFP, ELC_CAN_CALL_INCOMING);  // so does a call
  CHECK(ui.call_shown(T) && !ui.oled_dark(T));
  phone(ui, ELC_CAN_PHONE_CONNECTED | ELC_CAN_PHONE_HFP, ELC_CAN_CALL_IDLE);
  CHECK(ui.oled_dark(T));

  drain(ui);
  ui.black_hold(T);  // and the long hold again: off
  CHECK(pop(ui, f) && elc_can_decode_setting_request(f, req) && req.setting == ELC_CAN_SET_BLACK_PANEL && req.value == 2);
  center_black(ui, false);
  CHECK(!ui.black_panel(T) && !ui.oled_dark(T));

  // A center that went quiet: the console lights again rather than stay dark.
  later(ui);
  CHECK(ui.oled_dark(T));
  T += ConsoleUi::kCenterGoneMs;  // nothing heard since
  CHECK(!ui.black_panel(T) && !ui.oled_dark(T));
}

int main() {
  test_drive_pages_and_menu();
  test_sources_and_radio();
  test_bluetooth_controls();
  test_bluetooth_follows_source();
  test_phone_menu_and_pairing();
  test_accessory_pages();
  test_alerts();
  test_calls();
  test_call_keeps_source();
  test_trip_reset();
  test_firmware_update_entry();
  test_sensor_card_page();
  test_no_center();
  test_card_is_bridge();
  test_equalizer();
  test_ir_remote();
  test_oled_drive();
  test_black_panel();
  if (g_failures) {
    std::printf("%d FAILED\n", g_failures);
    return 1;
  }
  std::printf("all passed\n");
  return 0;
}
