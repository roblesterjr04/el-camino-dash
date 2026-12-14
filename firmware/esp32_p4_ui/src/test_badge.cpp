#include "test_badge.h"

#include <elc_fonts.h>
#include <p4_screen.h>

void test_badge_poll(bool on) {
  static lv_obj_t *s_badge = nullptr;
  static bool s_on = false;
  if (!on) {
    if (s_on) lv_obj_add_flag(s_badge, LV_OBJ_FLAG_HIDDEN);
    s_on = false;
    return;
  }
  lv_obj_t *parent = p4_screen_ui_parent();
  if (!s_badge) {
    s_badge = lv_label_create(parent);
    lv_label_set_text(s_badge, "TEST DATA");
    lv_obj_set_style_text_font(s_badge, &elc_b_22, 0);
    lv_obj_set_style_text_color(s_badge, lv_color_black(), 0);
    lv_obj_set_style_bg_color(s_badge, lv_color_hex(0xE8A33A), 0);
    lv_obj_set_style_bg_opa(s_badge, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(s_badge, 8, 0);
    lv_obj_set_style_pad_hor(s_badge, 14, 0);
    lv_obj_set_style_pad_ver(s_badge, 5, 0);
    // the bottom edge: the one place no face has a needle, a number or a lamp
    lv_obj_align(s_badge, LV_ALIGN_CENTER, 0, lv_obj_get_height(parent) * 455 / 1000);
  }
  if (!s_on) lv_obj_clear_flag(s_badge, LV_OBJ_FLAG_HIDDEN);
  s_on = true;
  // a face or menu made since then would cover it
  if (lv_obj_get_index(s_badge) != (int32_t)lv_obj_get_child_cnt(parent) - 1) lv_obj_move_foreground(s_badge);
}
