// The in-between image for updating the center over CAN (env display-waveshare3c4-step, README "The in-between image").
//
// The center's second app slot ends past the 16 MB the chip can map, so only an image under 3,604,480 bytes starts from
// it, and the Doom build only fits the first slot. This image is the small one that goes into the second slot so the
// first is free again. It is the updater and nothing else: CAN, the channel node, the progress screen. No gauges, no
// sensors, no settings written. A failed display does not stop it: the update still gets through.

#include <Arduino.h>
#include <Arduino_GFX_Library.h>
#include <esp_ota_ops.h>

#include <chan_screen.h>
#include <display_setup.h>
#include <elc_can.h>
#include <elc_fonts.h>
#include <elc_fw_esp32.h>
#include <elc_usb_link.h>
#include <elc_watchdog.h>
#include <fw_overlay.h>
#include <p4_screen.h>

#include "display_role.h"

SET_LOOP_TASK_STACK_SIZE(24 * 1024);

static ElcCan s_can;
static bool s_screen = false;

/** In the first slot this image is no help: the next one would go to the second. */
static bool in_first_slot() {
  const esp_partition_t *run = esp_ota_get_running_partition();
  return run && run->subtype == ESP_PARTITION_SUBTYPE_APP_OTA_0;
}

static void label(const lv_font_t *font, uint32_t color, int dy, const char *text) {
  lv_obj_t *l = lv_label_create(p4_screen_ui_parent());
  lv_obj_set_style_text_font(l, font, 0);
  lv_obj_set_style_text_color(l, lv_color_hex(color), 0);
  lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
  lv_label_set_text(l, text);
  lv_obj_align(l, LV_ALIGN_CENTER, 0, dy);
}

void setup() {
  const uint8_t role = display_role_resolve();  // also puts the strap pin back to a plain input
  elc_usb_begin();
  delay(200);
  Serial.printf("display: in-between update image, %s screen\n", display_role_name(role));

  Arduino_GFX *panel = create_tsps_display();
  if (panel) {
    p4_screen_begin(panel, false);
    lv_obj_set_style_bg_color(lv_scr_act(), lv_color_black(), 0);
    label(&elc_b_28, 0xF2E6C8, -30, "Ready for the update");
    label(&elc_b_22, 0x9A948A, 30,
          in_first_slot() ? "Send the in-between\nimage once more" : "Step 1 of 2 is done.\nSend the new firmware.");
    s_screen = true;
  } else {
    Serial.println("display init failed; updates still work");
  }

  const bool ok = s_can.begin(ELC_CAN_TX_PIN, ELC_CAN_RX_PIN, display_role_can_node(role), ElcCanNodeType::Display);
  Serial.printf("CAN: %s\n", ok ? "up" : "off");
  chan_screen_begin(s_can, role);
  elc_fw_esp32_begin(chan_screen(), ELC_PRODUCT_DISPLAY, ELC_CAN_FW_VERSION);
  elc_loop_watchdog_begin();
}

static void console_poll() {
  static char line[64];
  static size_t n = 0;
  while (elc_usb_available()) {
    const char c = (char)elc_usb_read();
    if (c != '\n' && c != '\r') {
      if (n < sizeof(line) - 1) line[n++] = c;
      continue;
    }
    line[n] = '\0';
    n = 0;
    char reply[1024];
    if (!line[0] || display_role_command(line)) continue;
    if (elc_fw_esp32_command(line, reply, sizeof(reply)) || chan_screen_command(line, reply, sizeof(reply))) {
      Serial.println(reply);
    } else {
      Serial.println("in-between update image: fw, fw good, chan, role");
    }
  }
}

void loop() {
  const uint32_t now = millis();
  s_can.poll();
  chan_screen_poll(now);
  elc_fw_esp32_poll(now, s_can.running());  // keeps this image after 20 s with CAN up; restarts into the next one
  console_poll();
  if (s_screen) {
    static uint32_t s_frame_ms = 0;
    if (now - s_frame_ms >= 33) {
      s_frame_ms = now;
      elc_illumination_gpio_poll();
      fw_overlay_poll(elc_fw_esp32_target(), now);
      p4_screen_frame();
    }
  }
  delay(1);
}
