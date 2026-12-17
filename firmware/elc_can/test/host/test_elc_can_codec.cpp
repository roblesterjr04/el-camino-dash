// Host tests for the CAN frame codecs (elc_can/src/elc_can_codec.cpp). Run: ./run_tests.sh

#include <elc_can.h>
#include <elc_can_codec.h>
#include <elc_time_zones.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <initializer_list>
#include <string>
#include <vector>
#include <cstring>

static int g_failures = 0;
#define CHECK(cond)                                                    \
  do {                                                                 \
    if (!(cond)) {                                                     \
      std::printf("  FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);    \
      g_failures++;                                                    \
    }                                                                  \
  } while (0)

static void test_sensor_round_trip() {
  std::printf("sensor round trip\n");
  ElcCanSensor s;
  s.pot_adc = 512;
  s.therm_adc = 600;
  s.pressure_adc = 300;
  s.voltage_adc = 720;
  s.ambient_adc = 480;
  s.speed_rpm = 70000;  // > 16 bits on purpose
  s.engine_rpm = 2400;
  s.flags = 0x03;
  s.faults = 0x8201;
  s.odometer_tenths_mile = 966486;
  s.dte_tenths_mile = 2750;
  s.mpg_instant_x10 = 185;
  s.mpg_average_x10 = 172;
  s.has_fuel_economy = true;
  s.seq = 42;

  ElcCanFrame f[ELC_CAN_SENSOR_FRAMES];
  elc_can_encode_sensor(s, f);
  CHECK(f[0].id == 0x100 && f[1].id == 0x101 && f[2].id == 0x102 && f[3].id == 0x103 && f[4].id == 0x104);
  for (const ElcCanFrame &x : f) CHECK(x.len >= 1 && x.len <= 8);
  // Little-endian on the wire.
  CHECK(f[1].data[0] == 0x00 && f[1].data[1] == 0x02);

  ElcCanSensorDecoder d;
  for (size_t i = 0; i + 1 < ELC_CAN_SENSOR_FRAMES; i++) {
    CHECK(d.feed(f[i]));
    CHECK(!d.complete());
  }
  CHECK(d.feed(f[ELC_CAN_SENSOR_FRAMES - 1]));
  CHECK(d.complete());
  const ElcCanSensor &v = d.value();
  CHECK(v.pot_adc == 512 && v.therm_adc == 600 && v.pressure_adc == 300 && v.voltage_adc == 720);
  CHECK(v.ambient_adc == 480 && v.flags == 0x03 && v.faults == 0x8201 && v.seq == 42);
  CHECK(v.speed_rpm == 70000 && v.engine_rpm == 2400);
  CHECK(v.odometer_tenths_mile == 966486 && v.dte_tenths_mile == 2750);
  CHECK(v.mpg_instant_x10 == 185 && v.mpg_average_x10 == 172 && v.has_fuel_economy);

  // Test data: the same frames 8 higher, and neither decoder takes the other's.
  ElcCanFrame tf[ELC_CAN_SENSOR_FRAMES];
  elc_can_encode_sensor(s, tf, ELC_CAN_SENSOR_TEST_OFFSET);
  CHECK(tf[0].id == 0x108 && tf[4].id == 0x10C);
  ElcCanSensorDecoder td(ELC_CAN_SENSOR_TEST_OFFSET), rd;
  for (size_t i = 0; i < ELC_CAN_SENSOR_FRAMES; i++) CHECK(!rd.feed(tf[i]) && !td.feed(f[i]) && td.feed(tf[i]));
  CHECK(td.complete() && td.value().engine_rpm == 2400 && td.value().pot_adc == 512);

  // Unknown odometer survives the trip.
  s.odometer_tenths_mile = 0xFFFFFFFFu;
  elc_can_encode_sensor(s, f);
  CHECK(d.feed(f[3]) && d.value().odometer_tenths_mile == 0xFFFFFFFFu);

  // Short or foreign frames are rejected.
  ElcCanFrame shortf = f[0];
  shortf.len = 4;
  ElcCanSensorDecoder d2;
  CHECK(!d2.feed(shortf));
  ElcCanFrame other;
  other.id = 0x210;
  other.len = 8;
  CHECK(!d2.feed(other));
}

static void test_cluster_and_heartbeat() {
  std::printf("cluster state and heartbeat\n");
  ElcCanFrame f;
  ElcCanClusterState st;
  st.theme = 2;
  st.center_subview = 3;
  st.interface_screen = ELC_CAN_SCREEN_LEFT;
  st.media_screen = ELC_CAN_SCREEN_RIGHT;
  st.brightness = 60;
  st.flags = ELC_CAN_CLUSTER_MEDIA_SHOWN;
  elc_can_encode_cluster_state(st, f);
  CHECK(f.id == ELC_CAN_ID_CLUSTER_STATE && f.len == 6);
  ElcCanClusterState c;
  CHECK(elc_can_decode_cluster_state(f, c) && c.theme == 2 && c.center_subview == 3);
  CHECK(c.interface_screen == ELC_CAN_SCREEN_LEFT && c.media_screen == ELC_CAN_SCREEN_RIGHT);
  CHECK(c.brightness == 60 && c.flags == ELC_CAN_CLUSTER_MEDIA_SHOWN);
  // Rig for red: Hunter only; auto follows the dash lights.
  const uint8_t lights = ELC_CAN_CLUSTER_LIGHTS_ON;
  CHECK(elc_can_red_mode(0x0F) == ELC_CAN_RED_AUTO && elc_can_red_mode(0x30) == ELC_CAN_RED_AUTO);
  CHECK(elc_can_with_red_mode(0x3F, ELC_CAN_RED_OFF) == 0x2F && elc_can_red_mode(0x2F) == ELC_CAN_RED_OFF);
  CHECK(!elc_can_rigged_for_red(5, 0) && elc_can_rigged_for_red(5, lights));
  CHECK(elc_can_rigged_for_red(5, elc_can_with_red_mode(0, ELC_CAN_RED_ON)));
  CHECK(!elc_can_rigged_for_red(5, elc_can_with_red_mode(lights, ELC_CAN_RED_OFF)));
  CHECK(!elc_can_rigged_for_red(3, elc_can_with_red_mode(lights, ELC_CAN_RED_ON)));
  // A center from before these settings: 2 bytes, defaults for the rest.
  f.len = 2;
  CHECK(elc_can_decode_cluster_state(f, c) && c.theme == 2 && c.interface_screen == ELC_CAN_SCREEN_CENTER);
  CHECK(c.media_screen == ELC_CAN_SCREEN_CENTER && c.brightness == 100 && (c.flags & ELC_CAN_CLUSTER_DIM_WITH_LIGHTS));
  // Out-of-range screens fall back to the center.
  f.len = 6;
  f.data[2] = 7;
  CHECK(elc_can_decode_cluster_state(f, c) && c.interface_screen == ELC_CAN_SCREEN_CENTER);
  f.len = 1;
  CHECK(!elc_can_decode_cluster_state(f, c));

  ElcCanSettingRequest rq{ELC_CAN_SET_MEDIA_SCREEN, ELC_CAN_SCREEN_LEFT, ELC_CAN_NODE_TSPS};
  elc_can_encode_setting_request(rq, f);
  ElcCanSettingRequest rr;
  CHECK(f.id == ELC_CAN_ID_SETTING_REQUEST && elc_can_decode_setting_request(f, rr));
  CHECK(rr.setting == ELC_CAN_SET_MEDIA_SCREEN && rr.value == ELC_CAN_SCREEN_LEFT && rr.from_node == ELC_CAN_NODE_TSPS);

  ElcCanScreenColor sc{ELC_CAN_SCREEN_CENTER, ELC_CAN_COLOR_SET | ELC_CAN_COLOR_PICTURE, 255, 245, 230}, sd;
  elc_can_encode_screen_color(sc, f);
  CHECK(f.id == 0x21A && elc_can_decode_screen_color(f, sd) && sd.screen == sc.screen && sd.flags == sc.flags);
  CHECK(sd.r == 255 && sd.g == 245 && sd.b == 230);
  f.len = 4;
  CHECK(!elc_can_decode_screen_color(f, sd));
  ElcCanScreenColorState ss{ELC_CAN_SCREEN_RIGHT, 255, 245, 230, ELC_CAN_COLOR_SAVE, 60, 1234}, sr;
  elc_can_encode_screen_color_state(ss, f);
  CHECK(f.id == 0x21D && elc_can_decode_screen_color_state(f, sr) && sr.screen == ELC_CAN_SCREEN_RIGHT);
  CHECK(sr.b == 230 && sr.flags == ELC_CAN_COLOR_SAVE && sr.fps == 60 && sr.copy_10us == 1234);
  CHECK(!elc_can_decode_screen_color(f, sd));

  ElcCanCenterStatus cs;
  cs.flags = ELC_CAN_STATUS_GPS_FIX | ELC_CAN_STATUS_AUDIO;
  elc_can_encode_center_status(cs, f);
  CHECK(f.id == ELC_CAN_ID_CENTER_STATUS && f.len == 3 && f.data[1] == 0 && f.data[2] == 0);  // reserved bytes
  ElcCanCenterStatus cr;
  CHECK(elc_can_decode_center_status(f, cr) && cr.flags == cs.flags);

  ElcCanGameInput gi;
  gi.flags = ELC_GAME_FORWARD;
  gi.remote = 5;
  gi.left_steps = -3;
  gi.right_steps = 2;
  gi.events = ELC_GAME_EV_RIGHT_CLICK | ELC_GAME_EV_RING_R;
  gi.seq = 200;
  elc_can_encode_game_input(gi, f);
  CHECK(f.id == 0x4C0 && f.len == 6);
  ElcCanGameInput go;
  CHECK(elc_can_decode_game_input(f, go));
  CHECK(go.flags == ELC_GAME_FORWARD && go.remote == 5 && go.left_steps == -3 && go.right_steps == 2);
  CHECK(go.events == (ELC_GAME_EV_RIGHT_CLICK | ELC_GAME_EV_RING_R) && go.seq == 200);
  f.len = 5;
  CHECK(!elc_can_decode_game_input(f, go));  // short frame

  ElcCanFrame tf[ELC_CAN_TEXT_CHUNKS];
  elc_can_encode_text(ELC_CAN_ID_MENU_TEXT_MAIN, 4, "Theme Modern", tf);
  ElcCanTextDecoder td(ELC_CAN_ID_MENU_TEXT_MAIN);
  bool done = false;
  for (size_t i = 0; i < ELC_CAN_TEXT_CHUNKS; i++) done = td.feed(tf[i]);
  CHECK(done && std::strcmp(td.text(), "Theme Modern") == 0 && td.serial() == 4);
  ElcCanTextDecoder other(0x401);
  CHECK(!other.feed(tf[0]));

  ElcCanHeartbeat h;
  h.node = ELC_CAN_NODE_SLOT0 + 2;
  h.type = ElcCanNodeType::AudioBridge;
  h.fw_version = 0x0102;
  h.uptime_s = 123456;
  h.flags = 0x80;
  elc_can_encode_heartbeat(h, f);
  CHECK(f.id == 0x712 && f.len == 8);
  ElcCanHeartbeat r;
  CHECK(elc_can_decode_heartbeat(f, r));
  CHECK(r.node == 0x12 && r.type == ElcCanNodeType::AudioBridge && r.fw_version == 0x0102);
  CHECK(r.uptime_s == 123456 && r.flags == 0x80);
  f.id = 0x6FF;
  CHECK(!elc_can_decode_heartbeat(f, r));
}

static void test_slot_ranges() {
  std::printf("slot ranges\n");
  CHECK(elc_can_slot_id(0, 0) == 0x400 && elc_can_slot_id(1, 1) == 0x441 && elc_can_slot_id(2, 0x3F) == 0x4BF);
  CHECK(elc_can_slot_of(0x3FF) == -1 && elc_can_slot_of(0x400) == 0 && elc_can_slot_of(0x47F) == 1);
  CHECK(elc_can_slot_of(0x4BF) == 2 && elc_can_slot_of(0x4C0) == -1 && elc_can_slot_of(0x4FF) == -1);  // console
  CHECK(elc_can_slot_of(0x500) == 4 && elc_can_slot_of(0x67F) == 9 && elc_can_slot_of(0x6FF) == 11);
  CHECK(elc_can_slot_of(0x700) == -1);

  // rev 2 card slots: node 0x14 + slot - 1, from the slot ID pin's voltage
  CHECK(elc_can_node_for_card_slot(1) == 0x14 && elc_can_node_for_card_slot(6) == 0x19);
  CHECK(elc_can_node_for_card_slot(0) == 0 && elc_can_node_for_card_slot(7) == 0);
  const uint16_t nominal[6] = {300, 819, 1336, 1800, 2269, 2717};
  for (uint8_t i = 0; i < 6; i++) {
    CHECK(elc_can_card_slot_from_mv(nominal[i]) == i + 1);
    CHECK(elc_can_card_slot_from_mv((uint16_t)(nominal[i] - 150)) == i + 1);  // ADC error / resistor tolerance
    CHECK(elc_can_card_slot_from_mv((uint16_t)(nominal[i] + 150)) == i + 1);
  }
  CHECK(elc_can_card_slot_from_mv(0) == 1 && elc_can_card_slot_from_mv(3100) == 0 && elc_can_card_slot_from_mv(3300) == 0);
}

static void test_bridge_seen() {
  std::printf("bridge seen\n");
  ElcCanBridgeSeen b;
  ElcCanFrame f, hbf;
  ElcCanAudioTransport t;
  elc_can_encode_audio_transport(4, t, f);  // a bridge in slot 1: node 0x14, range 4
  CHECK(f.id == 0x500);
  CHECK(b.reject(f, 100) && !b.ok(4, 100));
  ElcCanHeartbeat h;
  h.node = 0x14;
  h.type = ElcCanNodeType::AudioBridge;
  elc_can_encode_heartbeat(h, hbf);
  CHECK(b.feed(hbf, 1000) && b.ok(4, 1000) && !b.reject(f, 1500));
  CHECK(!b.ok(4, 1000 + ElcCanBridgeSeen::kMaxAgeMs + 1));  // went quiet
  h.node = 0x15;                                             // another card, not a bridge: its range stays closed
  h.type = ElcCanNodeType::Unknown;
  elc_can_encode_heartbeat(h, hbf);
  b.feed(hbf, 2000);
  elc_can_encode_audio_transport(5, t, f);
  CHECK(b.reject(f, 2000));
  h.node = ELC_CAN_NODE_CONSOLE;                            // the console's range is never a bridge
  h.type = ElcCanNodeType::AudioBridge;
  elc_can_encode_heartbeat(h, hbf);
  b.feed(hbf, 2000);
  CHECK(!b.ok(3, 2000));
  ElcCanFrame other;
  other.id = 0x213;
  CHECK(!b.feed(other, 2000) && !b.reject(other, 2000));    // not an accessory range: never rejected
}

static void test_audio() {
  std::printf("audio transport and text\n");
  ElcCanAudioTransport t;
  t.elapsed_s = 95;
  t.duration_s = 241;
  t.volume = 11;
  t.text_serial = 0x1F;  // only the low 4 bits travel
  t.connected = true;
  ElcCanFrame f;
  elc_can_encode_audio_transport(1, t, f);
  CHECK(f.id == 0x440);
  uint8_t slot = 9;
  ElcCanAudioTransport r;
  CHECK(elc_can_decode_audio_transport(f, &slot, r));
  CHECK(slot == 1 && r.elapsed_s == 95 && r.duration_s == 241 && r.volume == 11 && r.text_serial == 0x0F && r.connected);
  CHECK(f.len == 8 && r.art_id == 0);
  t.art_id = 42;
  elc_can_encode_audio_transport(1, t, f);
  CHECK(elc_can_decode_audio_transport(f, &slot, r) && r.art_id == 42);
  f.len = 7;  // a bridge from before album art over CAN
  CHECK(elc_can_decode_audio_transport(f, &slot, r) && r.art_id == 0);
  ElcCanAudioLevels lv, lr;
  lv.band[0] = 3;
  lv.band[1] = 10;
  lv.band[2] = 12;  // out of range: read as 10
  lv.call = true;
  ElcCanFrame lf;
  elc_can_encode_audio_levels(4, lv, lf);
  CHECK(lf.id == 0x507 && lf.len == 4 && elc_can_decode_audio_levels(lf, &slot, lr));
  CHECK(slot == 4 && lr.band[0] == 3 && lr.band[1] == 10 && lr.band[2] == 10 && lr.call);
  CHECK(!elc_can_decode_audio_levels(f, &slot, lr) && !elc_can_decode_audio_transport(lf, &slot, r));
  slot = 1;
  ElcCanFrame textf[ELC_CAN_AUDIO_TEXT_CHUNKS];
  elc_can_encode_audio_text(1, 3, "x", textf);
  CHECK(!elc_can_decode_audio_transport(textf[0], &slot, r));

  const char *song = "The Beach Boys - Little Deuce Coupe (Mono)";  // longer than 32: cut
  elc_can_encode_audio_text(2, 5, song, textf);
  ElcCanAudioTextDecoder d;
  CHECK(!d.valid());
  // Out of order is fine; completes on the last missing chunk.
  CHECK(!d.feed(textf[4]));
  CHECK(!d.feed(textf[0]));
  CHECK(!d.feed(textf[2]));
  CHECK(!d.feed(textf[1]));
  CHECK(d.feed(textf[3]));
  CHECK(d.valid() && d.serial() == 5);
  CHECK(std::strlen(d.text()) == ELC_CAN_AUDIO_TEXT_MAX);
  CHECK(std::strncmp(d.text(), song, ELC_CAN_AUDIO_TEXT_MAX) == 0);

  // A new serial replaces the text; stale chunks from the old one are dropped.
  ElcCanFrame next[ELC_CAN_AUDIO_TEXT_CHUNKS];
  elc_can_encode_audio_text(2, 6, "Dick Dale - Misirlou", next);
  CHECK(!d.feed(next[0]));
  CHECK(!d.feed(textf[1]));  // old serial restarts collection for serial 5 ...
  for (size_t i = 0; i < ELC_CAN_AUDIO_TEXT_CHUNKS; i++) d.feed(next[i]);  // ... then 6 arrives whole
  CHECK(std::strcmp(d.text(), "Dick Dale - Misirlou") == 0 && d.serial() == 6);

  // Empty text (phone disconnected) is a valid, empty result.
  elc_can_encode_audio_text(0, 7, "", next);
  for (size_t i = 0; i < ELC_CAN_AUDIO_TEXT_CHUNKS; i++) d.feed(next[i]);
  CHECK(d.text()[0] == '\0' && d.serial() == 7);
}

static void test_album_art() {
  std::printf("album art request, info and reassembly\n");
  ElcCanFrame f;
  elc_can_encode_art_request(ElcCanArtRequest{0, 7, 300, ELC_CAN_ART_JPEG_SMALL}, f);
  CHECK(f.id == ELC_CAN_ID_AUDIO_ART_REQUEST && f.len == 5);
  ElcCanArtRequest q;
  CHECK(elc_can_decode_art_request(f, q) && q.slot == 0 && q.art_id == 7 && q.first_chunk == 300);
  CHECK(q.variant == ELC_CAN_ART_JPEG_SMALL);
  f.len = 4;  // a requester from before variants: original
  CHECK(elc_can_decode_art_request(f, q) && q.variant == ELC_CAN_ART_ORIGINAL);

  // A 1003-byte "JPEG": 201 chunks, the last one 3 bytes.
  static uint8_t img[1003];
  for (size_t i = 0; i < sizeof(img); i++) img[i] = (uint8_t)(i * 7 + 3);
  const uint16_t n = elc_can_art_chunks(sizeof(img));
  CHECK(n == 201);
  static uint8_t buf[2048];
  ElcCanArtReceiver r;
  r.start(0, 7, ELC_CAN_ART_ORIGINAL, buf, sizeof(buf));
  CHECK(!r.sized() && !r.complete());

  // Data before the size is known is ours but not stored.
  ElcCanFrame d;
  elc_can_encode_art_data(0, 7, ELC_CAN_ART_ORIGINAL, 0, img, sizeof(img), d);
  CHECK(d.id == 0x403 && d.len == 8);
  CHECK(r.feed(d) && r.chunks_have() == 0);

  ElcCanFrame info;
  elc_can_encode_art_info(0, 7, ELC_CAN_ART_ORIGINAL, sizeof(img), info);
  CHECK(info.id == 0x402);
  CHECK(r.feed(info) && r.sized() && r.size() == sizeof(img));

  // Every other chunk, then the rest: first_missing walks the gaps.
  for (uint16_t i = 0; i < n; i += 2) {
    elc_can_encode_art_data(0, 7, ELC_CAN_ART_ORIGINAL, i, img, sizeof(img), d);
    CHECK(r.feed(d));
  }
  CHECK(!r.complete() && r.first_missing() == 1);
  elc_can_encode_art_data(0, 7, ELC_CAN_ART_ORIGINAL, 200, img, sizeof(img), d);
  CHECK(d.len == 3 + 3);
  // Foreign frames: another art id, another slot, the text message.
  ElcCanFrame other;
  elc_can_encode_art_data(0, 8, ELC_CAN_ART_ORIGINAL, 1, img, sizeof(img), other);
  CHECK(!r.feed(other));
  elc_can_encode_art_data(1, 7, ELC_CAN_ART_ORIGINAL, 1, img, sizeof(img), other);
  CHECK(!r.feed(other));
  for (uint16_t i = 1; i < n; i += 2) {
    elc_can_encode_art_data(0, 7, ELC_CAN_ART_ORIGINAL, i, img, sizeof(img), d);
    r.feed(d);
    r.feed(d);  // duplicates are harmless
  }
  CHECK(r.complete() && r.first_missing() == n && r.chunks_have() == n);
  CHECK(std::memcmp(buf, img, sizeof(img)) == 0);

  // An image bigger than the buffer is refused once, not written.
  ElcCanArtReceiver small;
  static uint8_t tiny[100];
  small.start(0, 7, ELC_CAN_ART_ORIGINAL, tiny, sizeof(tiny));
  CHECK(small.feed(info) && small.refused() && !small.sized());
  elc_can_encode_art_data(0, 7, ELC_CAN_ART_ORIGINAL, 0, img, sizeof(img), d);
  CHECK(!small.feed(d));

  // Two variants stream at once (center: 128 JPEG, console: 48 grey); each receiver takes only its own.
  static uint8_t gray[ELC_CAN_ART_GRAY48_BYTES], small_jpg[400];
  for (size_t i = 0; i < sizeof(gray); i++) gray[i] = (uint8_t)(i * 13);
  for (size_t i = 0; i < sizeof(small_jpg); i++) small_jpg[i] = (uint8_t)(i * 5 + 1);
  static uint8_t gbuf[ELC_CAN_ART_GRAY48_BYTES], jbuf[1024];
  ElcCanArtReceiver rg, rj;
  rg.start(0, 9, ELC_CAN_ART_GRAY48, gbuf, sizeof(gbuf));
  rj.start(0, 9, ELC_CAN_ART_JPEG_SMALL, jbuf, sizeof(jbuf));
  ElcCanFrame ig, ij;
  elc_can_encode_art_info(0, 9, ELC_CAN_ART_GRAY48, sizeof(gray), ig);
  elc_can_encode_art_info(0, 9, ELC_CAN_ART_JPEG_SMALL, sizeof(small_jpg), ij);
  CHECK(rg.feed(ig) && !rj.feed(ig) && rj.feed(ij) && !rg.feed(ij));
  const uint16_t ng = elc_can_art_chunks(sizeof(gray)), nj = elc_can_art_chunks(sizeof(small_jpg));
  for (uint16_t i = 0; i < (ng > nj ? ng : nj); i++) {
    ElcCanFrame a, b;
    if (i < ng) {
      elc_can_encode_art_data(0, 9, ELC_CAN_ART_GRAY48, i, gray, sizeof(gray), a);
      CHECK(!rj.feed(a));
      rg.feed(a);
    }
    if (i < nj) {
      elc_can_encode_art_data(0, 9, ELC_CAN_ART_JPEG_SMALL, i, small_jpg, sizeof(small_jpg), b);
      CHECK(!rg.feed(b));
      rj.feed(b);
    }
  }
  CHECK(rg.complete() && std::memcmp(gbuf, gray, sizeof(gray)) == 0);
  CHECK(rj.complete() && std::memcmp(jbuf, small_jpg, sizeof(small_jpg)) == 0);

  // "No such variant": size 0 is refused at once.
  ElcCanArtReceiver none;
  none.start(0, 9, ELC_CAN_ART_JPEG_SMALL, jbuf, sizeof(jbuf));
  elc_can_encode_art_info(0, 9, ELC_CAN_ART_JPEG_SMALL, 0, ij);
  CHECK(none.feed(ij) && none.refused());
}

static void test_inert_driver() {
  std::printf("driver without TWAI stays inert\n");
  ElcCan can;
  CHECK(!can.begin(34, 36, ELC_CAN_NODE_CENTER, ElcCanNodeType::Display));
  CHECK(!can.running());
  ElcCanFrame f;
  CHECK(!can.send(f));
  CHECK(can.txFree() == 0);
  can.poll();
  char line[160];
  can.describe(line, sizeof(line));
  CHECK(std::strstr(line, "can: off node 0x01") == line);
  CHECK(!can.nodeAlive(ELC_CAN_NODE_SPEEDO));
}

static void test_phone() {
  std::printf("phone status, text, pairing and commands\n");
  ElcCanPhoneStatus s;
  s.flags = ELC_CAN_PHONE_CONNECTED | ELC_CAN_PHONE_HFP | ELC_CAN_PHONE_CALL_AUDIO;
  s.call = ELC_CAN_CALL_ACTIVE;
  s.call_s = 3725;
  s.signal = 4;
  s.battery = 2;
  s.caller_serial = 9;
  s.list_serial = 14;
  s.paired = 3;
  s.connected_index = 1;
  s.call_volume = 11;
  ElcCanFrame f;
  elc_can_encode_phone_status(1, s, f);
  CHECK(f.id == 0x444 && f.len == 8);
  ElcCanPhoneStatus d;
  uint8_t slot = 0xFF;
  CHECK(elc_can_decode_phone_status(f, &slot, d) && slot == 1);
  CHECK(d.flags == s.flags && d.call == s.call && d.call_s == 3725 && d.signal == 4 && d.battery == 2);
  CHECK(d.caller_serial == 9 && d.list_serial == 14 && d.paired == 3 && d.connected_index == 1 && d.call_volume == 11);
  ElcCanAudioTransport t;
  CHECK(!elc_can_decode_audio_transport(f, nullptr, t));  // other messages of the slot are not transport

  // Texts of different kinds share one ID; each decoder takes its own kind.
  ElcCanFrame caller[ELC_CAN_PHONE_TEXT_CHUNKS], name[ELC_CAN_PHONE_TEXT_CHUNKS];
  elc_can_encode_phone_text(0, ELC_CAN_PHONE_TEXT_CALLER, 3, "+1 (555) 010-4477", caller);
  elc_can_encode_phone_text(0, ELC_CAN_PHONE_TEXT_PAIRED + 2, 14, "A phone name that is longer than 32 bytes", name);
  ElcCanPhoneTextDecoder dc(ELC_CAN_PHONE_TEXT_CALLER), dn(ELC_CAN_PHONE_TEXT_PAIRED + 2);
  bool done_c = false, done_n = false;
  for (size_t i = 0; i < ELC_CAN_PHONE_TEXT_CHUNKS; i++) {
    CHECK(caller[i].id == 0x405 && name[i].id == 0x405);
    CHECK(!dn.feed(caller[i]));
    CHECK(!dc.feed(name[i]));
    done_c = dc.feed(caller[i]);
    done_n = dn.feed(name[i]);
  }
  CHECK(done_c && std::strcmp(dc.text(), "+1 (555) 010-4477") == 0 && dc.serial() == 3);
  CHECK(done_n && std::strlen(dn.text()) == ELC_CAN_PHONE_TEXT_MAX && dn.serial() == 14);
  // A new serial restarts collection: half of the new text never mixes into the old.
  elc_can_encode_phone_text(0, ELC_CAN_PHONE_TEXT_CALLER, 4, "Mom", caller);
  CHECK(!dc.feed(caller[0]) && std::strcmp(dc.text(), "+1 (555) 010-4477") == 0);
  for (size_t i = 1; i < ELC_CAN_PHONE_TEXT_CHUNKS; i++) dc.feed(caller[i]);
  CHECK(std::strcmp(dc.text(), "Mom") == 0 && dc.serial() == 4);

  uint32_t key = 0;
  uint8_t left = 0;
  elc_can_encode_phone_pairing(0, 123456, 97, f);
  CHECK(f.id == 0x406 && elc_can_decode_phone_pairing(f, &slot, &key, &left) && slot == 0 && key == 123456 && left == 97);

  ElcCanPhoneCommandMsg c{0, ELC_CAN_PHONE_CMD_FORGET, 2, ELC_CAN_NODE_CONSOLE, 14}, e;
  elc_can_encode_phone_command(c, f);
  CHECK(f.id == ELC_CAN_ID_PHONE_COMMAND && f.len == 5);
  CHECK(elc_can_decode_phone_command(f, e) && e.command == ELC_CAN_PHONE_CMD_FORGET && e.arg == 2 &&
        e.from_node == ELC_CAN_NODE_CONSOLE && e.list_serial == 14);
  ElcCanArtRequest q;
  CHECK(!elc_can_decode_art_request(f, q));
}

static void test_console_menu_and_time() {
  std::printf("menu input / state and time\n");
  ElcCanFrame f;
  ElcCanMenuInput mi{ELC_CAN_MENU_ROTATE, -3, ELC_CAN_NODE_CONSOLE}, mo;
  elc_can_encode_menu_input(mi, f);
  CHECK(f.id == ELC_CAN_ID_MENU_INPUT && elc_can_decode_menu_input(f, mo) && mo.event == ELC_CAN_MENU_ROTATE && mo.value == -3 &&
        mo.from_node == ELC_CAN_NODE_CONSOLE);
  ElcCanMenuState ms, md;
  ms.open = true;
  ms.screen = ELC_CAN_SCREEN_RIGHT;
  ms.page = ELC_CAN_PAGE_PHONE;
  ms.opened_by = ELC_CAN_MENU_BY_CONSOLE;
  ms.text_serial = 7;
  elc_can_encode_menu_state(ms, f);
  CHECK(elc_can_decode_menu_state(f, md) && md.open && md.screen == ELC_CAN_SCREEN_RIGHT && md.page == ELC_CAN_PAGE_PHONE &&
        md.opened_by == ELC_CAN_MENU_BY_CONSOLE && md.text_serial == 7);
  ElcCanTime t, u;
  t.utc = 1790712987u;
  t.offset_min = -300;
  t.flags = ELC_CAN_TIME_VALID | ELC_CAN_TIME_GPS;
  elc_can_encode_time(t, f);
  CHECK(f.id == ELC_CAN_ID_TIME && f.data[7] == 0);  // the zone: not said
  t.zone = elc_time_zone_find("EST5EDT,M3.2.0,M11.1.0");
  elc_can_encode_time(t, f);
  CHECK(elc_can_decode_time(f, u) && u.zone == 1);
  CHECK(elc_time_zone_find("UTC4") == 0 && elc_time_zone_find("GMT0") == ELC_TIME_ZONE_COUNT);
  char z[16];
  elc_time_zone_text(1, -300, z, sizeof(z));
  CHECK(!strcmp(z, "Eastern"));
  elc_time_zone_text(0, -240, z, sizeof(z));
  CHECK(!strcmp(z, "UTC-4"));
  elc_time_zone_text(0, 330, z, sizeof(z));
  CHECK(!strcmp(z, "UTC+5:30"));
  // the rules themselves, as libc reads them: the offset at noon UTC on 15 January and 15 July 2026
  static const int kWinter[] = {-300, -360, -420, -420, -480, -540, -600, -240, 0};
  static const int kSummer[] = {-240, -300, -360, -420, -420, -480, -600, -180, 0};
  for (int i = 0; i < ELC_TIME_ZONE_COUNT; i++) {
    setenv("TZ", ELC_TIME_ZONES[i].posix, 1);
    tzset();
    const time_t jan = 1768478400, jul = 1784116800;
    struct tm a, b;
    localtime_r(&jan, &a);
    localtime_r(&jul, &b);
    CHECK(a.tm_gmtoff / 60 == kWinter[i] && b.tm_gmtoff / 60 == kSummer[i]);
  }
  unsetenv("TZ");
  CHECK(elc_can_decode_time(f, u) && u.utc == t.utc && u.offset_min == -300 && u.flags == t.flags);
}

/** The GPS card's frames, as firmware/gps_card_pic/src/gps_out.c packs them (docs/hardware/gps_card.md). */
static void test_gps_card() {
  std::printf("GPS card: time, position, fix\n");
  auto mk = [](uint16_t id, std::initializer_list<uint8_t> b) {
    ElcCanFrame f;
    f.id = id;
    f.len = (uint8_t)b.size();
    std::copy(b.begin(), b.end(), f.data);
    return f;
  };
  ElcCanGpsTime t;
  const uint32_t utc = 1797033600u;
  ElcCanFrame f = mk(0x225, {(uint8_t)utc, (uint8_t)(utc >> 8), (uint8_t)(utc >> 16), (uint8_t)(utc >> 24), 0x84, 0x03, 1, 7});
  CHECK(elc_can_decode_gps_time(f, t) && t.valid && t.utc == utc && t.ms == 900);
  f.data[6] = 2;  // leap seconds known, time not valid
  CHECK(elc_can_decode_gps_time(f, t) && !t.valid);
  f.len = 7;
  CHECK(!elc_can_decode_gps_time(f, t));
  double lat = 0, lon = 0;
  f = mk(0x222, {0x80, 0x50, 0x41, 0x18, 0x80, 0xAF, 0xBE, 0xE7});  // 40.6933632, -40.6933632
  CHECK(elc_can_decode_gps_position(f, &lat, &lon) && lat > 40.69 && lat < 40.70 && lon < -40.69 && lon > -40.70);
  uint8_t fix = 0;
  f = mk(0x223, {0, 0, 0, 0, 0, 0, 3, 9});
  CHECK(elc_can_decode_gps_fix(f, &fix) && fix == 3);
  ElcCanGpsMotion m;
  f = mk(0x223, {0xC4, 0x09, 0xE0, 0x79, 0xFB, 0xFF, 3, 9});  // 25 m/s, 312 degrees, 5 m below sea level
  CHECK(elc_can_decode_gps_motion(f, m) && m.speed_mps > 24.99f && m.speed_mps < 25.01f);
  CHECK(m.heading_deg > 311.99f && m.heading_deg < 312.01f && m.altitude_m == -5 && m.fix_type == 3 && m.satellites == 9);
  f.len = 7;
  CHECK(!elc_can_decode_gps_motion(f, m));
  f = mk(0x223, {0, 0, 0, 0, 0, 0, 3, 9});
  CHECK(!elc_can_decode_gps_time(f, t) && !elc_can_decode_gps_position(f, &lat, &lon));
}

/** Feeds a byte string; collects the text and the records' payloads. */
static int usb_feed(ElcUsbParser &p, const uint8_t *b, size_t n, std::string *text, uint8_t rec[][32], size_t *rec_n) {
  int records = 0;
  for (size_t i = 0; i < n; i++) {
    uint8_t t;
    const ElcUsbParser::Event e = p.feed(b[i], &t);
    if (e == ElcUsbParser::Text && text) text->push_back((char)t);
    if (e == ElcUsbParser::Record) {
      if (rec) {
        std::memcpy(rec[records], p.payload(), p.payload_len());
        rec_n[records] = p.payload_len();
      }
      records++;
    }
  }
  return records;
}

static void test_usb_link() {
  CHECK(elc_usb_crc16((const uint8_t *)"123456789", 9) == 0x29B1);  // CCITT-FALSE check value
  // a frame with zeros in it, between console text
  ElcCanFrame f, g;
  f.id = 0x215;
  f.len = 5;
  const uint8_t d[5] = {0, 7, 0, 0, 0xFF};
  std::memcpy(f.data, d, 5);
  uint8_t w[ELC_USB_MAX_WIRE];
  const size_t n = elc_usb_encode_frame(f, w, sizeof(w));
  CHECK(n > 0 && w[0] == 0 && w[n - 1] == 0);
  for (size_t i = 1; i + 1 < n; i++) CHECK(w[i] != 0);
  std::vector<uint8_t> s;
  for (const char *c = "help\n"; *c; c++) s.push_back((uint8_t)*c);
  s.insert(s.end(), w, w + n);
  for (const char *c = "ok\n"; *c; c++) s.push_back((uint8_t)*c);
  ElcUsbParser p;
  std::string text;
  uint8_t rec[4][32];
  size_t rec_n[4];
  CHECK(usb_feed(p, s.data(), s.size(), &text, rec, rec_n) == 1);
  CHECK(text == "help\nok\n");
  CHECK(elc_usb_decode_frame(rec[0], rec_n[0], g) && g.id == 0x215 && g.len == 5 && std::memcmp(g.data, d, 5) == 0);
  // a full 8-byte frame
  f.len = 8;
  for (int i = 0; i < 8; i++) f.data[i] = (uint8_t)(i * 37);
  const size_t n8 = elc_usb_encode_frame(f, w, sizeof(w));
  CHECK(n8 > 0 && usb_feed(p, w, n8, nullptr, rec, rec_n) == 1 && elc_usb_decode_frame(rec[0], rec_n[0], g) &&
        g.len == 8 && std::memcmp(g.data, f.data, 8) == 0);

  // keepalive and status
  ElcUsbKeepalive k, k2;
  k.mode = ElcUsbMode::Gateway;
  k.baud = 2000000;
  size_t m = elc_usb_encode_keepalive(k, w, sizeof(w));
  CHECK(usb_feed(p, w, m, nullptr, rec, rec_n) == 1 && elc_usb_decode_keepalive(rec[0], rec_n[0], k2) &&
        k2.mode == ElcUsbMode::Gateway && k2.baud == 2000000);
  CHECK(!elc_usb_decode_frame(rec[0], rec_n[0], g));
  ElcUsbStatus st, st2;
  st.node = ELC_CAN_NODE_CONSOLE;
  st.type = ElcCanNodeType::Console;
  st.baud = 0;
  st.can = true;
  st.fw = 3;
  m = elc_usb_encode_status(st, w, sizeof(w));
  CHECK(usb_feed(p, w, m, nullptr, rec, rec_n) == 1 && elc_usb_decode_status(rec[0], rec_n[0], st2) &&
        st2.node == ELC_CAN_NODE_CONSOLE && st2.type == ElcCanNodeType::Console && st2.can && st2.fw == 3);

  // a corrupted record is dropped, and the stream picks up at the next one
  m = elc_usb_encode_frame(f, w, sizeof(w));
  std::vector<uint8_t> bad(w, w + m);
  bad[3] ^= 0x40;
  bad.insert(bad.end(), w, w + m);
  const uint32_t bad_before = p.bad();
  CHECK(usb_feed(p, bad.data(), bad.size(), nullptr, rec, rec_n) == 1 && p.bad() == bad_before + 1);
  // a record cut off mid-way (a reset, a baud change): the next one still decodes
  std::vector<uint8_t> cut(w, w + m / 2);
  cut.insert(cut.end(), w, w + m);
  CHECK(usb_feed(p, cut.data(), cut.size(), nullptr, rec, rec_n) == 1);
  // a long run of 0x00 between records is harmless
  const uint8_t zeros[5] = {0, 0, 0, 0, 0};
  CHECK(usb_feed(p, zeros, 5, nullptr, nullptr, nullptr) == 0 && usb_feed(p, w, m, nullptr, rec, rec_n) == 1);
}

int main() {
  test_usb_link();
  test_console_menu_and_time();
  test_gps_card();
  test_sensor_round_trip();
  test_cluster_and_heartbeat();
  test_slot_ranges();
  test_bridge_seen();
  test_audio();
  test_album_art();
  test_phone();
  test_inert_driver();
  if (g_failures) {
    std::printf("%d failure(s)\n", g_failures);
    return 1;
  }
  std::printf("all passed\n");
  return 0;
}
