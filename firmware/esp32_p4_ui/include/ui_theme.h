#pragma once

#include <stdint.h>

#include <lvgl.h>

/**
 * Colours and fonts of the LVGL overlays (menu, call card) per cluster theme, so every overlay looks the same.
 * Theme numbering as on the cluster bus: 0 Classic, 1 Fallout, 2 Modern, 3 Hellfire, 4 Eighties, 5 Hunter, 6 Seventies.
 */
struct UiTheme {
  lv_color_t bg, text, dim, faint, accent, ink, surface, line, ok, bad;
  const lv_font_t *label, *title, *body, *sub;  // large, heading, body, caption
};

/** red: Hunter rigged for red (gauges_red()). */
UiTheme ui_theme(uint8_t theme, bool red = false);

/** The name people see: "60s" (Classic in the code), "Fallout", "Modern", "Hellfire", "80s", "Hunter", "70s"; unknown numbers are
 *  60s, as on the cluster bus. */
const char *ui_theme_name(uint8_t theme);
