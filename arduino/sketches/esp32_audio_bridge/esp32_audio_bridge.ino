/*
 * esp32_audio_bridge.ino — in-dash Bluetooth media hub (ESP32 classic BT only)
 *
 * - The audio sink (sink.*, audio_engine.*): one 48 kHz output that plays the source the console picks (Bluetooth,
 *   the radio card's audio on the I2S rail's RET, or nothing) through the 10-band equaliser and the master
 *   volume, with fader and balance across the front and rear DACs; AUDIO_CMD STATUS / SOURCE / VOLUME / MEDIA and
 *   NET RAIL on CAN, and the card's page (chime volume, fader, balance, the Equalizer).
 * - A2DP sink: phone / portable player streams stereo audio, resampled into the output (BCK/WS/DOUT per I2S_PIN_*).
 * - AVRCP 1.x: title, artist, album, track #, genre, duration (typical car-infotainment metadata).
 * - HFP hands-free: calls through the same DACs, microphone from the carrier's ADC (audio_engine.*); pairing with
 *   numeric comparison and the paired-phone list (phone.*). The console drives it over CAN (0x215); the serial
 *   console has the same commands for the bench (`help`).
 * - Alert chimes (chimes.*): AUDIO_CMD PLAY / STOP of the built-in sounds 2-4 (soft, caution, warning), mixed over the
 *   music or the call, or played alone; DONE when one ends. The bench plays them with `chime`.
 *
 * HARDWARE: Bluetooth Classic (A2DP) exists on the original ESP32 only — not ESP32-S3 / C3 / S2.
 * Use a module such as ESP32-WROOM-32 and set FQBN to esp32:esp32:esp32 when building.
 *
 * CAN accessory (an audio carrier on a DigiDash accessory port, docs/hardware/accessory_ports.md; or slot 0 on
 * the first board revision): when built with the elc_can library (PlatformIO, firmware/esp32_classic_bt_audio),
 * the bridge joins the CAN bus through the carrier's MCP2562 (TX = GPIO32, RX = GPIO33). Its node number: on the
 * rev 2 audio card (ELC_CAN_CARD_SLOT_PIN set) from the slot it sits in, 0x14 + slot - 1, read from the slot ID pin;
 * on a rev 1 carrier from the GPIO13 / GPIO23 straps (grounded = 1; both open = node 0x10). It sends a heartbeat and
 * the now-playing text + transport in its node's ID range, and serves album art on request
 * (docs/protocols/can_bus.md). CAN is the only link to the displays, in the car and on the bench (the bench
 * reaches the bus through the USB CAN link, docs/protocols/usb_link.md). A rev 2 card that reads no slot (no main
 * board) takes slot 1's node, 0x14.
 *
 * Threading: AVRCP callbacks (BT task) update the now-playing state under a spinlock; the loop copies it out.
 */

#include <Arduino.h>
#include <Preferences.h>
#include <esp_heap_caps.h>
#include <cstring>

#include "AudioTools.h"
#include "BluetoothA2DPSink.h"
#include "art_variants.h"
#include "audio_engine.h"
#include "boot_log.h"
#include "chimes.h"
#include "esp_avrc_api.h"
#include "esp_bt.h"
#include "phone.h"

#include <cstdlib>

// CAN is built in when the elc_can library is on the include path (PlatformIO build). The plain
// arduino-cli build (arduino/scripts) has no CAN and behaves as before.
#if __has_include(<elc_can.h>)
#include <elc_can.h>
#include <elc_audio_stream.h>
#include <elc_chan_msg.h>
#include <elc_fw_esp32.h>
#define AUDIO_BRIDGE_CAN 1
#else
#define AUDIO_BRIDGE_CAN 0
#endif
#if AUDIO_BRIDGE_CAN
#include "sink.h"
#endif
// Carrier pinout: CAN TX/RX to the carrier's transceiver, node straps (grounded = 1; open = 0 = node 0x10).
#ifndef ELC_CAN_TX_PIN
#define ELC_CAN_TX_PIN 32
#endif
#ifndef ELC_CAN_RX_PIN
#define ELC_CAN_RX_PIN 33
#endif
#ifndef ELC_CAN_SLOT_ID0_PIN
#define ELC_CAN_SLOT_ID0_PIN 13
#endif
#ifndef ELC_CAN_SLOT_ID1_PIN
#define ELC_CAN_SLOT_ID1_PIN 23
#endif
// Rev 2 slot card: the slot ID pin (slot pin 11, 10k to 3.3 V on the card) on this ADC pin; -1 = a rev 1 carrier.
#ifndef ELC_CAN_CARD_SLOT_PIN
#define ELC_CAN_CARD_SLOT_PIN -1
#endif
/* Set to 1 (or -D in platformio.ini) to print AVRCP-built line on Serial when it changes / every 3s. */
#ifndef AUDIO_BRIDGE_SERIAL_METADATA
#define AUDIO_BRIDGE_SERIAL_METADATA 0
#endif

#ifndef BT_DEVICE_NAME
#define BT_DEVICE_NAME "ElCamino-Media"
#endif

// I2S to the external DAC/amp (override per your PCB). Avoid the strapping pins (0, 2, 5, 12, 15).
#ifndef I2S_PIN_BCK
#define I2S_PIN_BCK 14
#endif
#ifndef I2S_PIN_WS
#define I2S_PIN_WS 25
#endif
#ifndef I2S_PIN_DATA
#define I2S_PIN_DATA 27
#endif
// Call audio (HFP): microphone ADC data in and its master clock (the audio carrier: PCM1808 on GPIO35, MCLK on GPIO0),
// and the DACs' soft-mute line (carrier: GPIO4, high = play). -1 = not fitted (a DevKit with a DAC only: calls play,
// the phone hears silence).
#ifndef I2S_PIN_DIN
#define I2S_PIN_DIN -1
#endif
#ifndef I2S_PIN_MCLK
#define I2S_PIN_MCLK -1
#endif
#ifndef DAC_UNMUTE_PIN
#define DAC_UNMUTE_PIN -1
#endif
#ifndef MIC_RIGHT_CHANNEL
#define MIC_RIGHT_CHANNEL 0
#endif
// The audio card's rear DAC (I2S1 data out, a slave on BCK / WS), the I2S rail's RET in (I2S1 data in) and the rail
// buffer's enable (low = on). -1 = not fitted (a DevKit: front only, no rail).
#ifndef I2S_PIN_REAR_DOUT
#define I2S_PIN_REAR_DOUT -1
#endif
#ifndef I2S_PIN_RET_DIN
#define I2S_PIN_RET_DIN -1
#endif
#ifndef RAIL_ENABLE_PIN
#define RAIL_ENABLE_PIN -1
#endif
#if AUDIO_BRIDGE_CAN && (I2S_PIN_DATA == ELC_CAN_TX_PIN || I2S_PIN_WS == ELC_CAN_TX_PIN || I2S_PIN_BCK == ELC_CAN_TX_PIN || \
                         I2S_PIN_DATA == ELC_CAN_RX_PIN || I2S_PIN_WS == ELC_CAN_RX_PIN || I2S_PIN_BCK == ELC_CAN_RX_PIN)
#error "I2S pins collide with the CAN transceiver pins of the DigiDash slot"
#endif

static constexpr size_t kMaxTrackLen = 32;

/* Album art (AVRCP 1.6 cover art, the phone's 200×200 JPEG thumbnail), served to the displays over CAN. */
#if defined(BOARD_HAS_PSRAM)
static constexpr size_t kArtMax = 36 * 1024;
#else
// Without PSRAM the buffer comes out of the heap Bluetooth needs (A2DP + hands-free leave ~30 KB): larger covers
// are skipped (s_art_overflow) rather than starving the stack.
static constexpr size_t kArtMax = 16 * 1024;
#endif
enum : uint8_t { kArtNone = 0, kArtLoading = 1, kArtReady = 2 };
static uint8_t *s_art = nullptr;          // JPEG bytes
static volatile size_t s_art_rx = 0;      // bytes received so far / final size when ready
static volatile uint8_t s_art_state = kArtNone;
static volatile uint8_t s_art_id = 0;     // bumps for every completed image (never 0 when ready)
static volatile bool s_art_overflow = false;
static volatile bool s_ca_supported = false;  // phone offers cover art
static volatile bool s_ca_connected = false;
static bool s_ca_connecting = false;
static uint32_t s_ca_connect_ms = 0;
static uint32_t s_art_req_ms = 0;
static char s_art_want[8];                // handle from the latest metadata ("" = none)
static char s_art_have[8];                // handle requested / shown
static constexpr uint8_t kMetadataTl = 7;  // AVRCP transaction label for our own metadata request

static char s_track[kMaxTrackLen + 1];
static volatile size_t s_track_len;

static uint16_t s_elapsed_s;
static uint16_t s_duration_s;
static uint8_t s_vol_0_15;

static char s_meta_artist[kMaxTrackLen + 1];
static char s_meta_title[kMaxTrackLen + 1];
static portMUX_TYPE s_track_mux = portMUX_INITIALIZER_UNLOCKED;

/* Elapsed estimate when the phone sends play-position notifications rarely (common: an iPhone only on a seek or a
 * pause): count only time spent playing, starting from the last known position (s_pos_base_ms at s_pos_anchor_ms).
 * Kept in milliseconds: re-anchoring at whole seconds lost up to a second at every pause, resume and report. */
static uint32_t s_pos_anchor_ms;
static uint32_t s_pos_base_ms;
static bool s_playing;
static char s_prev_track_for_elapsed[kMaxTrackLen + 1];

static uint32_t position_ms_unlocked() {
  uint32_t ms = s_pos_base_ms;
  if (s_playing) ms += millis() - s_pos_anchor_ms;
  if (s_duration_s && ms > (uint32_t)s_duration_s * 1000u) ms = (uint32_t)s_duration_s * 1000u;
  return ms;
}

static void apply_elapsed_estimate_unlocked() {
  const uint32_t sec = position_ms_unlocked() / 1000u;
  s_elapsed_s = (sec > 65535u) ? 65535 : (uint16_t)sec;
}

/** Re-anchor the estimate at a known position (position report, track change). */
static void anchor_position_unlocked(uint32_t pos_ms) {
  s_pos_base_ms = pos_ms;
  s_pos_anchor_ms = millis();
  apply_elapsed_estimate_unlocked();
}

/** Play state changed: freeze (or restart) the count at the current position. */
static void set_playing_unlocked(bool playing) {
  if (playing == s_playing) return;
  anchor_position_unlocked(position_ms_unlocked());
  s_playing = playing;
  s_pos_anchor_ms = millis();
}

/* The A2DP input and the sink are created in setup(), not as globals: their constructors allocate through
 * audio-tools' global allocator, which lives in another file and may not be constructed yet (static init order) — as
 * globals they crashed at boot with LoadProhibited in Allocator::allocate. */
static A2dpInStream *a2dp_input = nullptr;  // A2DP's audio into the output engine (audio_engine.h)
static BluetoothA2DPSink *a2dp_sink = nullptr;

// ---- master volume ----
// The card is the sink: the output engine scales everything after mixing by its master volume (0..15 from the
// console, kept by the sink in NVS), so one volume covers every source. A2DP itself does not scale (A2DPNoVolumeControl).
// The phone's own (AVRCP absolute) volume is held at full: with absolute volume the phone sends full-scale audio and
// leaves the attenuation to the sink, so its slider would otherwise be the car's volume. When the phone moves it, the
// bridge puts it back.
// Tried on 2026-10-02 and dropped: not advertising absolute volume at all (no volume-change notification, car-audio
// class of device). An iPhone then scales the audio itself, so its slider became a second, independent volume.
static constexpr uint8_t kPhoneLockedVolume = 127;
static constexpr uint8_t kMasterDefault = 8;
static A2DPNoVolumeControl s_novol;
static Preferences s_bridge_prefs;
static volatile bool s_relock_phone = false;  // set from Bluetooth callbacks, acted on in loop()
#if !AUDIO_BRIDGE_CAN
static uint32_t s_master_changed_ms = 0;  // without the sink: the volume saved to NVS 2 s after the last change
#endif
static constexpr uint8_t kChimeVolDefault = 8;

/** Cover art data arrives in pieces on the BT task; copy it out before the callback returns. */
static void on_cover_art_data(const esp_avrc_ct_cb_param_t *p) {
  if (p->cover_art_data.status != ESP_BT_STATUS_SUCCESS) {
    s_art_state = kArtNone;
    return;
  }
  const size_t n = p->cover_art_data.data_len;
  if (s_art && !s_art_overflow && n && p->cover_art_data.p_data) {
    if (s_art_rx + n <= kArtMax) {
      memcpy(s_art + s_art_rx, p->cover_art_data.p_data, n);
      s_art_rx += n;
    } else {
      s_art_overflow = true;
    }
  }
  if (p->cover_art_data.final) {
    if (!s_art_overflow && s_art_rx > 0) {
      s_art_id = static_cast<uint8_t>(s_art_id == 255 ? 1 : s_art_id + 1);
      s_art_state = kArtReady;
    } else {
      s_art_state = kArtNone;
    }
  }
}

/** The library's sink plus AVRCP cover art (it does not handle the cover-art events itself), and the hooks the phone
 *  code needs: pairing events and which phone the media link is with. */
class CoverArtSink : public BluetoothA2DPSink {
 public:
  explicit CoverArtSink(audio_tools::AudioStream &out) : BluetoothA2DPSink(out) {}

 protected:
  void app_gap_callback(esp_bt_gap_cb_event_t event, esp_bt_gap_cb_param_t *param) override {
    BluetoothA2DPSink::app_gap_callback(event, param);
    phone_gap_event(event, param);
  }

  void app_a2d_callback(esp_a2d_cb_event_t event, esp_a2d_cb_param_t *param) override {
    if (event == ESP_A2D_CONNECTION_STATE_EVT) {
      phone_a2dp_connection(param->conn_stat.state, param->conn_stat.remote_bda);
    }
    BluetoothA2DPSink::app_a2d_callback(event, param);
  }

  void app_rc_ct_callback(esp_avrc_ct_cb_event_t event, esp_avrc_ct_cb_param_t *param) override {
    switch (event) {
      case ESP_AVRC_CT_REMOTE_FEATURES_EVT:
        s_ca_supported = (param->rmt_feats.tg_feat_flag & ESP_AVRC_FEAT_FLAG_TG_COVER_ART) != 0;
        Serial.printf("AVRCP remote features 0x%lx, TG flags 0x%x: cover art %s\n", (unsigned long)param->rmt_feats.feat_mask,
                      (unsigned)param->rmt_feats.tg_feat_flag, s_ca_supported ? "offered" : "not offered");
        break;  // the library handles the rest
      case ESP_AVRC_CT_CONNECTION_STATE_EVT:
        if (!param->conn_stat.connected) {
          s_ca_supported = false;
          s_ca_connected = false;
        }
        break;
      case ESP_AVRC_CT_COVER_ART_STATE_EVT:
        s_ca_connected = param->cover_art_state.state == ESP_AVRC_COVER_ART_CONNECTED;
        Serial.printf("cover art channel %s (reason %d)\n", s_ca_connected ? "connected" : "disconnected",
                      (int)param->cover_art_state.reason);
        return;
      case ESP_AVRC_CT_COVER_ART_DATA_EVT:
        on_cover_art_data(param);
        return;
      default:
        break;
    }
    BluetoothA2DPSink::app_rc_ct_callback(event, param);
  }
};

/** Loop: open the cover-art channel when the phone offers it, and fetch art for new handles. */
static void cover_art_poll() {
  const uint32_t now = millis();
  if (!s_ca_supported) {
    s_ca_connecting = false;
    s_art_have[0] = '\0';
    return;
  }
  if (!s_ca_connected) {
    if (!s_ca_connecting || now - s_ca_connect_ms > 5000u) {
      s_ca_connecting = esp_avrc_ct_cover_art_connect(ESP_AVRC_CA_MTU_MAX) == ESP_OK;
      s_ca_connect_ms = now;
    }
    s_art_have[0] = '\0';  // re-request once connected
    return;
  }
  if (s_ca_connecting) {
    // Phones (iOS in particular) only put the cover-art handle in track metadata once this channel
    // is open, and the library asked for metadata at connect time, before it was: ask again.
    esp_avrc_ct_send_metadata_cmd(kMetadataTl, ESP_AVRC_MD_ATTR_TITLE | ESP_AVRC_MD_ATTR_ARTIST |
                                                   ESP_AVRC_MD_ATTR_PLAYING_TIME | ESP_AVRC_MD_ATTR_COVER_ART);
  }
  s_ca_connecting = false;
  static uint8_t s_logged_id = 0;
  if (s_art_state == kArtReady && s_art_id != s_logged_id) {
    s_logged_id = s_art_id;
    Serial.printf("cover art #%u: %u bytes (%s)\n", (unsigned)s_art_id, (unsigned)s_art_rx, s_art_have);
  }
  if (s_art_state == kArtLoading && now - s_art_req_ms < 10000u) {
    return;  // transfer in progress
  }
  char want[8];
  portENTER_CRITICAL(&s_track_mux);
  memcpy(want, s_art_want, sizeof(want));
  portEXIT_CRITICAL(&s_track_mux);
  if (strcmp(want, s_art_have) == 0 && s_art_state != kArtLoading) {
    return;
  }
  memcpy(s_art_have, want, sizeof(want));
  if (!want[0]) {
    s_art_state = kArtNone;  // this track has no art
    return;
  }
  s_art_rx = 0;
  s_art_overflow = false;
  s_art_state = kArtLoading;
  s_art_req_ms = now;
  const esp_err_t err = esp_avrc_ct_cover_art_get_linked_thumbnail(reinterpret_cast<uint8_t *>(s_art_have));
  Serial.printf("cover art: requesting thumbnail %s (%s)\n", s_art_have, esp_err_to_name(err));
  if (err != ESP_OK) {
    s_art_state = kArtNone;
  }
}

static void rebuild_track_line() {
  s_meta_artist[kMaxTrackLen] = '\0';
  s_meta_title[kMaxTrackLen] = '\0';

  const char *a = s_meta_artist[0] ? s_meta_artist : "";
  const char *t = s_meta_title[0] ? s_meta_title : "";
  if (a[0] && t[0]) {
    const size_t la = strnlen(a, kMaxTrackLen);
    const size_t lt = strnlen(t, kMaxTrackLen);
    if (la + 3u + lt <= kMaxTrackLen) {
      snprintf(s_track, sizeof(s_track), "%s - %s", a, t);
    } else {
      strncpy(s_track, t, kMaxTrackLen);
      s_track[kMaxTrackLen] = '\0';
    }
  } else if (t[0]) {
    strncpy(s_track, t, kMaxTrackLen);
    s_track[kMaxTrackLen] = '\0';
  } else if (a[0]) {
    strncpy(s_track, a, kMaxTrackLen);
    s_track[kMaxTrackLen] = '\0';
  } else {
    s_track[0] = '\0';
  }
  s_track_len = strnlen(s_track, kMaxTrackLen);
}

#if AUDIO_BRIDGE_SERIAL_METADATA
static void serial_log_metadata_line() {
  static uint32_t s_last_meta_serial_ms;
  static size_t s_last_meta_serial_len = static_cast<size_t>(-1);
  const uint32_t now_ms = millis();
  if (s_track_len != s_last_meta_serial_len || (now_ms - s_last_meta_serial_ms) >= 3000u) {
    s_last_meta_serial_ms = now_ms;
    s_last_meta_serial_len = s_track_len;
    Serial.print(F("AVRCP line len="));
    Serial.print(static_cast<unsigned>(s_track_len));
    Serial.print(F(" | "));
    Serial.println(s_track);
  }
}
#endif

void avrc_metadata_callback(uint8_t id, const uint8_t *text) {
  if (!text) {
    return;
  }
  portENTER_CRITICAL(&s_track_mux);
  switch (id) {
    case ESP_AVRC_MD_ATTR_ARTIST:
      strncpy(s_meta_artist, reinterpret_cast<const char *>(text), kMaxTrackLen);
      s_meta_artist[kMaxTrackLen] = '\0';
      break;
    case ESP_AVRC_MD_ATTR_TITLE:
      strncpy(s_meta_title, reinterpret_cast<const char *>(text), kMaxTrackLen);
      s_meta_title[kMaxTrackLen] = '\0';
      break;
    case ESP_AVRC_MD_ATTR_ALBUM:
      // Keep album out of the short OLED line; title/artist are enough for 32 chars.
      break;
    case ESP_AVRC_MD_ATTR_COVER_ART:
      strncpy(s_art_want, reinterpret_cast<const char *>(text), sizeof(s_art_want) - 1);
      s_art_want[sizeof(s_art_want) - 1] = '\0';
      break;
    case ESP_AVRC_MD_ATTR_PLAYING_TIME: {
      /* Decimal milliseconds string from the phone: the track duration in the CAN transport frame. */
      const unsigned long ms = strtoul(reinterpret_cast<const char *>(text), nullptr, 10);
      const unsigned long sec = ms / 1000UL;
      s_duration_s = (sec > 65535UL) ? 65535 : (uint16_t)sec;
      break;
    }
    default:
      break;
  }
  rebuild_track_line();
  if (strncmp(s_track, s_prev_track_for_elapsed, kMaxTrackLen + 1) != 0) {
    strncpy(s_prev_track_for_elapsed, s_track, kMaxTrackLen + 1);
    s_prev_track_for_elapsed[kMaxTrackLen] = '\0';
    anchor_position_unlocked(0);
    if (id != ESP_AVRC_MD_ATTR_COVER_ART) {
      s_art_want[0] = '\0';  // new track: its cover art handle (if any) follows in this response
    }
  }
  portEXIT_CRITICAL(&s_track_mux);
}

static void avrc_play_pos_cb(uint32_t play_pos_ms) {
  portENTER_CRITICAL(&s_track_mux);
  anchor_position_unlocked(play_pos_ms);
  portEXIT_CRITICAL(&s_track_mux);
}

// The last play / pause the bridge sent the phone, and when: a toggle soon after follows it, not the phone's play
// status, which an iPhone reports late (or not at all) after a remote command.
static bool s_cmd_play = false;
static bool s_have_play_status = false;  // the phone has reported its play status on this connection
static uint32_t s_cmd_ms = 0;
static constexpr uint32_t kTrustCmdMs = 2000;

static void avrc_play_status_cb(esp_avrc_playback_stat_t st) {
  Serial.printf("phone play status: %s\n", st == ESP_AVRC_PLAYBACK_PLAYING ? "playing" : (st == ESP_AVRC_PLAYBACK_PAUSED ? "paused" : (st == ESP_AVRC_PLAYBACK_STOPPED ? "stopped" : "other")));
  portENTER_CRITICAL(&s_track_mux);
  s_have_play_status = true;
  set_playing_unlocked(st == ESP_AVRC_PLAYBACK_PLAYING);
  portEXIT_CRITICAL(&s_track_mux);
}

static void avrc_volume_cb(int vol_0_127) {
  // The phone's slider moved: it is not the car's volume, so hold it at full again (loop() sends it).
  if (vol_0_127 != kPhoneLockedVolume) s_relock_phone = true;
}

/** Phone disconnected: clear now-playing so the center doesn't keep showing a stale track. */
static void a2dp_connection_cb(esp_a2d_connection_state_t state, void *) {
  if (state == ESP_A2D_CONNECTION_STATE_CONNECTED) s_relock_phone = true;  // a phone joins: its volume to full
  if (state != ESP_A2D_CONNECTION_STATE_DISCONNECTED) {
    return;
  }
  portENTER_CRITICAL(&s_track_mux);
  s_meta_artist[0] = '\0';
  s_meta_title[0] = '\0';
  s_prev_track_for_elapsed[0] = '\0';
  rebuild_track_line();
  set_playing_unlocked(false);
  s_have_play_status = false;
  s_duration_s = 0;
  anchor_position_unlocked(0);
  portEXIT_CRITICAL(&s_track_mux);
}

static void set_master_volume(uint8_t v_0_15);

/** A phone command from CAN or the serial console. Media transport and volume are the sink's; the rest is phone.cpp. */
static bool run_phone_command(uint8_t cmd, uint8_t arg, uint8_t list_serial, bool check_serial) {
  if (cmd == kPhoneCmdMedia) {
    if (!a2dp_sink || !a2dp_sink->is_connected()) return false;
    if (arg == 1) {
      a2dp_sink->next();
    } else if (arg == 2) {
      a2dp_sink->previous();
    } else {
      bool play = arg == 3;
      const char *why = "asked";
      if (arg != 3 && arg != 4) {
        // Toggle: the opposite of our own last command while it is fresh, else from the phone's AVRCP play status
        // (not the A2DP stream state: many phones keep the stream started while paused).
        portENTER_CRITICAL(&s_track_mux);
        const bool playing = s_playing;
        portEXIT_CRITICAL(&s_track_mux);
        const bool fresh = s_cmd_ms && millis() - s_cmd_ms < kTrustCmdMs;
        play = fresh ? !s_cmd_play : !playing;
        why = fresh ? "toggle, after our last command" : (playing ? "toggle, phone says playing" : "toggle, phone says not playing");
      }
      if (play) a2dp_sink->play();
      else a2dp_sink->pause();
      // An iPhone reports its play status late, or not at all, after a remote command: follow the command now so the
      // elapsed time stops on pause. A later report from the phone still wins.
      portENTER_CRITICAL(&s_track_mux);
      set_playing_unlocked(play);
      portEXIT_CRITICAL(&s_track_mux);
      s_cmd_play = play;
      s_cmd_ms = millis() ? millis() : 1;
      Serial.printf("media: %s (%s)\n", play ? "play" : "pause", why);
    }
    return true;
  }
  if (cmd == kPhoneCmdMediaVolume) {
    const uint8_t v = arg > 15 ? 15 : arg;
    set_master_volume(v);  // the master volume: the output level, whatever the source
    return true;
  }
  return phone_command(cmd, arg, list_serial, check_serial);
}

// The latest link drop not yet in the center's log (can_send_link_log).
static PhoneLinkDown s_link_down;
static bool s_link_down_held = false;

/** Every loop pass: a link drop goes into the saved event history at once (boot_log.h), so it is kept with or
 *  without a center listening, then waits for the center's log. A drop that comes while one waits replaces it and
 *  is counted ("+earlier drops"). */
static void link_down_poll() {
  PhoneLinkDown d;
  if (!phone_take_link_down(&d)) return;
  boot_log_link_down(d.reason, d.up_ms / 1000u, d.missed);
  if (s_link_down_held) {
    const unsigned m = d.missed + 1u + s_link_down.missed;
    d.missed = m > 255 ? 255 : (uint8_t)m;
  }
  s_link_down = d;
  s_link_down_held = true;
}

#if AUDIO_BRIDGE_CAN
// phone.h mirrors the CAN numbering so it builds without the CAN library; keep them in step.
static_assert(kPhoneConnected == (int)ELC_CAN_PHONE_CONNECTED && kPhoneHfp == (int)ELC_CAN_PHONE_HFP &&
                  kPhoneCallAudio == (int)ELC_CAN_PHONE_CALL_AUDIO && kPhoneMicMuted == (int)ELC_CAN_PHONE_MIC_MUTED &&
                  kPhonePairing == (int)ELC_CAN_PHONE_PAIRING && kPhoneConfirm == (int)ELC_CAN_PHONE_CONFIRM &&
                  kPhoneInbandRing == (int)ELC_CAN_PHONE_INBAND_RING && kPhoneVoice == (int)ELC_CAN_PHONE_VOICE,
              "phone flags");
static_assert(kCallIncoming == (int)ELC_CAN_CALL_INCOMING && kCallDialing == (int)ELC_CAN_CALL_DIALING &&
                  kCallAlerting == (int)ELC_CAN_CALL_ALERTING && kCallActive == (int)ELC_CAN_CALL_ACTIVE &&
                  kCallWaiting == (int)ELC_CAN_CALL_WAITING && kCallHeld == (int)ELC_CAN_CALL_HELD,
              "call states");
static_assert(kPhoneCmdAnswer == (int)ELC_CAN_PHONE_CMD_ANSWER && kPhoneCmdEnd == (int)ELC_CAN_PHONE_CMD_END &&
                  kPhoneCmdConfirm == (int)ELC_CAN_PHONE_CMD_CONFIRM && kPhoneCmdForget == (int)ELC_CAN_PHONE_CMD_FORGET &&
                  kPhoneCmdAudioRoute == (int)ELC_CAN_PHONE_CMD_AUDIO_ROUTE && kPhoneCmdMediaVolume == (int)ELC_CAN_PHONE_CMD_MEDIA_VOLUME,
              "phone commands");
static_assert(kPhoneMaxPaired == (int)ELC_CAN_PHONE_MAX_PAIRED && kPhoneTextMax == (int)ELC_CAN_PHONE_TEXT_MAX, "phone sizes");

static ElcCan s_can;
static uint8_t s_can_slot = 0;  // range index: node - 0x10 (the "slot" in the audio messages)
static ElcChannels s_chan;      // the channel protocol: NET, and AUDIO_CMD PLAY / STOP for the chimes
static uint8_t s_can_text_serial = 0;
static char s_can_text_sent[kMaxTrackLen + 1];
static uint32_t s_can_text_ms = 0;

/* Album art over CAN: a display asks for an art id and variant from a chunk on (ART_REQUEST); the bridge answers
 * with ART_INFO and then streams ART_DATA to the end. Variants: the phone's original JPEG, a small (kArtSmallSide²) JPEG (the
 * center shows it first, then steps up to the original) and a 48x48 4-bit grey image (console OLED); the small
 * ones are made once per cover, and the cover is announced only after that. Art frames lose arbitration to the
 * sensor and cluster frames, but they outrank heartbeats and the other slots (knob events from a console card),
 * so the streams are paced to one frame per kArtFrameUs in total: about a third of the bus. Smallest first. */
static constexpr uint32_t kArtFrameUs = 800;
static constexpr size_t kArtSmallCap = kArtSmallSide >= 128 ? 16 * 1024 : 4 * 1024;  // 128 px ~2–5 KB, 64 px ~1.5–2.5 KB
static uint32_t s_srv_credit_us = 0;
struct ArtStream {
  uint8_t id = 0;       // art id being streamed (0 = idle)
  uint16_t next = 0;    // next chunk to send
  bool info = false;    // ART_INFO still to send
};
static ArtStream s_srv[3];                  // index = ElcCanArtVariant
static uint8_t s_var_id = 0;                // art id the variants below were made from (0 = none)
static uint8_t s_var_made = 0;              // kArtHave* bits
static uint8_t *s_var_jpg = nullptr;        // small JPEG
static size_t s_var_jpg_len = 0;
static uint8_t s_var_gray[kArtGrayBytes];

/** The ready cover, announced on CAN only once its small variants have been made (or could not be). */
static uint8_t can_art_announced() {
  return (s_art_state == kArtReady && s_var_id == s_art_id) ? s_art_id : 0;
}

/** Bytes of one variant of the announced cover; size 0 = not available. */
static const uint8_t *art_variant(uint8_t v, uint32_t *size) {
  *size = 0;
  if (!can_art_announced()) return nullptr;
  if (v == ELC_CAN_ART_ORIGINAL && s_art) {
    *size = (uint32_t)s_art_rx;
    return s_art;
  }
  if (v == ELC_CAN_ART_JPEG_SMALL && (s_var_made & kArtHaveJpegSmall)) {
    *size = (uint32_t)s_var_jpg_len;
    return s_var_jpg;
  }
  if (v == ELC_CAN_ART_GRAY48 && (s_var_made & kArtHaveGray48)) {
    *size = (uint32_t)kArtGrayBytes;
    return s_var_gray;
  }
  return nullptr;
}

/** Make the small variants of a newly ready cover (tens of ms, once per cover). */
static void art_make_small() {
  if (s_art_state != kArtReady || s_var_id == s_art_id) {
    return;
  }
  // The small JPEG buffer stays allocated once made, so only take it when the variants can be made at all.
  if (!s_var_jpg && (psramFound() || ESP.getFreeHeap() >= kArtSmallCap + art_variants_work_bytes() + kArtHeapReserve)) {
    s_var_jpg = static_cast<uint8_t *>(art_alloc(kArtSmallCap));
  }
  const uint32_t t0 = millis();
  s_var_made = art_make_variants(s_art, s_art_rx, s_var_jpg, s_var_jpg ? kArtSmallCap : 0, &s_var_jpg_len, s_var_gray);
  s_var_id = s_art_id;
  Serial.printf("cover art #%u variants: %dpx JPEG %s (%u bytes), 48px grey %s, %lu ms, heap %u (needs %u + %u reserve)\n",
                (unsigned)s_art_id, kArtSmallSide, (s_var_made & kArtHaveJpegSmall) ? "ok" : "none", (unsigned)s_var_jpg_len,
                (s_var_made & kArtHaveGray48) ? "ok" : "none", (unsigned long)(millis() - t0), (unsigned)ESP.getFreeHeap(),
                (unsigned)art_variants_work_bytes(), (unsigned)kArtHeapReserve);
}

static void can_on_stream_frame(const ElcCanFrame &f);
static void can_on_frame(const ElcCanFrame &f, void *) {
  if ((f.id & ~0x1F) == ELC_CH_AUDIO_STREAM) {  // over a thousand a second
    can_on_stream_frame(f);
    return;
  }
  ElcCanPhoneCommandMsg pc;
  if (elc_can_decode_phone_command(f, pc)) {
    if (pc.slot == s_can_slot) {
      const bool ok = run_phone_command(pc.command, pc.arg, pc.list_serial, true);
      Serial.printf("phone command %u (%u) from node 0x%02X: %s\n", (unsigned)pc.command, (unsigned)pc.arg,
                    (unsigned)pc.from_node, ok ? "ok" : "not done");
    }
    return;
  }
  ElcCanArtRequest r;
  if (!elc_can_decode_art_request(f, r) || r.slot != s_can_slot || r.art_id == 0 || r.variant > ELC_CAN_ART_GRAY48) {
    return;  // theme etc.: nothing on this board uses it (heartbeats are tracked by ElcCan)
  }
  if (r.art_id != can_art_announced()) {
    return;  // stale request: the transport frame already announces the current id
  }
  ArtStream &st = s_srv[r.variant];
  st.id = r.art_id;
  st.next = r.first_chunk;
  st.info = true;  // a variant we do not have is answered with size 0
}

/** The sink's way to the rest of the firmware: CAN, the phone, the engine, NVS. */
class CardSinkIo : public SinkIo {
 public:
  void send(uint16_t base, const ElcChWriter &w) override { s_chan.send(base, w); }
  void bt_media(uint8_t action) override {
    uint8_t arg = 0;  // phone command 14: 0 toggle, 1 next, 2 previous, 3 play, 4 pause
    switch (action) {
      case ELC_MEDIA_NEXT: arg = 1; break;
      case ELC_MEDIA_PREV: arg = 2; break;
      case ELC_MEDIA_PLAY: arg = 3; break;
      case ELC_MEDIA_PAUSE: arg = 4; break;
      default: break;
    }
    run_phone_command(kPhoneCmdMedia, arg, 0, false);
  }
  bool bt_playing() override {
    if (!a2dp_sink || !a2dp_sink->is_connected()) return false;
    portENTER_CRITICAL(&s_track_mux);
    const bool p = s_playing;
    portEXIT_CRITICAL(&s_track_mux);
    return p;
  }
  bool node_alive(uint8_t node) override { return s_can.nodeAlive(node, 3000); }
  uint8_t chimes_active() override { return chime_count(); }
  bool chimes_ducking() override { return chime_ducking(); }
  uint8_t stream_owner() override;
  bool stream_ducking() override;
  void chime_preview(uint8_t volume) override {
    chime_set_volume(volume);
    chime_play(s_chan.node(), kChimeSoft, 1, 100, 1);
  }
  void apply() override;
  void save(const SinkSettings &st) override {
    s_bridge_prefs.putBytes("sink", &st, sizeof(st));
    Serial.println("sink: settings saved");
  }
  void log(const char *line) override { Serial.printf("sink: %s\n", line); }
};
static CardSinkIo s_sink_io;

static bool fw_updating();
/** AUDIO_STREAM: another board's sounds over CAN (Doom on the center screen) into the engine. */
class CardStreamOut : public ElcStreamOut {
 public:
  bool allowed() override { return engine_has_stream() && !call_audio_active() && !fw_updating(); }
  void start(uint32_t rate_hz, uint8_t level_pct, uint8_t priority, bool restart) override {
    ducks = priority >= 2;
    if (restart) engine_stream_open(rate_hz, level_pct, ducks);
    else engine_stream_level(level_pct, ducks);
  }
  void write(const int16_t *pcm, size_t n) override { engine_stream_write(pcm, n); }
  void stop(uint8_t node, const char *why, uint32_t frames, uint32_t missed) override {
    engine_stream_close();
    ducks = false;
    ElcLogLine l;  // to the center's log, so a test over CAN sees how it went
    snprintf(l.text, sizeof(l.text), "stream from 0x%02X ended (%s): %lu frames, %lu missed, ran dry %lu times", (unsigned)node,
             why, (unsigned long)frames, (unsigned long)missed, (unsigned long)engine_stream_underruns());
    Serial.println(l.text);
    ElcChWriter w;
    elc_log_encode(l, w);
    s_chan.send(ELC_CH_LOG, w);
  }
  bool ducks = false;
};
static CardStreamOut s_stream_out;
static ElcStreamSink s_stream;
uint8_t CardSinkIo::stream_owner() { return s_stream.owner(); }
bool CardSinkIo::stream_ducking() { return s_stream.owner() && s_stream_out.ducks; }
static AudioSink s_sink;
static void can_on_stream_frame(const ElcCanFrame &f) { s_stream.frame(f, millis()); }
static bool s_eq_applied = false;
static int8_t s_eq_now[ELC_EQ_BANDS];

/** The sink's state into the output engine (the EQ only when its curve changed: designing it takes a while). */
void CardSinkIo::apply() {
  engine_set_music((Music)s_sink.music());
  engine_set_rail_voice(s_sink.rail_voice());
  engine_set_volume(s_sink.volume15());
  engine_set_mute(s_sink.muted());
  int8_t db[ELC_EQ_BANDS];
  s_sink.eq_db(db);
  if (!s_eq_applied || memcmp(db, s_eq_now, sizeof(db)) != 0) {
    memcpy(s_eq_now, db, sizeof(db));
    s_eq_applied = true;
    engine_set_eq(db);
  }
  engine_set_fader_balance(s_sink.settings().fader, s_sink.settings().balance);
  chime_set_volume(s_sink.settings().chime_volume);
  portENTER_CRITICAL(&s_track_mux);
  s_vol_0_15 = s_sink.volume15();  // the old transport frame's volume
  portEXIT_CRITICAL(&s_track_mux);
}

static void set_master_volume(uint8_t v_0_15) { s_sink.set_volume15(v_0_15, millis()); }

/** AUDIO_CMD PLAY / STOP addressed to this node or to everyone: the chimes (other sounds are not here yet). The rest
 *  (VOLUME, MEDIA, SOURCE, NET RAIL, the page's SET / VIEW) is the sink's. */
static void can_on_transfer(const ElcChTransfer &t, void *) {
  if (!t.for_me(s_chan.node())) return;
  ElcAudioPlay play;
  ElcAudioStop stop;
  if (t.base == ELC_CH_AUDIO_CMD && elc_audio_decode(t, play)) {
    const uint8_t prio = play.zones_prio & 0x0F;  // zones (high nibble): every speaker
    const bool ok = chime_play(t.src, play.sound, prio, play.level, play.repeat);
    Serial.printf("chime %u for node 0x%02X (priority %u, level %u %%, %s): %s\n", (unsigned)play.sound,
                  (unsigned)t.src, (unsigned)prio, (unsigned)play.level, play.repeat ? "repeat" : "until STOP",
                  ok ? "playing" : "no such sound");
  } else if (t.base == ELC_CH_AUDIO_CMD && elc_audio_decode(t, stop)) {
    chime_stop(t.src, stop.sound);
  } else if (s_stream.transfer(t, millis())) {
    // AUDIO_STREAM's open / close
  } else {
    s_sink.transfer(t, millis());
  }
}

/** Boot and QUERY bit3: the page's items and values. */
static void can_on_describe(uint8_t what, void *) {
  if (what & ELC_NET_Q_UI) s_sink.describe_ui();
}

/** NET IDENTIFY: the soft chime for the seconds asked (0 = stop), so a person can find the card. */
static void can_on_net_command(uint8_t op, const uint8_t *p, size_t n, uint8_t, void *) {
  if (op != ELC_NET_IDENTIFY || n < 3) return;
  const uint8_t seconds = p[2];
  if (!seconds) {
    chime_stop(s_chan.node(), kChimeSoft);
    return;
  }
  const uint32_t plays = (seconds * 1000u + ChimeSynth::length_ms(kChimeSoft) - 1) / ChimeSynth::length_ms(kChimeSoft);
  chime_play(s_chan.node(), kChimeSoft, 1, 100, (uint8_t)(plays > 255 ? 255 : plays));
}

static void can_serve_art() {
  static uint32_t s_last_us = 0;
  const uint32_t now_us = micros();
  s_srv_credit_us += (now_us - s_last_us) / (s_stream.owner() ? 2 : 1);  // half pace beside an audio stream (a third of the bus)
  s_last_us = now_us;
  if (s_srv_credit_us > 8 * kArtFrameUs) {
    s_srv_credit_us = 8 * kArtFrameUs;  // no bursts after an idle spell
  }
  size_t room = s_can.txFree();
  if (room) {
    room--;  // leave one place for transport / heartbeat
  }
  static const uint8_t kOrder[3] = {ELC_CAN_ART_GRAY48, ELC_CAN_ART_JPEG_SMALL, ELC_CAN_ART_ORIGINAL};
  for (uint8_t v : kOrder) {
    ArtStream &st = s_srv[v];
    if (!st.id) continue;
    uint32_t size = 0;
    const uint8_t *img = art_variant(v, &size);
    if (st.id != can_art_announced()) {
      st.id = 0;  // the cover changed under us; the requester will ask for the new one
      continue;
    }
    ElcCanFrame f;
    if (st.info) {
      if (!room) return;
      elc_can_encode_art_info(s_can_slot, st.id, v, size, f);
      if (!s_can.send(f)) return;
      st.info = false;
      room--;
      if (!size) {
        st.id = 0;
        continue;
      }
    }
    const uint16_t chunks = elc_can_art_chunks(size);
    while (room && s_srv_credit_us >= kArtFrameUs && st.next < chunks) {
      elc_can_encode_art_data(s_can_slot, st.id, v, st.next, img, size, f);
      if (!s_can.send(f)) return;
      st.next++;
      room--;
      s_srv_credit_us -= kArtFrameUs;
    }
    if (st.next >= chunks) {
      st.id = 0;
    }
    if (!room || s_srv_credit_us < kArtFrameUs) return;
  }
}

static void can_begin() {
  uint8_t node = 0, slot = 0;
  if (ELC_CAN_CARD_SLOT_PIN >= 0) {
    // Rev 2 audio card: the node follows the slot (docs/hardware/accessory_ports.md, "Node numbers").
    slot = elc_can_read_card_slot(ELC_CAN_CARD_SLOT_PIN);
    node = elc_can_node_for_card_slot(slot);
    if (node) {
      Serial.printf("CAN: card slot %u -> node 0x%02X\n", (unsigned)slot, (unsigned)node);
    } else {
      // No main board pulls the slot ID pin down (the bench): take slot 1's node rather than staying off the bus.
      node = ELC_CAN_NODE_CARD_SLOT1;
      Serial.printf("CAN: no slot read (no main board?), taking slot 1's node 0x%02X\n", (unsigned)node);
    }
  } else {
    node = (uint8_t)(ELC_CAN_NODE_SLOT0 + elc_can_read_slot_id(ELC_CAN_SLOT_ID0_PIN, ELC_CAN_SLOT_ID1_PIN));
  }
  s_can_slot = (uint8_t)(node - ELC_CAN_NODE_SLOT0);
  s_can.onFrame(can_on_frame, nullptr);
  const bool ok = s_can.begin(ELC_CAN_TX_PIN, ELC_CAN_RX_PIN, node, ElcCanNodeType::AudioBridge);
  Serial.printf("CAN: %s, node 0x%02X (TX=%d RX=%d)\n", ok ? "up" : "off", (unsigned)node, ELC_CAN_TX_PIN,
                ELC_CAN_RX_PIN);
  // The channel protocol: the audio sink (node type 5): it consumes AUDIO_CMD and UI, produces AUDIO_CMD (STATUS,
  // DONE) and its page. The heartbeat keeps the audio bridge's type, so the old Bluetooth frames (now playing, phone,
  // album art) are still taken from its range.
  ElcNetAnnounce me;
  me.type = ELC_TYPE_AUDIO_SINK;
  me.product = ELC_CAN_CARD_SLOT_PIN >= 0 ? ELC_PRODUCT_AUDIO_CARD : ELC_PRODUCT_AUDIO_BRIDGE;
  me.fw = ELC_CAN_FW_VERSION;
  me.uid = (uint32_t)(ESP.getEfuseMac() >> 16) ^ (uint32_t)ESP.getEfuseMac();
  me.produces = elc_ch_bit(ELC_CH_AUDIO_CMD) | elc_ch_bit(ELC_CH_UI);  // STATUS, DONE; the page
  me.consumes = elc_ch_bit(ELC_CH_AUDIO_CMD) | elc_ch_bit(ELC_CH_UI);  // the commands; SET / VIEW
  snprintf(me.name, sizeof(me.name), ELC_CAN_CARD_SLOT_PIN >= 0 ? "Audio card" : "Audio bridge");
  s_can.attachChannels(&s_chan, me);
  if (slot) s_chan.setSlot(slot);
  s_chan.onTransfer(can_on_transfer, nullptr);
  s_chan.onNetCommand(can_on_net_command, nullptr);
  s_chan.onDescribe(can_on_describe, nullptr);
  // Firmware updates over CAN (README, Firmware updates without USB): not during a call, since the card restarts.
  elc_fw_esp32_begin(&s_chan, me.product, ELC_CAN_FW_VERSION);
  elc_fw_esp32_set_allowed(
      [](void *) {
        PhoneState st;
        phone_get(&st);
        return st.call == kCallIdle;
      },
      nullptr);

  // The sink's settings: the saved ones, else the defaults (with the volumes the bridge kept before it was a sink).
  SinkSettings st;
  if (s_bridge_prefs.getBytesLength("sink") == sizeof(st)) {
    s_bridge_prefs.getBytes("sink", &st, sizeof(st));
  } else {
    st.volume = s_bridge_prefs.getUChar("mvol", kMasterDefault);
    st.chime_volume = s_bridge_prefs.getUChar("chvol", kChimeVolDefault);
  }
  AudioSink::Caps caps;
  caps.rear = engine_has_rear();
  caps.slot = slot;
  s_sink.begin(&s_chan, &s_sink_io, caps, st, millis());
  s_stream.begin(&s_chan, &s_stream_out);
}

/** AUDIO_CMD DONE for each chime that ended (played out, stopped or replaced), to the node that started it. */
static void can_send_chimes_done() {
  uint8_t node;
  uint16_t sound;
  while (s_can.txFree() > 2 && chime_pop_done(node, sound)) {
    ElcChWriter w;
    w.u8(ELC_AUDIO_DONE).u8(node).u16(sound);
    s_chan.send(ELC_CH_AUDIO_CMD, w);
  }
}

/** The boot line (boot_log.h) as a LOG line, so the center's console shows why the card last restarted. Once when
 *  the center is first heard (it may boot after this card), and only when the TX queue holds the whole transfer. */
static void can_send_boot_log() {
  static bool s_sent = false;
  if (s_sent || !s_can.nodeAlive(ELC_CAN_NODE_CENTER, 3000)) return;
  ElcLogLine l;
  l.level = boot_log_unplanned() ? ELC_LOG_WARN : ELC_LOG_INFO;
  boot_log_line(l.text, sizeof(l.text));
  ElcChWriter w;
  elc_log_encode(l, w);
  if (s_can.txFree() < (w.size() + 2 + 6) / 7 + 1) return;  // frames of the transfer, and one place to spare
  s_sent = s_chan.send(ELC_CH_LOG, w);
  if (s_sent) Serial.println("boot line sent to the center's log");
}

/** Each Bluetooth link drop as a LOG line (a warning), with the heap: why the phone went, and whether memory was
 *  short. Held (link_down_poll) until the center is heard and the TX queue takes the whole transfer. */
static void can_send_link_log() {
  if (!s_link_down_held || !s_can.nodeAlive(ELC_CAN_NODE_CENTER, 3000)) return;
  ElcLogLine l;
  l.level = ELC_LOG_WARN;
  const char *why = phone_link_reason_name(s_link_down.reason);
  const uint32_t t = s_link_down.up_ms / 1000u;
  // the heap before the phone's name: a long name is what gets cut at 120 bytes
  snprintf(l.text, sizeof(l.text), "link down 0x%02X %s; heap %u, min %u B; up %lu:%02lu:%02lu, %lus ago%s; %s",
           (unsigned)s_link_down.reason, why ? why : "", (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL),
           (unsigned)heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL), (unsigned long)(t / 3600),
           (unsigned long)(t / 60 % 60), (unsigned long)(t % 60), (unsigned long)((millis() - s_link_down.at_ms) / 1000u),
           s_link_down.missed ? ", +earlier drops" : "", s_link_down.name);
  ElcChWriter w;
  elc_log_encode(l, w);
  if (s_can.txFree() < (w.size() + 2 + 6) / 7 + 1) return;  // frames of the transfer, and one place to spare
  if (!s_chan.send(ELC_CH_LOG, w)) return;
  s_link_down_held = false;
  Serial.printf("sent to the center's log: %s\n", l.text);
}

/** Now-playing text (on change and every second, so a late listener fills in) and transport (every call). */
static void can_publish() {
  char text[kMaxTrackLen + 1];
  ElcCanAudioTransport t;
  portENTER_CRITICAL(&s_track_mux);
  memcpy(text, s_track, sizeof(text));
  text[kMaxTrackLen] = '\0';
  t.elapsed_s = s_elapsed_s;
  t.duration_s = s_duration_s;
  t.volume = s_vol_0_15;
  portEXIT_CRITICAL(&s_track_mux);
  t.connected = a2dp_sink && a2dp_sink->is_connected();
  portENTER_CRITICAL(&s_track_mux);
  t.playing = t.connected && s_playing;
  portEXIT_CRITICAL(&s_track_mux);
  t.art_id = can_art_announced();

  const uint32_t now = millis();
  const bool changed = strncmp(text, s_can_text_sent, sizeof(text)) != 0;
  if (changed) {
    memcpy(s_can_text_sent, text, sizeof(text));
    s_can_text_serial = (uint8_t)((s_can_text_serial + 1) & 0x0F);
  }
  t.text_serial = s_can_text_serial;
  ElcCanFrame f;
  elc_can_encode_audio_transport(s_can_slot, t, f);
  s_can.send(f);
  if (changed || now - s_can_text_ms >= 1000u) {
    s_can_text_ms = now;
    ElcCanFrame chunks[ELC_CAN_AUDIO_TEXT_CHUNKS];
    elc_can_encode_audio_text(s_can_slot, s_can_text_serial, text, chunks);
    for (const ElcCanFrame &c : chunks) {
      s_can.send(c);
    }
  }
}

/** The loudness for KITT's voice box, 20 times a second while there is sound; three more frames of zeros end it. */
static void can_publish_levels() {
  static uint32_t s_n = 0;
  static uint8_t s_zeros = 3;
  ElcCanAudioLevels l;
  const uint32_t n = engine_levels(l.band, &l.call);
  if (n == s_n) return;
  s_n = n;
  if (l.band[0] | l.band[1] | l.band[2]) s_zeros = 0;
  else if (s_zeros >= 3) return;
  else s_zeros++;
  if (s_can.txFree() < 4) return;  // the next one is 50 ms away
  ElcCanFrame f;
  elc_can_encode_audio_levels(s_can_slot, l, f);
  s_can.send(f);
}

/** One phone text, only when the TX queue has room for all of it (it is repeated anyway). */
static bool can_send_phone_text(uint8_t kind, uint8_t serial, const char *text) {
  if (s_can.txFree() < ELC_CAN_PHONE_TEXT_CHUNKS + 1) return false;
  ElcCanFrame chunks[ELC_CAN_PHONE_TEXT_CHUNKS];
  elc_can_encode_phone_text(s_can_slot, kind, serial, text, chunks);
  for (const ElcCanFrame &c : chunks) s_can.send(c);
  return true;
}

/** Phone status on change and every second; texts and the pairing code on their schedules (can_bus.md, "Phone").
 *  Runs every loop pass: a change (a call ringing) goes out within milliseconds. */
static void can_publish_phone() {
  static uint32_t s_sent_changes = 0, s_status_ms = 0, s_caller_ms = 0, s_conn_ms = 0, s_pairname_ms = 0,
                  s_pairing_ms = 0, s_name_ms = 0;
  static uint8_t s_caller_serial = 0xFF, s_list_serial = 0xFF, s_name_next = 0, s_names_due = 0;
  const uint32_t now = millis();
  const uint32_t changes = phone_changes();
  const bool due = changes != s_sent_changes || now - s_status_ms >= 1000u;
  if (!due && now - s_name_ms < 100u) return;  // nothing new: look at the slower texts ten times a second
  PhoneState st;
  phone_get(&st);
  if (due) {
    ElcCanPhoneStatus s;
    s.flags = st.flags;
    s.call = st.call;
    s.call_s = st.call_s;
    s.signal = st.signal;
    s.battery = st.battery;
    s.caller_serial = st.caller_serial;
    s.list_serial = st.list_serial;
    s.paired = st.paired;
    s.connected_index = st.connected_index;
    s.call_volume = st.call_volume;
    ElcCanFrame f;
    elc_can_encode_phone_status(s_can_slot, s, f);
    if (s_can.send(f)) {
      s_sent_changes = changes;
      s_status_ms = now;
    }
  }
  if ((st.flags & (kPhonePairing | kPhoneConfirm)) && now - s_pairing_ms >= 500u) {
    ElcCanFrame f;
    elc_can_encode_phone_pairing(s_can_slot, (st.flags & kPhoneConfirm) ? st.passkey : 0, st.pair_left, f);
    if (s_can.send(f)) s_pairing_ms = now;
  }
  if (st.call != kCallIdle || st.caller_serial != s_caller_serial) {
    if ((st.caller_serial != s_caller_serial || now - s_caller_ms >= 1000u) &&
        can_send_phone_text(ELC_CAN_PHONE_TEXT_CALLER, st.caller_serial, st.caller)) {
      s_caller_serial = st.caller_serial;
      s_caller_ms = now;
    }
  }
  if ((st.flags & kPhoneConfirm) && now - s_pairname_ms >= 1000u &&
      can_send_phone_text(ELC_CAN_PHONE_TEXT_PAIRING, st.pairing_serial, st.pairing_name)) {
    s_pairname_ms = now;
  }
  if ((st.flags & kPhoneConnected) && now - s_conn_ms >= 2000u &&
      can_send_phone_text(ELC_CAN_PHONE_TEXT_CONNECTED, st.connected_serial, st.connected_name)) {
    s_conn_ms = now;
  }
  // Paired names: all of them right after the list changes (one per pass, as the queue allows), then one every 0.5 s.
  if (st.list_serial != s_list_serial) {
    s_list_serial = st.list_serial;
    s_name_next = 0;
    s_names_due = st.paired;
  }
  if (st.paired && (s_names_due || now - s_name_ms >= 500u)) {
    if (s_name_next >= st.paired) s_name_next = 0;
    if (can_send_phone_text((uint8_t)(ELC_CAN_PHONE_TEXT_PAIRED + s_name_next), st.list_serial, st.paired_name[s_name_next])) {
      s_name_next++;
      s_name_ms = now;
      if (s_names_due) s_names_due--;
    }
  } else if (!st.paired) {
    s_names_due = 0;
    s_name_ms = now;
  }
}
#endif

#if AUDIO_BRIDGE_CAN
/** A firmware image is arriving or being written: album art waits, so the loop keeps up with the bus. */
static bool fw_updating() {
  const ElcFwTarget *t = elc_fw_esp32_target();
  return t && t->active();
}
#endif

static const uint8_t kChimeBenchNode = 0x1F;  // `chime` plays as a service tool (as tools/cards_sim.py does)

/** Bench console: phone commands and status without the console board (`help`). */
static void serial_poll() {
  static char line[64];
  static size_t n = 0;
  while (elc_usb_available()) {  // the USB link keeps CAN records out of the text
    const char c = (char)elc_usb_read();
    if (c == '\r') continue;
    if (c != '\n') {
      if (n < sizeof(line) - 1) line[n++] = c;
      continue;
    }
    line[n] = '\0';
    n = 0;
#if AUDIO_BRIDGE_CAN
    {
      char r[400];
      if (elc_fw_esp32_command(line, r, sizeof(r))) {  // fw, fw good
        Serial.println(r);
        continue;
      }
    }
#endif
    char word[16] = {0}, rest[16] = {0};
    if (sscanf(line, "%15s %15s", word, rest) < 1) continue;
    const int num = atoi(rest);
    const bool on = strcmp(rest, "off") != 0 && strcmp(rest, "no") != 0 && strcmp(rest, "0") != 0 &&
                    strcmp(rest, "phone") != 0;
    bool ok = true;
    if (!strcmp(word, "phone")) {
      phone_print_status();
      continue;
    } else if (!strcmp(word, "boot")) {
      char b[128];
      boot_log_line(b, sizeof(b));
      Serial.println(b);
      continue;
    } else if (!strcmp(word, "events")) {
      if (!strcmp(rest, "clear")) {
        boot_log_clear_events();
      } else {
        boot_log_print_events();
      }
      continue;
    } else if (!strcmp(word, "audio")) {
      char a[320];
      engine_status(a, sizeof(a));
      Serial.println(a);
      Serial.printf("heap: internal %u free, %u lowest, %u largest block; PSRAM %u KB free\n",
                    (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL),
                    (unsigned)heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL),
                    (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL),
                    (unsigned)(heap_caps_get_free_size(MALLOC_CAP_SPIRAM) / 1024));
#if AUDIO_BRIDGE_CAN
      {
        const ElcCanStats &cs = s_can.stats();
        Serial.printf("CAN: %s, tx %lu ok, %lu failed, rx %lu, bus-off %lu, TEC %lu, REC %lu, stray TX interrupts %lu\n",
                      cs.running ? "running" : "not running", (unsigned long)cs.tx_ok, (unsigned long)cs.tx_fail,
                      (unsigned long)cs.rx, (unsigned long)cs.bus_off, (unsigned long)cs.tec, (unsigned long)cs.rec,
                      (unsigned long)cs.stray_tx_intr);
      }
      s_sink.describe(a, sizeof(a));
      Serial.println(a);
#endif
      continue;
#if AUDIO_BRIDGE_CAN
    } else if (!strcmp(word, "source")) {
      // as AUDIO_CMD SOURCE from a service tool
      const uint8_t code = !strcmp(rest, "radio") ? ELC_SRC_RADIO
                           : !strcmp(rest, "off") ? ELC_SRC_REQ_OFF : !strcmp(rest, "next") || !rest[0] ? 0
                                                                                               : ELC_SRC_BLUETOOTH;
      ElcChWriter w;
      elc_audio_encode(ElcAudioSource{s_chan.node(), code}, w);
      ElcChTransfer t;
      t.base = ELC_CH_AUDIO_CMD;
      t.src = kChimeBenchNode;
      t.data = w.data();
      t.len = w.size();
      s_sink.transfer(t, millis());
#endif
    } else if (!strcmp(word, "pair")) {
      ok = run_phone_command(kPhoneCmdPairing, rest[0] ? on : 1, 0, false);
    } else if (!strcmp(word, "confirm")) {
      ok = run_phone_command(kPhoneCmdConfirm, on, 0, false);
    } else if (!strcmp(word, "answer")) {
      ok = run_phone_command(kPhoneCmdAnswer, 0, 0, false);
    } else if (!strcmp(word, "end")) {
      ok = run_phone_command(kPhoneCmdEnd, 0, 0, false);
    } else if (!strcmp(word, "mute")) {
      ok = run_phone_command(kPhoneCmdMicMute, rest[0] ? on : 1, 0, false);
    } else if (!strcmp(word, "vol")) {
      ok = run_phone_command(kPhoneCmdCallVolume, (uint8_t)num, 0, false);
    } else if (!strcmp(word, "connect")) {
      ok = run_phone_command(kPhoneCmdConnect, (uint8_t)num, 0, false);
    } else if (!strcmp(word, "disconnect")) {
      ok = run_phone_command(kPhoneCmdDisconnect, 0, 0, false);
    } else if (!strcmp(word, "forget")) {
      ok = run_phone_command(kPhoneCmdForget, (uint8_t)num, 0, false);
    } else if (!strcmp(word, "redial")) {
      ok = run_phone_command(kPhoneCmdRedial, 0, 0, false);
    } else if (!strcmp(word, "voice")) {
      ok = run_phone_command(kPhoneCmdVoice, rest[0] ? on : 1, 0, false);
    } else if (!strcmp(word, "waiting")) {
      ok = run_phone_command(kPhoneCmdCallWaiting, (uint8_t)num, 0, false);
    } else if (!strcmp(word, "route")) {
      ok = run_phone_command(kPhoneCmdAudioRoute, strcmp(rest, "phone") != 0, 0, false);
    } else if (!strcmp(word, "chime")) {
      // chime 2|3|4 [repeat, 0 = until `chime stop`] | chime stop: as AUDIO_CMD PLAY at the alert's priority
      unsigned snd = 0, rep = 1;
      if (!strcmp(rest, "stop")) {
        chime_stop(kChimeBenchNode, kChimeAllOfNode);
      } else if (sscanf(line, "%*s %u %u", &snd, &rep) >= 1 && ChimeSynth::known((uint16_t)snd)) {
        ok = chime_play(kChimeBenchNode, (uint16_t)snd, (uint8_t)snd, 100, (uint8_t)rep);  // 2-4: advisory..warning
      } else {
        ok = false;
      }
    } else if (!strcmp(word, "play") || !strcmp(word, "next") || !strcmp(word, "prev")) {
      ok = run_phone_command(kPhoneCmdMedia, word[0] == 'n' ? 1 : (word[1] == 'r' ? 2 : 0), 0, false);
    } else {
      Serial.println("Commands: phone | pair [on|off] | confirm yes|no | answer | end | mute [on|off] | vol 0-15 |");
      Serial.println("  connect <n> | disconnect | forget <n> | redial | voice [on|off] | waiting 0|1|2 | route car|phone |");
      Serial.println("  play | next | prev | chime 2|3|4 [repeat] | chime stop | audio | boot | events [clear] |");
      Serial.println("  source bt|radio|off|next | fw [good]   (<n> = the index in `phone`)");
      continue;
    }
    Serial.println(ok ? "ok" : "not done (no phone, no call, or a bad index)");
  }
}

void setup() {
  boot_log_begin();  // the reset reason and the previous run's record, before anything can change them
  elc_usb_begin();  // Serial at 115200, with the USB CAN link (docs/protocols/usb_link.md)
  delay(200);
  Serial.println(F("esp32_audio_bridge: A2DP sink + AVRCP + hands-free (HFP) + CAN"));
  {
    char b[128];
    boot_log_line(b, sizeof(b));
    Serial.println(b);
  }
  Serial.printf("Audio: I2S -> external DAC (BCK=%d WS=%d DOUT=%d), mic ADC DIN=%d MCLK=%d\n", I2S_PIN_BCK, I2S_PIN_WS,
                I2S_PIN_DATA, I2S_PIN_DIN, I2S_PIN_MCLK);

  memset(s_track, 0, sizeof(s_track));
  memset(s_meta_artist, 0, sizeof(s_meta_artist));
  memset(s_meta_title, 0, sizeof(s_meta_title));
  memset(s_prev_track_for_elapsed, 0, sizeof(s_prev_track_for_elapsed));
  s_track_len = 0;
  s_elapsed_s = 0;
  s_duration_s = 0;
  s_vol_0_15 = 0;
  s_playing = false;
  anchor_position_unlocked(0);

  {
    EnginePins pins;
    pins.bck = I2S_PIN_BCK;
    pins.ws = I2S_PIN_WS;
    pins.dout = I2S_PIN_DATA;
    pins.din = I2S_PIN_DIN;
    pins.mclk = I2S_PIN_MCLK;
    pins.rear_dout = I2S_PIN_REAR_DOUT;
    pins.ret_din = I2S_PIN_RET_DIN;
    pins.rail_en = RAIL_ENABLE_PIN;
    pins.mic_right = MIC_RIGHT_CHANNEL != 0;
    engine_begin(pins);
    a2dp_input = new A2dpInStream();
  }
#if DAC_UNMUTE_PIN >= 0
  pinMode(DAC_UNMUTE_PIN, OUTPUT);  // the carrier's DACs stay soft-muted until the I2S clocks run
  digitalWrite(DAC_UNMUTE_PIN, HIGH);
#endif

  s_art = static_cast<uint8_t *>(art_alloc(kArtMax));  // PSRAM when the board has it
  a2dp_sink = new CoverArtSink(*a2dp_input);
  s_bridge_prefs.begin("bridge", false);
#if !AUDIO_BRIDGE_CAN
  // No sink without CAN: Bluetooth plays at the saved volume.
  s_vol_0_15 = s_bridge_prefs.getUChar("mvol", kMasterDefault);
  if (s_vol_0_15 > 15) s_vol_0_15 = kMasterDefault;
  engine_set_volume(s_vol_0_15);
  engine_set_music(Music::Bluetooth);
  chime_set_volume(kChimeVolDefault);
#endif
  a2dp_sink->set_volume_control(&s_novol);  // the engine applies the master volume
  a2dp_sink->set_avrc_metadata_attribute_mask(
      ESP_AVRC_MD_ATTR_TITLE | ESP_AVRC_MD_ATTR_ARTIST | ESP_AVRC_MD_ATTR_ALBUM |
      ESP_AVRC_MD_ATTR_TRACK_NUM | ESP_AVRC_MD_ATTR_NUM_TRACKS | ESP_AVRC_MD_ATTR_GENRE |
      ESP_AVRC_MD_ATTR_PLAYING_TIME | ESP_AVRC_MD_ATTR_COVER_ART);
  a2dp_sink->set_avrc_metadata_callback(avrc_metadata_callback);
  a2dp_sink->set_avrc_rn_playstatus_callback(avrc_play_status_cb);
  /* Default in library was 10s between position notifications — too coarse for a dash. */
  a2dp_sink->set_avrc_rn_play_pos_callback(avrc_play_pos_cb, 1);
  a2dp_sink->set_avrc_rn_volumechange(avrc_volume_cb);
  a2dp_sink->set_on_connection_state_changed(a2dp_connection_cb);
  a2dp_sink->set_auto_reconnect(true);
  phone_begin(a2dp_sink);
  /* Classic BT only: hand the BLE controller's memory back to the heap before the controller starts (the album-art
   * variants need ~37 KB while a phone is streaming). Must run before start(); it cannot be undone. */
  const uint32_t heap_before_ble = ESP.getFreeHeap();
  const esp_err_t ble_rel = esp_bt_controller_mem_release(ESP_BT_MODE_BLE);
  Serial.printf("BLE memory release: %s, +%d bytes heap\n", esp_err_to_name(ble_rel), (int)(ESP.getFreeHeap() - heap_before_ble));
  a2dp_sink->start(BT_DEVICE_NAME);
  phone_after_start();
#if AUDIO_BRIDGE_CAN
  can_begin();
#endif

  Serial.print(F("BT name: "));
  Serial.println(BT_DEVICE_NAME);
  Serial.printf("cover art buffer %s, heap %u bytes free, PSRAM %u KB free (%dpx art copy)\n", s_art ? "ok" : "FAILED",
                (unsigned)ESP.getFreeHeap(), (unsigned)(ESP.getFreePsram() / 1024), kArtSmallSide);
}

#if !AUDIO_BRIDGE_CAN
static void set_master_volume(uint8_t v_0_15) {
  engine_set_volume(v_0_15);
  portENTER_CRITICAL(&s_track_mux);
  s_vol_0_15 = v_0_15;
  portEXIT_CRITICAL(&s_track_mux);
  s_master_changed_ms = millis() ? millis() : 1;
}
#endif

/** Hold the phone's volume at full (and without the sink, save the master volume once it settles). */
static void volume_loop() {
  if (s_relock_phone && a2dp_sink && a2dp_sink->is_connected()) {
    s_relock_phone = false;
    a2dp_sink->set_volume(kPhoneLockedVolume);  // tells the phone (AVRCP); the output stays at the master volume
  }
#if !AUDIO_BRIDGE_CAN
  if (s_master_changed_ms && millis() - s_master_changed_ms > 2000u) {
    s_master_changed_ms = 0;
    s_bridge_prefs.putUChar("mvol", s_vol_0_15);
  }
#endif
}

void loop() {
  boot_log_tick(millis());
  link_down_poll();  // into the saved event history, CAN or not
  volume_loop();
#if AUDIO_BRIDGE_CAN
  // Drain CAN often (the bus carries ~100 sensor frames/s) and keep album art flowing; the rest runs
  // every 250 ms.
  s_can.poll();
  elc_fw_esp32_poll(millis(), s_can.running());  // restarts into a new image; keeps one that runs well
  {
    const ElcFwTarget *t = elc_fw_esp32_target();
    phone_hold(t && (t->active() || t->phase() == ElcFwTarget::Phase::Done));  // Done: it restarts in a moment
  }
  s_stream.tick(millis());
  s_sink.tick(millis());
  can_publish_phone();
  can_send_chimes_done();
  can_send_boot_log();
  can_send_link_log();
  if (!fw_updating()) {
    can_serve_art();
    can_publish_levels();
  }
  static uint32_t s_phone_ms = 0;
  if (millis() - s_phone_ms >= 50u) {
    s_phone_ms = millis();
    phone_loop();
    serial_poll();
  }
  // A new elapsed second goes out as it ticks, not up to 250 ms later, so the screens show it on time.
  portENTER_CRITICAL(&s_track_mux);
  const uint16_t el_before = s_elapsed_s;
  apply_elapsed_estimate_unlocked();
  const bool ticked = s_elapsed_s != el_before;
  portEXIT_CRITICAL(&s_track_mux);
  static uint32_t s_last_tick_ms = 0;
  if (millis() - s_last_tick_ms < 250u && !ticked) {
    delay(2);
    return;
  }
  s_last_tick_ms = millis();
#endif
  // The AVRCP play-status notification only fires on a change, so after a reboot mid-song it never comes: until the
  // phone has reported once, the A2DP stream stands in (audio flowing = playing). Once it has, its report wins: an
  // iPhone keeps the stream started for a while after a pause (longer when locked), so the stream would say
  // "playing" and the play / pause toggle would pause again instead of playing. The stream counts only when it starts
  // or stops, so a play / pause sent from the console isn't undone by a stream the phone keeps open.
  const bool streaming = a2dp_sink && a2dp_sink->get_audio_state() == ESP_A2D_AUDIO_STATE_STARTED;
  static bool s_was_streaming = false;
  portENTER_CRITICAL(&s_track_mux);
  if (!s_have_play_status && streaming != s_was_streaming) set_playing_unlocked(streaming);
  apply_elapsed_estimate_unlocked();
  portEXIT_CRITICAL(&s_track_mux);
  s_was_streaming = streaming;
  cover_art_poll();
#if AUDIO_BRIDGE_CAN
  if (!fw_updating()) art_make_small();  // the JPEG work would hold the loop
#endif
#if AUDIO_BRIDGE_SERIAL_METADATA
  serial_log_metadata_line();
#endif
#if AUDIO_BRIDGE_CAN
  can_publish();
#else
  phone_loop();
  serial_poll();
  delay(250);
#endif
}
