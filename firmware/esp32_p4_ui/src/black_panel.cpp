#include "black_panel.h"

#include <display_setup.h>
#include <elc_fonts.h>
#include <math.h>
#include <p4_screen.h>
#include <stdio.h>

namespace {

lv_obj_t *s_panel = nullptr, *s_speed = nullptr, *s_unit = nullptr;
bool s_visible = false;
int s_shown_mph = -2;        // -1 = no reading shown ("—"), -2 = nothing yet
int s_shown_theme = -1;
bool s_shown_speed = false;
int16_t s_level = -1;

void build() {
  lv_obj_t *parent = p4_screen_ui_parent();
  const int w = lv_obj_get_width(parent), h = lv_obj_get_height(parent);
  s_panel = lv_obj_create(parent);
  lv_obj_remove_style_all(s_panel);
  lv_obj_set_size(s_panel, w, h);
  lv_obj_set_style_bg_color(s_panel, lv_color_black(), 0);
  lv_obj_set_style_bg_opa(s_panel, LV_OPA_COVER, 0);
  lv_obj_clear_flag(s_panel, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_add_flag(s_panel, LV_OBJ_FLAG_CLICKABLE);  // swallow touches meant for the menu or the call card underneath
  lv_obj_add_flag(s_panel, LV_OBJ_FLAG_HIDDEN);
  s_speed = lv_label_create(s_panel);
  lv_obj_set_style_text_align(s_speed, LV_TEXT_ALIGN_CENTER, 0);
  s_unit = lv_label_create(s_panel);
  lv_label_set_text(s_unit, "MPH");
}

/** The speed in the theme's big digits and colour (the faces' own readout fonts). */
void style(GaugeTheme theme, int size) {
  const lv_font_t *big = &elc_sa_180d, *small = &elc_sm_28;
  lv_color_t c = lv_color_hex(0xE9EEF2);  // Modern: the face's white
  if (theme == GaugeTheme::Classic) {
    big = &elc_sa_180d;
    small = &elc_b_28;
    c = lv_color_hex(0xF2E6C8);  // cream numerals
  } else if (theme == GaugeTheme::Fallout) {
    big = &elc_vt_220d;
    small = &elc_vt_36;
    c = lv_color_hex(0x3CF06A);  // phosphor green
  }
  lv_obj_set_style_text_font(s_speed, big, 0);
  lv_obj_set_style_text_color(s_speed, c, 0);
  lv_obj_set_style_text_font(s_unit, small, 0);
  lv_obj_set_style_text_color(s_unit, c, 0);
  lv_obj_set_style_text_opa(s_unit, LV_OPA_70, 0);
  lv_obj_align(s_speed, LV_ALIGN_CENTER, 0, -size / 40);
  lv_obj_align_to(s_unit, s_speed, LV_ALIGN_OUT_BOTTOM_MID, 0, 0);
}

void show(bool on) {
  if (!s_panel || on == s_visible) return;
  s_visible = on;
  if (on) {
    lv_obj_clear_flag(s_panel, LV_OBJ_FLAG_HIDDEN);
    lv_obj_move_foreground(s_panel);
  } else {
    lv_obj_add_flag(s_panel, LV_OBJ_FLAG_HIDDEN);
  }
}

}  // namespace

bool black_panel_poll(bool on, bool speed, int16_t level, GaugeTheme theme, bool fresh, float mph) {
  const int16_t want = on ? (level < 0 ? 0 : level) : -1;
  if (want != s_level) {
    s_level = want;
    elc_backlight_override(want);
  }
  if (!on) {
    show(false);
    return false;
  }
  if (!s_panel) build();
  show(true);  // to the front as it shows: over a call card or a menu made since
  if (speed != s_shown_speed) {
    s_shown_speed = speed;
    if (speed) {
      lv_obj_clear_flag(s_speed, LV_OBJ_FLAG_HIDDEN);
      lv_obj_clear_flag(s_unit, LV_OBJ_FLAG_HIDDEN);
    } else {
      lv_obj_add_flag(s_speed, LV_OBJ_FLAG_HIDDEN);
      lv_obj_add_flag(s_unit, LV_OBJ_FLAG_HIDDEN);
    }
  }
  if (!speed) return true;
  const int v = fresh ? (int)lroundf(mph < 0 ? 0 : mph) : -1;
  if ((int)theme != s_shown_theme || v != s_shown_mph) {
    if (v != s_shown_mph) {
      char b[8];
      if (v < 0) {
        snprintf(b, sizeof(b), "\xE2\x80\x94");  // no reading: an em dash
      } else {
        snprintf(b, sizeof(b), "%d", v > 999 ? 999 : v);
      }
      lv_label_set_text(s_speed, b);
    }
    s_shown_mph = v;
    s_shown_theme = (int)theme;
    lv_obj_t *parent = p4_screen_ui_parent();
    const int w = lv_obj_get_width(parent), h = lv_obj_get_height(parent);
    style(theme, w < h ? w : h);  // re-aligns, so the unit stays under the number as its width changes
  }
  return true;
}
