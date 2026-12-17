// The painter runs per pixel: always build it optimised, even in -Os firmware builds.
#pragma GCC optimize("O3", "fast-math")

#include "widgets.h"

#include <stdio.h>
#include <string.h>

#include <initializer_list>

namespace gauge {

namespace {
void shape_draw_cb(lv_event_t *e) {
  auto *sh = static_cast<Shape *>(lv_event_get_user_data(e));
  LvSurface s = LvSurface::from_event(e);
  // Parts draw as if the face sat at the screen's origin: follow it while it is shaken.
  const int dx = sh->obj->coords.x1, dy = sh->obj->coords.y1;
  s.ax -= dx;
  s.clip_x0 -= dx;
  s.clip_x1 -= dx;
  s.ay -= dy;
  s.clip_y0 -= dy;
  s.clip_y1 -= dy;
  sh->draw(s);
}
}  // namespace

void Shape::attach(lv_obj_t *parent) {
  obj = lv_obj_create(parent);
  lv_obj_remove_style_all(obj);
  lv_obj_set_pos(obj, 0, 0);
  lv_obj_set_size(obj, LV_PCT(100), LV_PCT(100));
  lv_obj_clear_flag(obj, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_clear_flag(obj, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_add_event_cb(obj, shape_draw_cb, LV_EVENT_DRAW_MAIN, this);
}

void Shape::invalidate(Box b) {
  if (!obj) {
    return;
  }
  lv_area_t a;
  a.x1 = (lv_coord_t)floorf(b.x0) - 1;
  a.y1 = (lv_coord_t)floorf(b.y0) - 1;
  a.x2 = (lv_coord_t)ceilf(b.x1) + 1;
  a.y2 = (lv_coord_t)ceilf(b.y1) + 1;
  lv_area_move(&a, obj->coords.x1, obj->coords.y1);
  lv_obj_invalidate_area(obj, &a);
}

// ---------------------------------------------------------------- Needle

namespace {
constexpr float kShadowDx = 3.0f, kShadowDy = 5.0f, kShadowBlur = 6.0f;
}

Box Needle::bbox(float at) const {
  const float ux = sinf(rad(at)), uy = -cosf(rad(at));
  const float r_in = style == NeedleStyle::Pointer ? r_start : -tail;
  const float x0 = cx + ux * r_in, y0 = cy + uy * r_in;
  const float x1 = cx + ux * len, y1 = cy + uy * len;
  const float m = fmaxf(w_base, w_tip) * 0.5f + 2.0f;
  Box b = box_seg(x0, y0, x1, y1, m);
  if (style != NeedleStyle::Line) {
    Box sb = b;
    sb.x0 += kShadowDx;
    sb.x1 += kShadowDx;
    sb.y0 += kShadowDy;
    sb.y1 += kShadowDy;
    b = box_union(b, box_grow(sb, kShadowBlur));
  }
  return b;
}

void Needle::set(float new_psi) {
  if (fabsf(new_psi - psi) < 0.04f) {
    return;
  }
  invalidate(bbox(psi));
  psi = new_psi;
  invalidate(bbox(psi));
}

void Needle::draw(LvSurface &s) {
  const float ux = sinf(rad(psi)), uy = -cosf(rad(psi));
  const float r_in = style == NeedleStyle::Pointer ? r_start : -tail;
  const float ax = cx + ux * r_in, ay = cy + uy * r_in;
  const float bx = cx + ux * len, by = cy + uy * len;
  const float ra = w_base * 0.5f, rb = w_tip * 0.5f;

  if (style == NeedleStyle::Line) {
    seg(s, ax, ay, bx, by, w_base, color);
    return;
  }
  // Soft shadow on the dial.
  const float sax = ax + kShadowDx, say = ay + kShadowDy, sbx = bx + kShadowDx, sby = by + kShadowDy;
  fill_along(s, sax, say, sbx, sby, fmaxf(ra, rb) + kShadowBlur, [&](float x, float y, Rgb &o) {
    const float d = sd_uneven_capsule(x, y, sax, say, ra, sbx, sby, rb);
    o = Rgb{0, 0, 0};
    return 0.45f * (1.0f - smooth(-2.0f, kShadowBlur, d));
  });
  // Blade: darker edges, a bright spine down the middle.
  const Rgb hi = style == NeedleStyle::Hand ? hex(0xffffff) : mix(color, hex(0xffd2c8), 0.55f);
  const Rgb lo = mul(color, 0.62f);
  fill_along(s, ax, ay, bx, by, fmaxf(ra, rb), [&](float x, float y, Rgb &o) {
    const float d = sd_uneven_capsule(x, y, ax, ay, ra, bx, by, rb);
    const float a = cover(d);
    if (a <= 0) {
      return 0.0f;
    }
    // across: 0 on the spine, 1 at the edge
    const float along = clampf(((x - ax) * ux + (y - ay) * uy) / fmaxf(len - r_in, 1.0f), 0.0f, 1.0f);
    const float hw = lerpf(ra, rb, along);
    const float across = clampf(fabsf(-(x - ax) * uy + (y - ay) * ux) / fmaxf(hw, 0.5f), 0.0f, 1.0f);
    const float sp = 1.0f - across, spine = sp * sp * sp;
    o = mix(mix(color, lo, across * across), hi, spine * 0.55f);
    return a;
  });
}

// ---------------------------------------------------------------- Hub

void Hub::draw(LvSurface &s) {
  // Shadow ring, then the ball.
  fill_annulus(s, box_circle(cx + 2, cy + 3, r + 6), cx + 2, cy + 3, r - 3, r + 5, [&](float x, float y, Rgb &o) {
    o = Rgb{0, 0, 0};
    return 0.5f * (1.0f - smooth(-2.0f, 5.0f, sd_circle(x, y, cx + 2, cy + 3, r)));
  });
  disc_shaded(s, cx, cy, r, [&](float x, float y) {
    const Rgb c = chrome_sphere(x, y, cx, cy, r);
    return Rgb{c.r * light.r / 255.0f, c.g * light.g / 255.0f, c.b * light.b / 255.0f};
  });
  if (screw_slot) {
    const float ux = cosf(rad(28)), uy = sinf(rad(28));
    bar(s, cx - ux * r * 0.8f, cy - uy * r * 0.8f, cx + ux * r * 0.8f, cy + uy * r * 0.8f, fmaxf(r * 0.22f, 1.5f),
        hex(0x202326), 0.85f);
  }
}

// ---------------------------------------------------------------- ArcFill

float ArcFill::end_psi(float f) const {
  return from_end ? psi1 - (psi1 - psi0) * f : psi0 + (psi1 - psi0) * f;
}

Box ArcFill::span_box(float fa, float fb) const {
  float a = end_psi(fa), b = end_psi(fb);
  if (a > b) {
    const float t = a;
    a = b;
    b = t;
  }
  return box_grow(box_arc_band(cx, cy, r - width * 0.5f, r + width * 0.5f, a - 0.5f, b + 0.5f), width * 0.6f + 2);
}

void ArcFill::set(float f) {
  f = clampf(f, 0.0f, 1.0f);
  if (fabsf((f - frac) * (psi1 - psi0)) < 0.05f) {
    return;
  }
  invalidate(span_box(frac, f));
  frac = f;
}

void ArcFill::set_override(bool on, Rgb c) {
  if (on == use_override && (!on || (c.r == override_c.r && c.g == override_c.g && c.b == override_c.b))) {
    return;
  }
  use_override = on;
  override_c = c;
  invalidate(span_box(0, frac));
}

void ArcFill::draw(LvSurface &s) {
  const float e = end_psi(frac);
  const float a = from_end ? e : psi0, b = from_end ? psi1 : e;
  if (b - a < 0.05f) {
    return;
  }
  const float r0 = r - width * 0.5f, r1 = r + width * 0.5f;
  const float span = psi1 - psi0;
  arc_band_shaded(s, cx, cy, r0, r1, a, b, round_caps, [&](float x, float y) {
    if (use_override) {
      return override_c;
    }
    float t = (wrap180(angle_of(x, y, cx, cy) - psi0 - 180.0f) + 180.0f) / span;  // 0 at psi0
    return mix(c0, c1, clampf(t, 0.0f, 1.0f));
  });
  if (tip) {
    const float tx = polar_x(cx, r, e), ty = polar_y(cy, r, e);
    disc(s, tx, ty, width * 0.32f, hex(0xffffff));
  }
}

// ---------------------------------------------------------------- Lamp

void Lamp::set(bool v) {
  if (v == lit) {
    return;
  }
  lit = v;
  invalidate(box_arc_band(cx, cy, r0, r1, psi0, psi1));
}

void Lamp::draw(LvSurface &s) {
  const float rm = (r0 + r1) * 0.5f, hw = (r1 - r0) * 0.5f;
  arc_band_shaded(s, cx, cy, r0, r1, psi0, psi1, false, [&](float x, float y) {
    const float t = clampf(fabsf(vlen(x - cx, y - cy) - rm) / hw, 0.0f, 1.0f);
    if (!lit) {
      return mix(off, mul(off, 0.6f), t);
    }
    return mix(mix(on, hex(0xffffff), 0.35f * (1.0f - t) * (1.0f - t)), mul(on, 0.7f), t * t);
  });
}

// ---------------------------------------------------------------- Blocks

Blocks::Item *Blocks::push() {
  if (!items_) items_ = new Item[64];
  return &items_[n_ < 63 ? n_++ : 63];
}

void Blocks::add_rect(float x, float y, float w, float h, Rgb c) {
  *push() = Item{Box{x, y, x + w, y + h}, false, {x, y, w, h, 0, 0}, c};
}

void Blocks::add_arc(float cx, float cy, float r0, float r1, float psi0, float psi1, Rgb c) {
  Item *i = push();
  *i = Item{Box{0, 0, 0, 0}, true, {cx, cy, r0, r1, psi0, psi1}, c};
  Box b{1e6f, 1e6f, -1e6f, -1e6f};  // the corners: these spans are a few degrees
  for (float r : {r0, r1}) {
    for (float a : {psi0, (psi0 + psi1) * 0.5f, psi1}) b = box_union(b, box_circle(polar_x(cx, r, a), polar_y(cy, r, a), 0));
  }
  i->box = box_grow(b, 1);
}

void Blocks::set(uint64_t lit, uint64_t alt) {
  alt &= lit;
  const uint64_t ch = (lit ^ lit_) | (alt ^ alt_);
  lit_ = lit;
  alt_ = alt;
  for (int i = 0; ch && i < n_; i++) {
    if (ch >> i & 1) invalidate(items_[i].box);
  }
}

void Blocks::draw(LvSurface &s) {
  for (int i = 0; i < n_; i++) {
    const Item &it = items_[i];
    if (!(lit_ >> i & 1) || it.box.x1 < (float)s.clip_x0 || it.box.y1 < (float)s.clip_y0 || it.box.x0 > (float)s.clip_x1 ||
        it.box.y0 > (float)s.clip_y1) {
      continue;
    }
    paint_one(s, it, alt_ >> i & 1 ? alarm : it.c);
  }
}

// ---------------------------------------------------------------- CompassCard

void CompassCard::set(float deg, bool valid) {
  const float q = valid ? floorf(deg * 2.0f + 0.5f) * 0.5f : 0.0f;  // half-degree steps
  if (q == deg_ && valid == valid_) return;
  deg_ = q;
  valid_ = valid;
  if (!degrees) {
    invalidate(box_circle(cx, cy, r_out));
    return;
  }
  for (int i = 0; i < 12; i++) {  // the ring in pieces: what is inside it stays as it is
    invalidate(box_arc_band(cx, cy, r_text - 26.0f * k, r_out, (float)i * 30.0f, (float)i * 30.0f + 30.0f));
  }
}

void CompassCard::draw(LvSurface &s) {
  const Rgb c = valid_ ? ink : dead, cn = valid_ ? north : dead;
  const int step = degrees ? 5 : 15;
  for (int d = 0; d < 360; d += step) {
    const float a = (float)d - deg_;
    const bool big = d % (degrees ? 30 : 45) == 0;
    const float len = degrees ? (big ? 32.0f : d % 10 == 0 ? 22.0f : 12.0f) : (big ? 14.0f : 10.0f);
    const float tw = degrees ? (big ? 6.0f : 3.0f) : (big ? 3.0f : 2.0f);
    tick(s, cx, cy, a, r_out - len * k, r_out, tw * k, d == 0 ? cn : c);
  }
  static const char *const kPoints[4] = {"N", "E", "S", "W"};
  for (int d = 0; d < 360; d += degrees ? 30 : 90) {
    char b[12];
    snprintf(b, sizeof(b), "%03d", d);
    text(s, font, degrees ? b : kPoints[d / 90], polar_x(cx, r_text, (float)d - deg_), polar_y(cy, r_text, (float)d - deg_),
         Align::Center, d == 0 ? cn : c);
  }
}

// ---------------------------------------------------------------- Drums

void Drums::place(const Geo &g, float cx_, float y_, float w_, float h_) {
  k = g.s;
  cx = g.X(cx_);
  y = g.Y(y_);
  w = g.L(w_);
  h = g.L(h_);
}

void Drums::set(const char *s) {
  if (strcmp(s, s_) == 0) return;
  const size_t n = strlen(s), old = strlen(s_);
  char was[kMax + 1];
  strcpy(was, s_);
  snprintf(s_, sizeof(s_), "%s", s);
  if (n != old) {
    invalidate(frame(old));
    invalidate(frame(n));
    return;
  }
  for (size_t i = 0; i < n; i++) {
    if (was[i] != s_[i]) invalidate(cell((int)i, (int)n));
  }
}

void Drums::draw(LvSurface &s) {
  const int n = (int)strlen(s_);
  if (!n) return;
  const Box f = frame((size_t)n);
  round_rect(s, f.x0, f.y0, f.x1 - f.x0, f.y1 - f.y0, 6 * k, frame_c);
  for (int i = 0; i < n; i++) {
    const Box b = cell(i, n);
    const bool inv = last_white && i == n - 1;
    const Rgb bg = inv ? ink : back, fg = inv ? last_ink : ink;
    fill(s, b, [&](float, float, Rgb &o) {
      o = bg;
      return 1.0f;
    });
    const char one[2] = {s_[i], 0};
    text(s, font, one, (b.x0 + b.x1) * 0.5f, on_base(font, y + h * 0.5f + cap_ * 0.5f), Align::Center, fg);
    const float e = h * 0.14f;  // the wheel rolls away at the top and bottom
    fill(s, b, [&](float, float py, Rgb &o) {
      o = Rgb{0, 0, 0};
      const float d = fminf(py - b.y0, b.y1 - py);
      return d < e ? 0.6f * (1.0f - d / e) : 0.0f;
    });
  }
}

Box Drums::cell(int i, int n) const {
  const float gp = gap * k, x0 = cx - ((float)n * w + (float)(n - 1) * gp) * 0.5f + (float)i * (w + gp);
  return Box{roundf(x0), roundf(y), roundf(x0 + w), roundf(y + h)};
}

Box Drums::frame(size_t n) const {
  return n ? box_union(box_grow(cell(0, (int)n), rim * k), box_grow(cell((int)n - 1, (int)n), rim * k)) : Box{cx, y, cx, y};
}

// ---------------------------------------------------------------- Scanlines

void Scanlines::draw(LvSurface &s) {
  const int p = (int)period;
  for (int y = s.clip_y0; y < s.clip_y1; y++) {
    const int k = y % p;
    const float a = k == 0 ? dark : (k == 1 ? dark * 0.5f : 0.0f);
    if (a <= 0) {
      continue;
    }
    for (int x = s.clip_x0; x < s.clip_x1; x++) {
      s.blend(x, y, Rgb{0, 0, 0}, a);
    }
  }
}

// ---------------------------------------------------------------- ArtDisc

ArtDisc::~ArtDisc() { lv_mem_free(buf_); }

void ArtDisc::build(lv_obj_t *root, float cx, float cy, float d, float corner, Rgb rim, float rim_w, bool green,
                    Rgb green_lo, Rgb green_hi) {
  d_ = (int)lroundf(d);
  corner_ = corner;
  rim_ = rim;
  rim_w_ = rim_w;
  green_ = green;
  g_lo_ = green_lo;
  g_hi_ = green_hi;
  buf_ = (uint8_t *)lv_mem_alloc((size_t)d_ * (size_t)d_ * 3);
  dsc_ = {};
  dsc_.header.always_zero = 0;
  dsc_.header.w = (uint32_t)d_;
  dsc_.header.h = (uint32_t)d_;
  dsc_.header.cf = LV_IMG_CF_TRUE_COLOR_ALPHA;
  dsc_.data_size = (uint32_t)d_ * (uint32_t)d_ * 3u;
  dsc_.data = buf_;
  img_ = lv_img_create(root);
  lv_obj_set_pos(img_, (lv_coord_t)lroundf(cx - d_ * 0.5f), (lv_coord_t)lroundf(cy - d_ * 0.5f));
  lv_obj_set_size(img_, d_, d_);
  lv_obj_clear_flag(img_, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_add_flag(img_, LV_OBJ_FLAG_HIDDEN);
}

bool ArtDisc::update(const uint16_t *px, int w, int h, int stride, uint32_t id) {
  const bool want = px && w > 0 && h > 0 && buf_;
  if (want && id != id_) {
    id_ = id;
    render(px, w, h, stride);
    lv_img_set_src(img_, &dsc_);
    lv_obj_invalidate(img_);
  }
  if (want == vis_) {
    return false;
  }
  vis_ = want;
  show(img_, want);
  return true;
}

void ArtDisc::render(const uint16_t *px, int w, int h, int stride) {
  const float r = d_ * 0.5f;
  const float scale = (float)(w < h ? w : h) / (float)d_;  // centre crop to a square
  const float ox = (float)w * 0.5f, oy = (float)h * 0.5f;
  auto at = [&](int x, int y, float *c) {
    x = x < 0 ? 0 : (x >= w ? w - 1 : x);
    y = y < 0 ? 0 : (y >= h ? h - 1 : y);
    const uint16_t v = px[(size_t)y * (size_t)stride + (size_t)x];
    c[0] = (float)((v >> 11) & 31) * (255.0f / 31.0f);
    c[1] = (float)((v >> 5) & 63) * (255.0f / 63.0f);
    c[2] = (float)(v & 31) * (255.0f / 31.0f);
  };
  for (int y = 0; y < d_; y++) {
    uint8_t *o = buf_ + (size_t)y * (size_t)d_ * 3;
    for (int x = 0; x < d_; x++, o += 3) {
      const float dx = (float)x + 0.5f - r, dy = (float)y + 0.5f - r;
      // Distance inside the rounded square (negative inside), like sd_round_rect.
      const float edge = sd_round_rect((float)x + 0.5f, (float)y + 0.5f, 0.0f, 0.0f, (float)d_, (float)d_, corner_);
      const float a = clampf(0.5f - edge, 0.0f, 1.0f);
      if (a <= 0.0f) {
        o[0] = o[1] = o[2] = 0;
        continue;
      }
      const float sx = ox + dx * scale - 0.5f, sy = oy + dy * scale - 0.5f;
      const int ix = (int)floorf(sx), iy = (int)floorf(sy);
      const float tx = sx - (float)ix, ty = sy - (float)iy;
      float c00[3], c10[3], c01[3], c11[3];
      at(ix, iy, c00);
      at(ix + 1, iy, c10);
      at(ix, iy + 1, c01);
      at(ix + 1, iy + 1, c11);
      Rgb c{lerpf(lerpf(c00[0], c10[0], tx), lerpf(c01[0], c11[0], tx), ty),
            lerpf(lerpf(c00[1], c10[1], tx), lerpf(c01[1], c11[1], tx), ty),
            lerpf(lerpf(c00[2], c10[2], tx), lerpf(c01[2], c11[2], tx), ty)};
      if (green_) {
        const float lum = (0.30f * c.r + 0.59f * c.g + 0.11f * c.b) / 255.0f;
        c = mix(g_lo_, g_hi_, clampf(lum * 1.15f, 0.0f, 1.0f));
      }
      if (rim_w_ > 0.0f) {
        c = mix(c, rim_, clampf(edge + rim_w_ + 0.5f, 0.0f, 1.0f));
      }
      const lv_color_t lc = to_lv(c);
      o[0] = (uint8_t)(lc.full & 0xFF);
      o[1] = (uint8_t)(lc.full >> 8);
      o[2] = (uint8_t)(a * 255.0f);
    }
  }
}

// ---------------------------------------------------------------- LVGL helpers

lv_obj_t *label(lv_obj_t *parent, const lv_font_t *font, Rgb color, float cx, float cy, float w, Align align) {
  lv_obj_t *l = lv_label_create(parent);
  lv_obj_set_style_text_font(l, font, 0);
  lv_obj_set_style_text_color(l, to_lv(color), 0);
  lv_obj_set_style_text_align(l, align == Align::Left ? LV_TEXT_ALIGN_LEFT
                                  : align == Align::Right ? LV_TEXT_ALIGN_RIGHT
                                                          : LV_TEXT_ALIGN_CENTER, 0);
  lv_label_set_long_mode(l, LV_LABEL_LONG_DOT);
  const float x = align == Align::Left ? cx : (align == Align::Center ? cx - w * 0.5f : cx - w);
  lv_obj_set_pos(l, (lv_coord_t)lroundf(x), (lv_coord_t)lroundf(cy - font->line_height * 0.5f));
  lv_obj_set_size(l, (lv_coord_t)lroundf(w), font->line_height);
  lv_obj_clear_flag(l, LV_OBJ_FLAG_CLICKABLE);
  lv_label_set_text(l, "");
  return l;
}

void set_text(lv_obj_t *lbl, const char *s) {
  if (strcmp(lv_label_get_text(lbl), s) != 0) {
    lv_label_set_text(lbl, s);
  }
}

void move_label(lv_obj_t *lbl, float cy) {
  const lv_font_t *f = lv_obj_get_style_text_font(lbl, 0);
  const lv_coord_t y = (lv_coord_t)lroundf(cy - f->line_height * 0.5f);
  if (lv_obj_get_y(lbl) != y) {
    lv_obj_set_y(lbl, y);
  }
}

void set_color(lv_obj_t *lbl, Rgb c) {
  const lv_color_t n = to_lv(c);
  if (lv_obj_get_style_text_color(lbl, 0).full != n.full) {
    lv_obj_set_style_text_color(lbl, n, 0);
  }
}

lv_obj_t *rect(lv_obj_t *parent, float x, float y, float w, float h, Rgb c, float radius, float opa) {
  lv_obj_t *o = lv_obj_create(parent);
  lv_obj_remove_style_all(o);
  lv_obj_set_pos(o, (lv_coord_t)lroundf(x), (lv_coord_t)lroundf(y));
  lv_obj_set_size(o, (lv_coord_t)lroundf(w), (lv_coord_t)lroundf(h));
  lv_obj_set_style_bg_color(o, to_lv(c), 0);
  lv_obj_set_style_bg_opa(o, (lv_opa_t)(opa * 255.0f), 0);
  lv_obj_set_style_radius(o, (lv_coord_t)radius, 0);
  lv_obj_clear_flag(o, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_clear_flag(o, LV_OBJ_FLAG_SCROLLABLE);
  return o;
}

void set_bg(lv_obj_t *o, Rgb c) {
  const lv_color_t n = to_lv(c);
  if (lv_obj_get_style_bg_color(o, 0).full != n.full) {
    lv_obj_set_style_bg_color(o, n, 0);
  }
}

void show(lv_obj_t *o, bool visible) {
  if (lv_obj_has_flag(o, LV_OBJ_FLAG_HIDDEN) == visible) {
    if (visible) {
      lv_obj_clear_flag(o, LV_OBJ_FLAG_HIDDEN);
    } else {
      lv_obj_add_flag(o, LV_OBJ_FLAG_HIDDEN);
    }
  }
}

}  // namespace gauge
