#include "panel_color.h"

#include <Preferences.h>

#include <elc_fonts.h>
#include <p4_screen.h>

namespace {

constexpr uint32_t kPictureMs = 5000;  // the tool asks again every second
const char *const kNames[3] = {"LEFT", "CENTER", "RIGHT"};

uint8_t s_screen = ELC_CAN_SCREEN_LEFT;
bool (*s_send)(const ElcCanFrame &f) = nullptr;
uint8_t s_saved[3] = {255, 255, 255};
uint32_t s_until_ms = 0;  // 0 = no test picture
lv_obj_t *s_pic = nullptr, *s_lbl = nullptr;

void load() {
  Preferences p;
  if (!p.begin("panel", true)) return;  // nothing saved yet
  uint8_t v[3];
  if (p.getBytesLength("rgb") == sizeof(v) && p.getBytes("rgb", v, sizeof(v)) == sizeof(v) && p4_screen_set_color(v[0], v[1], v[2])) {
    memcpy(s_saved, v, sizeof(v));
  }
  p.end();
}

void save(const ColorGain &c) {
  const uint8_t v[3] = {c.r(), c.g(), c.b()};
  if (!memcmp(v, s_saved, sizeof(v))) return;
  Preferences p;
  if (!p.begin("panel", false)) return;
  if (p.putBytes("rgb", v, sizeof(v)) == sizeof(v)) memcpy(s_saved, v, sizeof(v));
  p.end();
}

void reply() {
  const ColorGain &c = p4_screen_color();
  const P4ScreenStats st = p4_screen_stats();
  ElcCanScreenColorState s;
  s.screen = s_screen;
  s.r = c.r();
  s.g = c.g();
  s.b = c.b();
  if (c.r() == s_saved[0] && c.g() == s_saved[1] && c.b() == s_saved[2]) s.flags |= ELC_CAN_COLOR_SAVE;
  if (s_until_ms) s.flags |= ELC_CAN_COLOR_PICTURE;
  s.fps = (uint8_t)(st.fps > 255 ? 255 : st.fps);
  s.copy_10us = (uint16_t)(st.copy_ms * 100.0f > 65535.0f ? 65535.0f : st.copy_ms * 100.0f);
  ElcCanFrame f;
  elc_can_encode_screen_color_state(s, f);
  if (s_send) s_send(f);
}

void build() {
  lv_obj_t *parent = p4_screen_ui_parent();
  const lv_coord_t w = lv_obj_get_width(parent), h = lv_obj_get_height(parent);
  s_pic = lv_obj_create(parent);
  lv_obj_remove_style_all(s_pic);
  lv_obj_set_size(s_pic, w, h);
  lv_obj_set_style_bg_color(s_pic, lv_color_black(), 0);
  lv_obj_set_style_bg_opa(s_pic, LV_OPA_COVER, 0);
  static const struct {
    uint32_t color;
    int y0, y1;  // thousandths of the height
  } kBands[] = {{0xC0C0C0, 0, 200}, {0xFFFFFF, 200, 560}, {0x808080, 560, 720}, {0x404040, 720, 840}};
  for (const auto &b : kBands) {
    lv_obj_t *o = lv_obj_create(s_pic);
    lv_obj_remove_style_all(o);
    lv_obj_set_pos(o, 0, (lv_coord_t)(h * b.y0 / 1000));
    lv_obj_set_size(o, w, (lv_coord_t)(h * b.y1 / 1000 - h * b.y0 / 1000));
    lv_obj_set_style_bg_color(o, lv_color_hex(b.color), 0);
    lv_obj_set_style_bg_opa(o, LV_OPA_COVER, 0);
  }
  s_lbl = lv_label_create(s_pic);
  lv_obj_set_style_text_font(s_lbl, &elc_b_22, 0);
  lv_obj_set_style_text_color(s_lbl, lv_color_white(), 0);
  lv_obj_align(s_lbl, LV_ALIGN_CENTER, 0, h * 390 / 1000);
}

}  // namespace

void panel_color_begin(uint8_t screen, bool (*send)(const ElcCanFrame &f)) {
  s_screen = screen;
  s_send = send;
  load();
}

bool panel_color_frame(const ElcCanFrame &f) {
  ElcCanScreenColor c;
  if (!elc_can_decode_screen_color(f, c)) return false;
  if (c.screen != s_screen && c.screen != ELC_CAN_SCREEN_ALL) return true;
  if (c.flags & ELC_CAN_COLOR_SET) p4_screen_set_color(c.r, c.g, c.b);  // refuses what is too dark
  if (c.flags & ELC_CAN_COLOR_SAVE) save(p4_screen_color());
  s_until_ms = 0;
  if (c.flags & ELC_CAN_COLOR_PICTURE) {
    s_until_ms = millis() + kPictureMs;
    if (!s_until_ms) s_until_ms = 1;
  }
  reply();
  return true;
}

void panel_color_poll(uint32_t now_ms) {
  if (s_until_ms && (int32_t)(now_ms - s_until_ms) >= 0) s_until_ms = 0;
  if (!s_until_ms) {
    if (s_pic) {
      lv_obj_del(s_pic);
      s_pic = s_lbl = nullptr;
    }
    return;
  }
  if (!s_pic) build();
  const ColorGain &c = p4_screen_color();
  char t[40];
  snprintf(t, sizeof(t), "%s %d %d %d", kNames[s_screen < 3 ? s_screen : 0], (c.r() * 100 + 127) / 255, (c.g() * 100 + 127) / 255,
           (c.b() * 100 + 127) / 255);
  if (strcmp(lv_label_get_text(s_lbl), t)) lv_label_set_text(s_lbl, t);
  // Anything that keeps itself on top (an update arriving) goes over this again in its own poll.
  lv_obj_t *parent = p4_screen_ui_parent();
  if (lv_obj_get_index(s_pic) != (int32_t)lv_obj_get_child_cnt(parent) - 1) lv_obj_move_foreground(s_pic);
}
