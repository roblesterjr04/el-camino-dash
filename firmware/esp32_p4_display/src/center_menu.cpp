#include "center_menu.h"

#include <Arduino.h>
#include <stdio.h>
#include <string.h>

#include <cluster_i2c.h>
#include <display_setup.h>
#include <elc_can_ids.h>
#include <menu_can.h>
#include <sensor_link.h>
#include <ui_menu.h>
#include <ui_theme.h>

#include "center_audio_link.h"
#include "center_camera.h"
#include "center_can.h"
#include "center_gps.h"
#include "center_ui.h"

namespace {

Preferences *s_prefs = nullptr;
uint8_t s_level = 100;
bool s_follow = true;

// ---- settings
uint8_t h_theme() { return (uint8_t)center_ui_cluster_theme(); }
void h_set_theme(uint8_t t) { center_ui_set_theme(cluster_theme_from_reg(t)); }
uint8_t h_center_view() { return (uint8_t)center_ui_view_mode(); }
void h_set_center_view(uint8_t v) { center_ui_set_view((CenterViewMode)(v > 3 ? 0 : v)); }
bool h_dim() { return s_follow; }

// ---- Service
void h_service_row(int row, char *b, size_t n, int *level) {
  const SensorLink &L = center_sensor_link();
  const bool fr = L.fresh();
  switch (row) {
    case 0:
      if (fr) {
        snprintf(b, n, "%s%lu frames/s", L.demo() ? "Demo \xC2\xB7 " : "", (unsigned long)L.framesPerSec());
      } else {
        snprintf(b, n, "No data");
      }
      *level = fr ? 0 : 2;
      break;
    case 1: {
      const bool odo = fr && L.last().has_odometer;
      if (odo) {
        snprintf(b, n, "%.1f mi", (double)L.last().odometer_tenths_mile * 0.1);
      } else {
        snprintf(b, n, "%s", fr ? "Unknown (FRAM)" : "\xE2\x80\x94");
      }
      *level = odo ? 0 : (fr ? 2 : 1);
      break;
    }
    case 2: {
      // Fault word bits from sensor_pack.ino (docs/protocols/sensor_uart.md).
      static const char *const kFault[16] = {"Fuel open", "Fuel short", "Temp open", "Temp short", "Oil open",
                                             "Oil short", "Volt open", "Volt high", "No speed", "No coil",
                                             "Alt stuck", "Fuel pwr", "Temp pwr", "Oil pwr", "Volt pwr", "Odo store"};
      const uint16_t f = fr ? L.last().faults : 0;
      b[0] = '\0';
      for (int bit = 0; bit < 16; bit++) {
        if (f & (1u << bit)) {
          if (b[0]) strncat(b, ", ", n - strlen(b) - 1);
          strncat(b, kFault[bit], n - strlen(b) - 1);
        }
      }
      if (!f) snprintf(b, n, "None");
      *level = f ? ((f & (1u << 15)) ? 2 : 1) : 0;
      break;
    }
    case 3: {
      const bool fix = center_gps_have_position_fix();
      const uint32_t gb = center_gps_last_uart_byte_ms();
      const bool card = center_gps_card_heard();  // the GPS card on CAN; else the UART receiver
      snprintf(b, n, "%s", fix ? "Fix" : (card || (gb && millis() - gb < 3000) ? "No fix" : "No data"));
      *level = fix ? 0 : (card || gb ? 1 : 2);
      break;
    }
    case 4: {
      const bool au = center_audio_link_ok();
      snprintf(b, n, "%s", au ? "Connected" : "No response");
      *level = au ? 0 : 1;
      break;
    }
    case 7:
      snprintf(b, n, "This screen");
      *level = 0;
      break;
    default: {
      // The other screens: CAN heartbeat in the car, I2C ACK on a bench without transceivers.
      const bool left = row == 5;
      const bool can = center_can_node_alive(left ? ELC_CAN_NODE_SPEEDO : ELC_CAN_NODE_TSPS);
      const bool i2c = cluster_i2c_last_ack(left ? CLUSTER_I2C_ADDR_SPEEDO : CLUSTER_I2C_ADDR_TSPS);
      snprintf(b, n, "%s", can ? "On CAN" : (i2c ? "I2C ACK" : "No reply"));
      *level = (can || i2c) ? 0 : 1;
      break;
    }
  }
}

bool h_demo() { return center_sensor_link().demo(); }

// ---- the console (menu_can)
bool m_is_interface() { return center_ui_interface_screen() == ELC_CAN_SCREEN_CENTER; }
bool m_may_open() { return !center_camera_showing(); }

UiMenuHost make_host() {
  UiMenuHost h;
  h.self_screen = kUiScreenCenter;
  h.theme = h_theme;
  h.set_theme = h_set_theme;
  h.red_mode = center_ui_red_mode;
  h.set_red_mode = center_ui_set_red_mode;
  h.center_view = h_center_view;
  h.set_center_view = h_set_center_view;
  h.interface_screen = center_ui_interface_screen;
  h.set_interface_screen = center_ui_set_interface_screen;
  h.media_screen = center_ui_media_screen;
  h.set_media_screen = center_ui_set_media_screen;
  h.media_shown = center_ui_media_shown;
  h.show_media = center_ui_show_media;
  h.brightness = center_menu_brightness;
  h.dim_with_lights = h_dim;
  h.set_brightness = center_menu_set_brightness;
  h.service_row = h_service_row;
  h.demo = h_demo;
  h.set_demo = center_set_demo;
  h.time = center_ui_time;
  h.set_time_zone = center_ui_set_time_zone;
  h.open_center_page = center_menu_open_center_page;
  return h;
}

UiMenuHost s_host;

}  // namespace

void center_menu_begin(Preferences *prefs) {
  s_prefs = prefs;
  if (prefs) {
    s_level = prefs->getUChar("bright", 100);
    s_follow = prefs->getBool("bfollow", true);
  }
  if (s_level < 10 || s_level > 100) s_level = 100;
  elc_backlight_set_user(s_level, s_follow);
  s_host = make_host();
  ui_menu_begin(&s_host);
  MenuCanConfig mc;
  mc.self_screen = ELC_CAN_SCREEN_CENTER;
  mc.send = center_can_send;
  mc.is_interface = m_is_interface;
  mc.may_open = m_may_open;
  mc.before_open = center_ui_leave_fullscreen;
  menu_can_begin(mc);
}

uint8_t center_menu_brightness() { return s_level; }
bool center_menu_dim_with_lights() { return s_follow; }

void center_menu_set_brightness(uint8_t level, bool follow_lights, bool save) {
  s_level = level < 10 ? 10 : (level > 100 ? 100 : level);
  s_follow = follow_lights;
  elc_backlight_set_user(s_level, s_follow);
  if (save && s_prefs) {
    s_prefs->putUChar("bright", s_level);
    s_prefs->putBool("bfollow", s_follow);
    center_ui_sync_cluster_bus();  // the other screens follow the center's brightness
  }
}

void center_menu_open_center_page(uint8_t which) {
  switch (which) {
    // 1 reserved (was Wi-Fi)
    case 2: center_ui_open_legacy_page(CenterLegacyPage::SensorLog); break;
    case 3: center_ui_open_legacy_page(CenterLegacyPage::GpsDiag); break;
    case 4:  // older side screens asked for the legacy phone page: the menu's Phone page replaces it
      center_ui_leave_fullscreen();
      center_menu_open(CenterMenuPage::Phone);
      break;
    default: break;
  }
}

void center_menu_open(CenterMenuPage page) { ui_menu_open((UiMenuPage)(uint8_t)page); }

void center_menu_close() { ui_menu_close(); }

void center_menu_loop() {
  menu_can_poll(millis());
}

bool center_menu_is_open() { return ui_menu_is_open(); }

void center_menu_rotate(int steps) { ui_menu_rotate(steps); }

void center_menu_press() { ui_menu_press(); }

void center_menu_hold_feedback(uint32_t held_ms, bool active) {
  if (!active || held_ms < 350) {
    ui_menu_hold_feedback(false, 0, nullptr);
    return;
  }
  const char *next = ui_theme_name((uint8_t)center_ui_next_theme(center_ui_cluster_theme()));
  static char buf[64];
  if (held_ms < 3000) {
    ui_menu_hold_feedback(true, (int32_t)(held_ms * 1000 / 3000), "Keep holding: next view");
  } else if (held_ms < 10000) {
    snprintf(buf, sizeof(buf), "Release: next view \xC2\xB7 hold: %s", next);
    ui_menu_hold_feedback(true, (int32_t)((held_ms - 3000) * 1000 / 7000), buf);
  } else {
    snprintf(buf, sizeof(buf), "Release: switch to %s", next);
    ui_menu_hold_feedback(true, 1000, buf);
  }
}
