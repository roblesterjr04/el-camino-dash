// Themed buttons, rows, rims and small dials for the menu and the call card (see skin.h).
// The painter runs per pixel: always build it optimised, even in -Os firmware builds.
#pragma GCC optimize("O3", "fast-math")

#include "skin.h"

#include <elc_fonts.h>
#include <elc_gauges.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <new>

#include "armour.h"
#include "leds.h"
#include "pixel.h"

#if defined(ESP_PLATFORM)
#include <esp_timer.h>
static uint32_t now_us() { return (uint32_t)esp_timer_get_time(); }
#else
static uint32_t now_us() { return 0; }
#endif

namespace skin {

using gauge::Align;
using gauge::Box;
using gauge::clampf;
using gauge::cover;
using gauge::polar_x;
using gauge::polar_y;

namespace {

using Art = Pen<Canvas888>;
constexpr Rgb kBlack{0, 0, 0}, kWhite{255, 255, 255};

uint8_t s_look = 0xFF, s_theme = 0;
uint32_t s_epoch = 0;
float s_k = 1.0f;
UiTheme T;  // the colours on the screen
UiTheme P;  // the colours painted with: by day for Hunter, whose images are turned red afterwards

Rgb lit_red(Rgb c, bool frame = false) {
  const float y = frame ? 0.26f * c.r + 0.44f * c.g + 0.17f * c.b : 0.26f * c.r + 0.50f * c.g + 0.17f * c.b;
  return Rgb{clampf(y, 0, 255), y * 0.17f, y * 0.11f};
}

// ---------------------------------------------------------------- image store

struct Key {
  uint8_t look, kind, a, b;
  int16_t w, h;
  uint32_t c, d;
};
struct Image {
  Image *next;
  Key key;
  lv_img_dsc_t dsc;
  uint32_t used;
};
Image *s_images = nullptr, *s_old = nullptr;
size_t s_bytes = 0;
uint32_t s_use = 0, s_paint_ms = 0;
lv_timer_t *s_sweep = nullptr;

enum Kind : uint8_t { kPlate, kKnob, kBack, kLamp, kToggle, kDot, kMini, kFlame, kBright, kClock };

void free_list(Image *&l) {
  while (l) {
    Image *n = l->next;
    s_bytes -= l->dsc.data_size;
    lv_mem_free((void *)l->dsc.data);
    lv_mem_free(l);
    l = n;
  }
}

Image *find(const Key &k) {
  for (Image *i = s_images; i; i = i->next) {
    if (memcmp(&i->key, &k, sizeof(k)) == 0) {
      i->used = ++s_use;
      return i;
    }
  }
  return nullptr;
}

/** The image for `key`, painted by fn(Art &) the first time. w x h in units; opaque images have no alpha channel. */
template <class F>
const lv_img_dsc_t *image(Key key, int w, int h, bool opaque, bool redden, F &&fn) {
  key.look = s_look;
  if (Image *i = find(key)) return &i->dsc;
  const uint32_t t0 = now_us();
  const int pw = (int)lroundf((float)w * s_k), ph = (int)lroundf((float)h * s_k);
  const size_t n = (size_t)pw * (size_t)ph, bytes = n * (opaque ? 2 : 3);
  Canvas888 c;
  c.w = c.clip_x1 = pw;
  c.h = c.clip_y1 = ph;
  c.alpha = !opaque;
  c.px = (uint8_t *)lv_mem_alloc(n * (opaque ? 3 : 4));
  uint8_t *out = (uint8_t *)lv_mem_alloc(bytes);
  Image *im = (Image *)lv_mem_alloc(sizeof(Image));
  if (!c.px || !out || !im) {
    lv_mem_free(c.px);
    lv_mem_free(out);
    lv_mem_free(im);
    return nullptr;
  }
  memset(c.px, 0, n * (opaque ? 3 : 4));
  Art art{c, s_k, 0, 0};
  fn(art);
  if (redden && red()) {
    const int bpp = opaque ? 3 : 4;
    for (size_t i = 0; i < n; i++) {
      uint8_t *p = c.px + i * bpp;
      const Rgb r = lit_red(Rgb{(float)p[0], (float)p[1], (float)p[2]}, opaque);
      p[0] = (uint8_t)r.r;
      p[1] = (uint8_t)r.g;
      p[2] = (uint8_t)r.b;
    }
  }
  if (opaque) gauge::to_rgb565(c, (uint16_t *)out);
  else gauge::to_rgb565a8(c, out);
  lv_mem_free(c.px);
  memset(im, 0, sizeof(*im));
  im->key = key;
  im->used = ++s_use;
  im->dsc.header.w = (uint32_t)pw;
  im->dsc.header.h = (uint32_t)ph;
  im->dsc.header.cf = opaque ? LV_IMG_CF_TRUE_COLOR : LV_IMG_CF_TRUE_COLOR_ALPHA;
  im->dsc.data_size = (uint32_t)bytes;
  im->dsc.data = out;
  im->next = s_images;
  s_images = im;
  s_bytes += bytes;
  s_paint_ms = (now_us() - t0) / 1000u;
  return &im->dsc;
}

// ---------------------------------------------------------------- paint helpers

struct Stop {
  float t;
  uint32_t c;
};
Rgb ramp(const Stop *s, int n, float t) {
  if (t <= s[0].t) return hex(s[0].c);
  for (int i = 1; i < n; i++) {
    if (t <= s[i].t) return mix(hex(s[i - 1].c), hex(s[i].c), (t - s[i - 1].t) / (s[i].t - s[i - 1].t));
  }
  return hex(s[n - 1].c);
}

/** Chrome from top to bottom, dimmed when only the bulbs light it. */
constexpr Stop kChrome[] = {{0, 0xf4f6f8}, {0.35f, 0x8d949b}, {0.5f, 0xe3e7ea}, {0.62f, 0x4a4f55}, {1, 0xc9ced3}};
constexpr Stop kDark[] = {{0, 0x39332a}, {0.48f, 0x221e18}, {0.52f, 0x14110d}, {1, 0x1d1914}};
constexpr Stop kDarkNight[] = {{0, 0x1c2b21}, {0.48f, 0x122018}, {0.52f, 0x0a130e}, {1, 0x101b14}};
constexpr Stop kRocker[] = {{0, 0x303333}, {1, 0x171818}};
constexpr Stop kRockerNight[] = {{0, 0x2b2219}, {1, 0x15100b}};

Rgb chrome(float t) {
  const Rgb c = ramp(kChrome, 5, t);
  return night() ? mix(c, hex(0x06130c), 0.62f) : c;
}
Rgb dark(float t) { return night() ? ramp(kDarkNight, 4, t) : ramp(kDark, 4, t); }
Rgb rocker(float t) { return night() ? ramp(kRockerNight, 2, t) : ramp(kRocker, 2, t); }

/** Rounded rectangle shaded from top to bottom by f(0..1). */
template <class F>
void shaded_rect(Art &a, float x, float y, float w, float h, float r, F &&f) {
  const float px = a.X(x), py = a.Y(y), pw = w * a.k, ph = h * a.k, pr = r * a.k;
  gauge::fill(a.s, Box{px - 1, py - 1, px + pw + 1, py + ph + 1}, [&](float u, float v, Rgb &o) {
    const float c = cover(gauge::sd_round_rect(u, v, px, py, pw, ph, pr));
    if (c > 0) o = f(clampf((v - py) / ph, 0, 1));
    return c;
  });
}
template <class F>
void shaded_disc(Art &a, float cx, float cy, float r, F &&f) {
  const float py = a.Y(cy - r), d = 2 * r * a.k;
  gauge::disc_shaded(a.s, a.X(cx), a.Y(cy), r * a.k, [&](float, float v) { return f(clampf((v - py) / d, 0, 1)); });
}

/** Filled quadrilateral with an outline of width t on its edge. */
void quad(Art &a, const float (*p)[2], Rgb fill_c, Rgb line_c, float t) {
  float nx[4], ny[4], q[4][2];
  Box b{1e9f, 1e9f, -1e9f, -1e9f};
  for (int i = 0; i < 4; i++) {
    q[i][0] = a.X(p[i][0]);
    q[i][1] = a.Y(p[i][1]);
    b = gauge::box_union(b, Box{q[i][0], q[i][1], q[i][0], q[i][1]});
  }
  for (int i = 0; i < 4; i++) {
    const float dx = q[(i + 1) % 4][0] - q[i][0], dy = q[(i + 1) % 4][1] - q[i][1], l = gauge::vlen(dx, dy);
    nx[i] = dy / l;
    ny[i] = -dx / l;
  }
  const float hw = t * a.k * 0.5f;
  gauge::fill(a.s, gauge::box_grow(b, hw * 1.5f + 1), [&](float x, float y, Rgb &o) {
    float d = -1e9f;
    for (int i = 0; i < 4; i++) d = fmaxf(d, (x - q[i][0]) * nx[i] + (y - q[i][1]) * ny[i]);
    o = mix(line_c, fill_c, cover(d + hw));
    return cover(d - hw);
  });
}

/** Curves flattened into a polygon, filled with exact horizontal coverage on four lines per pixel. */
struct Path {
  static constexpr int kMax = 128;
  float p[kMax][2];
  int n = 0;
  float x = 0, y = 0;
  void at(float u, float v) {
    x = u;
    y = v;
    if (n < kMax) {
      p[n][0] = u;
      p[n++][1] = v;
    }
  }
  void by(float u, float v) { at(x + u, y + v); }
  /** Cubic, all points relative to the start. */
  void curve(float ax, float ay, float bx, float by_, float cx, float cy) {
    const float x0 = x, y0 = y;
    for (int i = 1; i <= 8; i++) {
      const float t = (float)i / 8, u = 1 - t, c1 = 3 * u * u * t, c2 = 3 * u * t * t, c3 = t * t * t;
      at(x0 + c1 * ax + c2 * bx + c3 * cx, y0 + c1 * ay + c2 * by_ + c3 * cy);
    }
  }
  void fill(Art &a, Rgb c) const {
    float y0 = 1e9f, y1 = -1e9f;
    for (int i = 0; i < n; i++) {
      y0 = fminf(y0, a.Y(p[i][1]));
      y1 = fmaxf(y1, a.Y(p[i][1]));
    }
    static float cov[900];
    for (int py = (int)floorf(y0); py <= (int)y1; py++) {
      if (py < a.s.clip_y0 || py >= a.s.clip_y1) continue;
      memset(cov, 0, sizeof(cov));
      for (int sub = 0; sub < 4; sub++) {
        const float yy = (float)py + 0.125f + 0.25f * (float)sub;
        float xs[12];
        int m = 0;
        for (int i = 0; i < n && m < 12; i++) {
          const float ax = a.X(p[i][0]), ay = a.Y(p[i][1]), bx = a.X(p[(i + 1) % n][0]), by_ = a.Y(p[(i + 1) % n][1]);
          if ((ay <= yy) == (by_ <= yy)) continue;
          xs[m++] = ax + (bx - ax) * (yy - ay) / (by_ - ay);
        }
        for (int i = 1; i < m; i++) {
          for (int j = i; j > 0 && xs[j] < xs[j - 1]; j--) {
            const float t = xs[j];
            xs[j] = xs[j - 1];
            xs[j - 1] = t;
          }
        }
        for (int i = 0; i + 1 < m; i += 2) {
          for (int px = (int)xs[i]; px <= (int)xs[i + 1] && px < a.s.clip_x1 && px < 900; px++) {
            if (px >= 0) cov[px] += 0.25f * clampf(fminf(xs[i + 1], (float)px + 1) - fmaxf(xs[i], (float)px), 0, 1);
          }
        }
      }
      for (int px = a.s.clip_x0; px < a.s.clip_x1 && px < 900; px++) {
        if (cov[px] > 0.004f) a.s.blend(px, py, c, fminf(cov[px], 1));
      }
    }
  }
};

/** What lights a plate of these two up: the knob, being the chosen one, or its meaning (a list row only shows that at its edge). */
bool kitt_lit(const Plate &p) { return p.focus || p.chosen || (p.tone != Tone::None && !p.row); }

bool pixels() { return s_theme == kFallout || s_theme == kHellfire; }

/** A Material icon d units across. The pixel themes get it in coarse cells, like their lettering. */
void icon(Art &a, const char *ic, float cx, float cy, float d, Rgb c) {
  if (!pixels()) {
    gauge::text(a.s, d > 42 ? &elc_icons_56 : &elc_icons_34, ic, a.X(cx), a.Y(cy), Align::Center, c);
    return;
  }
  constexpr int kW = 64;
  Canvas888 g;
  g.w = g.h = g.clip_x1 = g.clip_y1 = kW;
  g.alpha = true;
  g.px = (uint8_t *)lv_mem_alloc(kW * kW * 4);
  if (!g.px) return;
  memset(g.px, 0, kW * kW * 4);
  gauge::text(g, &elc_icons_56, ic, kW / 2, kW / 2, Align::Center, kWhite);
  const float cell = d < 45 ? 3 : 4;
  const int m = (int)lroundf(d * 1.15f / cell);
  for (int y = 0; y < m; y++) {
    for (int x = 0; x < m; x++) {
      const int u0 = x * kW / m, u1 = (x + 1) * kW / m, v0 = y * kW / m, v1 = (y + 1) * kW / m;
      int sum = 0;
      for (int v = v0; v < v1; v++) {
        for (int u = u0; u < u1; u++) sum += g.px[(v * kW + u) * 4 + 3];
      }
      if (sum > 105 * (u1 - u0) * (v1 - v0)) a.rect(cx + ((float)x - (float)m * 0.5f) * cell, cy + ((float)y - (float)m * 0.5f) * cell, cell, cell, c);
    }
  }
  lv_mem_free(g.px);
}

/** An arrow head, 12 units wide. */
void arrow(Art &a, float x, float y, bool left, Rgb c, float w = 4) {
  if (pixels()) {
    const float q = s_theme == kHellfire ? 5 : 4;
    for (int i = 0; i < 5; i++) {
      const float v = (float)(2 - abs(i - 2));
      a.rect(x + (left ? 2 - v : v) * q - 1.5f * q, y + ((float)i - 2.5f) * q, q * 1.6f, q, c);
    }
    return;
  }
  const float s = left ? 1 : -1;
  if (s_theme == kBttf || s_theme == kKitt || s_theme == kIronMan) {  // a solid head
    const float q = w < 4 ? 0.8f : 1, l[3][2] = {{x - 9 * q, y}, {x + 7 * q, y - 11 * q}, {x + 7 * q, y + 11 * q}},
                r[3][2] = {{x + 9 * q, y}, {x - 7 * q, y + 11 * q}, {x - 7 * q, y - 11 * q}};
    a.poly(left ? l : r, 3, c);
    return;
  }
  a.line(x + 6 * s, y - 12, x - 6 * s, y, w, c);
  a.line(x - 6 * s, y, x + 6 * s, y + 12, w, c);
}

void jewel(Art &a, float x, float y, float r, Rgb c) {
  shaded_disc(a, x, y, r + 3, chrome);
  a.disc(x, y, r, mix(c, kBlack, 0.45f));
  a.disc(x, y, r - 2.5f, c);
  const float rx = r * 0.45f * a.k, ry = r * 0.28f * a.k, ex = a.X(x - r * 0.25f), ey = a.Y(y - r * 0.4f);
  gauge::fill(a.s, Box{ex - rx - 1, ey - ry - 1, ex + rx + 1, ey + ry + 1}, [&](float u, float v, Rgb &o) {
    o = kWhite;
    const float q = gauge::vlen((u - ex) / rx, (v - ey) / ry);
    return cover((q - 1) * ry) * 0.55f;
  });
}

/** A pixel steel plate on 5-unit cells. */
void steel_plate(Art &a, float x, float y, float w, float h, uint32_t face, uint32_t seed) {
  w = roundf(w / 5) * 5;
  h = roundf(h / 5) * 5;
  const Rgb f = hex(face), hi = mix(f, kWhite, 0.32f), lo = mix(f, kBlack, 0.45f);
  a.rect(x + 5, y - 5, w - 10, h + 10, kBlack);
  a.rect(x - 5, y + 5, w + 10, h - 10, kBlack);
  a.rect(x, y, w, h, f);
  a.rect(x, y, w, 5, hi);
  a.rect(x, y, 5, h, hi);
  a.rect(x, y + h - 5, w, 5, lo);
  a.rect(x + w - 5, y, 5, h, lo);
  uint32_t r = seed * 2654435761u + 7;
  auto next = [&r](uint32_t n) {
    r = r * 1664525u + 1013904223u;
    return (r >> 16) % n;
  };
  for (int i = (int)(w * h / 1500); i > 0; i--) {
    const float u = x + 10 + 5 * (float)next((uint32_t)((w - 20) / 5)), v = y + 10 + 5 * (float)next((uint32_t)((h - 20) / 5));
    const float n = next(3) ? 5 : 10;
    a.rect(u, v, n, 5, mix(f, next(2) ? kWhite : kBlack, 0.1f));
  }
}

Rgb tone_rgb(Tone t) { return rgb(t == Tone::Ok ? P.ok : P.bad); }
/** Rigged for red there is one colour: the answer key is the lit one, so these are not just turned red. */
bool red_key(const Plate &p) { return red() && (p.key || p.tone != Tone::None); }

void paint_plate(Art &a, const Plate &p) {
  const float x = kPad, y = kPad, w = p.w, h = p.h;
  const bool tone = p.tone != Tone::None;
  const Rgb acc = rgb(P.accent), tc = tone_rgb(p.tone);
  switch (s_theme) {
    case k60s:
      a.rect(x - 1, y + 2, w + 2, h + 3, kBlack, 13, 0.7f);
      shaded_rect(a, x, y, w, h, 12, chrome);
      a.rect(x + 5, y + 5, w - 10, h - 10, kBlack, 8);
      shaded_rect(a, x + 6, y + 6, w - 12, h - 12, 7, dark);
      if (p.focus) a.outline(x + 8, y + 8, w - 16, h - 16, acc, 3, 6);
      if (p.chosen) {
        a.rect(x + 6, y + 6, w - 12, h - 12, acc, 7);
        a.rect(x + 10, y + 8, w - 20, (h - 16) * 0.4f, kWhite, 6, 0.28f);
      }
      break;
    case k70s: {
      a.rect(x - 2, y - 2, w + 4, h + 5, kBlack, 7);
      shaded_rect(a, x, y, w, h, 5, rocker);
      a.rect(x + 3, y + 1, w - 6, 2, hex(night() ? 0x6a5238 : 0x5a5e5e));
      if (p.chosen) {
        a.rect(x + 2, y + 2, w - 4, h - 4, acc, 4);
        a.rect(x + 10, y + h - 10, w - 20, 4, hex(0x120500), 1, 0.35f);
      } else if (p.focus || tone) {
        a.rect(x + 10, y + h - 11, w - 20, 6, p.focus ? acc : tc, 1);
      }
      if (p.focus) a.outline(x + 1, y + 1, w - 2, h - 2, acc, 2, 5);
      break;
    }
    case k80s: {
      const float s = h * 0.12f;
      const float q[4][2] = {{x + s, y}, {x + w + s * 0.2f, y}, {x + w - s, y + h}, {x - s * 0.2f, y + h}};
      quad(a, q, p.chosen ? acc : rgb(P.surface), p.chosen || p.focus ? acc : (tone ? tc : hex(0x2a6a62)), p.focus ? 4 : 2.5f);
      break;
    }
    case kModern: {
      const float r = p.row ? 18 : h * 0.5f;
      Rgb f = p.row ? rgb(P.surface) : hex(0x22282c);
      if (p.chosen) f = acc;
      else if (tone && !p.row) f = p.tone == Tone::Bad ? hex(0xd42d24) : tc;
      a.rect(x, y, w, h, f, r);
      if (p.focus) a.outline(x, y, w, h, tone && !p.row ? kWhite : acc, 3, r);
      break;
    }
    case kFallout:
      if (p.focus || p.chosen) {
        a.rect(x, y, w, h, rgb(P.text));
        if (tone) a.outline(x, y, w, h, tc, 3);
      } else if (p.tone == Tone::Ok) {
        a.rect(x, y, w, h, tc);
      } else {
        a.rect(x, y, w, h, hex(0x04180b));
        a.outline(x, y, w, h, tone ? tc : hex(0x2fae5c), 3);
      }
      break;
    case kHellfire: {
      uint32_t f = p.tone == Tone::Bad ? 0x9c2416 : (p.tone == Tone::Ok ? 0x3f7d18 : 0x4b443a);
      if (p.chosen || (p.focus && !tone)) f = 0xb04a0c;
      steel_plate(a, x, y, w, h, f, (uint32_t)(p.w * 7 + p.h + (p.key + 1) * 31));
      if (p.focus && tone) a.outline(x + 2.5f, y + 2.5f, roundf(w / 5) * 5 - 5, roundf(h / 5) * 5 - 5, hex(0xffd84a), 5);
      break;
    }
    case kBttf:  // a black window in the panel; its edge lights up
      a.rect(x, y, w, h, hex(0x4b5257), 7);
      a.rect(x, y + 2, w, h - 2, hex(0xc3c9cd), 7);
      a.rect(x + 3, y + 3, w - 6, h - 6, hex(0x0a0a0b), 5);
      if (p.chosen) {
        a.rect(x + 6, y + 6, w - 12, h - 12, acc, 3);
      } else if (p.focus || tone) {
        const Rgb c = p.focus ? acc : tc;
        a.rect(x + 3, y + 3, w - 6, h - 6, mix(c, hex(0x070606), 0.84f), 5);
        a.outline(x + 6.5f, y + 6.5f, w - 13, h - 13, c, 3, 3);
      }
      break;
    case kKitt:
      if (kitt_lit(p)) {
        gauge::kitt_pad(a.s, a.X(x), a.Y(y), w * a.k, h * a.k, a.k, p.focus ? acc : (p.chosen ? rgb(P.bad) : tc), true);
      } else {
        a.rect(x, y, w, h, kBlack, 8);
        a.rect(x + 1, y + 1, w - 2, h - 2, tone ? tc : hex(0x45302d), 7);
        a.rect(x + 3, y + 3, w - 6, h - 6, hex(0x1a1313), 5);
        a.rect(x + 6, y + 5, w - 12, h * 0.3f, kWhite, 3, 0.05f);
      }
      break;
    case kIronMan: {  // the helmet display's boxes, corners cut
      const float e = fminf(14, h * 0.3f);
      auto box = [&](float bx, float by, float bw, float bh, float be, Rgb f, Rgb line, float t, float opa = 1) {
        gauge::hud_box(a.s, a.X(bx), a.Y(by), bw * a.k, bh * a.k, be * a.k, f, line, t * a.k, opa);
      };
      if (p.focus) {
        box(x - 4, y - 4, w + 8, h + 8, e + 2, acc, acc, 0, 0.28f);
        box(x, y, w, h, e, tone ? tc : acc, p.chosen ? gauge::kHudGold : kWhite, tone || p.chosen ? 3 : 0);
      } else if (p.chosen) {
        box(x, y, w, h, e, gauge::kHudGold, gauge::kHudGold, 0);
      } else if (tone) {
        box(x, y, w, h, e, p.tone == Tone::Bad ? hex(0xb3141c) : hex(0x13894a), tc, 2);
      } else {
        box(x, y, w, h, e, rgb(P.surface), gauge::kHudDim, 2);
      }
      break;
    }
    default: {
      if (red_key(p)) {
        const bool lit = p.tone == Tone::Ok || p.chosen;
        a.rect(x, y, w, h, hex(p.focus ? 0xff5a44 : 0x4a0f0a), 4);
        a.rect(x + 5, y + 5, w - 10, h - 10, lit ? hex(0xff5a44) : hex(0x1c0403), 2);
        if (lit && p.focus) a.outline(x + 8, y + 8, w - 16, h - 16, hex(0x120101), 3, 2);
        break;
      }
      a.rect(x, y + 3, w, h, kBlack, 5);
      a.rect(x, y, w, h, hex(0x5f7569), 5);
      a.outline(x + 1.5f, y + 1.5f, w - 3, h - 3, hex(0x8ea598), 2, 4);
      a.rect(x + 6, y + 6, w - 12, h - 12, hex(0x0a0d0c), 3);
      a.rect(x + 8, y + 8, w - 16, h - 16, p.chosen ? acc : (tone ? mix(tc, hex(0x0d100f), 0.62f) : hex(0x202825)), 2);
      if (tone) a.rect(x + 8, y + 8, w - 16, 5, tc);
      if (p.focus) a.outline(x + 8, y + 8, w - 16, h - 16, acc, 4, 2);
      break;
    }
  }

  // what sits on it
  const Rgb ink = red() && !red_key(p) ? hex(0xf1efe4) : rgb(plate_ink(p));
  const float cy = y + h * 0.5f - (s_theme == k70s ? 2 : 0);
  if (p.key) {
    const bool left = p.key < 0;
    const float ex = left ? x + 30 : x + w - 30;
    if (s_theme == k60s) {
      jewel(a, ex, cy, 15, tone ? tc : hex(night() ? 0x2c4a37 : 0x6f6758));
      const float s = left ? 1 : -1;
      const Rgb c = tone ? hex(0x0c0b09) : ink;
      a.line(ex + 5 * s, cy - 9, ex - 5 * s, cy, 3.5f, c);
      a.line(ex - 5 * s, cy, ex + 5 * s, cy + 9, 3.5f, c);
    } else if (s_theme == k80s) {
      const float fade[3] = {0, 0.35f, 0.65f};
      for (int i = 0; i < 3; i++) {
        a.slant(ex + (float)(i - 1) * (left ? 11 : -11) - 3, cy - 17, 7, 34, 4, mix(tone ? tc : rgb(P.dim), rgb(P.surface), fade[i]));
      }
    } else {
      const bool two = s_theme == kBttf || s_theme == kKitt || s_theme == kIronMan;
      const bool own = s_theme == kModern || pixels() || red_key(p) || !tone || two;
      arrow(a, ex, cy, left, two && !tone && !p.focus ? rgb(P.dim) : (own ? ink : tc));
    }
  }
  const bool filled = (pixels() && p.focus) || (s_theme == kKitt && kitt_lit(p)) || (s_theme == kIronMan && (p.focus || p.chosen));
  if (p.icon) icon(a, p.icon, x + 36, cy, 30, filled ? ink : rgb(p.icon_on ? P.accent : P.dim));
  if (p.more) arrow(a, x + w - 34, cy, false, pixels() || filled ? ink : rgb(p.focus ? P.accent : P.dim), 3.5f);
  if (p.lamp && p.focus && s_theme == k60s) jewel(a, x + w - 32, cy, 10, acc);
  if (p.row && p.focus && s_theme == kFallout) gauge::text(a.s, T.sub, ">", a.X(x + (p.icon ? 66 : 28)), a.Y(cy), Align::Center, ink);
}

// ---------------------------------------------------------------- rims

/** Two lit passes for the bulbs: everything takes their colour, and the dial glows next to the rim. */
void bulbs(Canvas888 &c, uint32_t light, float haze) {
  const Rgb l = hex(light);
  const float r_max = 372 * s_k, mid = (float)c.w * 0.5f;
  uint8_t *p = c.px;
  for (int y = 0; y < c.h; y++) {
    for (int x = 0; x < c.w; x++, p += 3) {
      const float v = (0.3f * p[0] + 0.5f * p[1] + 0.2f * p[2]) / 255.0f;
      const float t = gauge::vlen((float)x + 0.5f - mid, (float)y + 0.5f - mid) / r_max;
      float h = 0;
      if (t > 0.45f && t <= 1) {
        h = haze * (t < 0.78f ? 0.2f * (t - 0.45f) / 0.33f : (t < 0.93f ? 0.2f + 0.35f * (t - 0.78f) / 0.15f : 0.55f + 0.45f * (t - 0.93f) / 0.07f));
      }
      const float q = v + (1 - v) * h;
      p[0] = (uint8_t)fminf(l.r * q, 255);
      p[1] = (uint8_t)fminf(l.g * q, 255);
      p[2] = (uint8_t)fminf(l.b * q, 255);
    }
  }
}

template <class F>
void radial(Art &a, F &&f) {
  const float cx = a.X(400), cy = a.Y(400), inv = 1.0f / (400 * a.k);
  gauge::disc_shaded(a.s, cx, cy, 400 * a.k, [&](float x, float y) { return f(gauge::vlen(x - cx, y - cy) * inv); });
}

/** A telephone for each age, over the words. */
void phone_mark(Art &a, Rgb c) {
  constexpr float cy = 188;
  if (pixels() || s_theme == k80s) {
    static const char *const kRows[6] = {"..#########..", ".###########.", "#############", "####.....####", "####.....####", "###.......###"};
    const float x0 = s_theme == kHellfire ? 370 : 367.5f, y0 = s_theme == kHellfire ? 175 : cy - 15, z = s_theme == k80s ? 4 : 5;
    for (int j = 0; j < 6; j++) {
      for (int i = 0; i < 13; i++) {
        if (kRows[j][i] != '#') continue;
        a.rect(x0 + (float)i * 5, y0 + (float)j * 5, z, z, s_theme == kHellfire ? hex(j == 0 ? 0xffd84a : (j < 3 ? 0xf9a51c : 0xd9330f)) : c);
      }
    }
    return;
  }
  if (s_theme == kModern || s_theme == kIronMan) {
    icon(a, "\xEE\x8C\xAC", 400, cy, 56, c);
    return;
  }
  const float oy = s_theme == kHunter ? 10 : 0;
  Path h;
  h.at(365, cy - 6 + oy);
  h.curve(-5, 0, -7, -4, -6, -10);
  h.curve(2, -12, 22, -16, 41, -16);
  h.curve(19, 0, 39, 4, 41, 16);
  h.curve(1, 6, -1, 10, -6, 10);
  h.by(-11, 0);
  h.curve(-5, 0, -7, -3, -7, -8);
  h.by(0, -2);
  h.curve(-5, -2, -11, -2, -17, -2);
  h.curve(-6, 0, -12, 0, -17, 2);
  h.by(0, 2);
  h.curve(0, 5, -2, 8, -7, 8);
  h.fill(a, c);
  if (s_theme == kHunter) {  // a sound-powered handset on its hook
    a.rect(397, cy + 2, 6, 17, c);
    a.rect(384, cy + 19, 32, 6, c);
    return;
  }
  Path b;
  b.at(387, cy - 10);
  b.by(26, 0);
  b.by(16, 26);
  b.curve(3, 5, 1, 10, -5, 10);
  b.by(-48, 0);
  b.curve(-6, 0, -8, -5, -5, -10);
  b.fill(a, c);
  const Rgb bg = rgb(P.bg);
  if (s_theme == k60s) {
    a.disc(400, cy + 9, 11, bg);
    for (int i = 0; i < 8; i++) a.disc(polar_x(400, 7, (float)i * 45), polar_y(cy + 9, 7, (float)i * 45), 1.9f, c);
  } else {
    for (int i = 0; i < 9; i++) a.rect(391 + 7 * (float)(i % 3), cy - 2 + 7 * (float)(i / 3), 4.5f, 4.5f, bg);
  }
}

void paint_back(Art &a, Back b, Rgb ring) {
  Canvas888 &c = a.s;
  const bool menu = b == Back::Menu;
  switch (s_theme) {
    case k60s: {
      static constexpr Stop kRim[] = {{0, 0xf4f6f8}, {0.22f, 0x8d949b}, {0.4f, 0xe3e7ea}, {0.58f, 0x4a4f55}, {0.8f, 0xc9ced3}, {1, 0x5c6268}};
      a.rect(0, 0, 800, 800, hex(0x050506));
      gauge::ring_shaded(c, a.X(400), a.Y(400), 378 * a.k, 398 * a.k, [&](float x, float y) {
        const float u = (x / a.k - 2) / 796, v = (y / a.k - 2) / 796;
        return ramp(kRim, 6, clampf(((u - 0.15f) * 0.7f + v) / 1.49f, 0, 1));
      });
      a.ring(400, 400, 377, 3, kBlack);
      a.ring(400, 400, 398.5f, 3, kBlack);
      a.disc(400, 400, 376, hex(0x0c0b09));
      for (int i = 0; i < 60; i++) {
        const bool five = i % 5 == 0;
        a.tick(400, 400, (float)i * 6, five ? 361 : 364, 374, five ? 4 : 2, hex(five ? 0xf2eee4 : 0x8e8b85));
      }
      if (night()) bulbs(c, 0x6cffa6, 0.5f);
      a.ring(400, 400, 356, menu ? 2 : 3, menu ? rgb(P.line) : ring);
      break;
    }
    case k70s: {
      static constexpr Stop kRim[] = {{0.9f, 0x0c0c0c}, {0.95f, 0x3a3b3b}, {0.975f, 0x161616}, {1, 0x060606}};
      a.rect(0, 0, 800, 800, hex(0x050505));
      radial(a, [](float t) { return ramp(kRim, 4, t); });
      a.disc(400, 400, 384, hex(0x101111));
      for (int i = 0; i < 60; i++) {
        const bool five = i % 5 == 0;
        a.tick(400, 400, (float)i * 6, five ? 362 : 367, 383, five ? 9 : 3, hex(0xf7f6f0));
      }
      if (night()) bulbs(c, 0xffc274, 0.42f);
      if (!menu) a.ring(400, 400, 356, 3, ring);
      break;
    }
    case k80s:
      a.rect(0, 0, 800, 800, hex(0x04090a));
      for (int i = 0; i < 60; i++) {
        const Rgb on = b == Back::Ring && i % 4 < 2 ? ring : hex(0x0c2422);
        a.tick(400, 400, (float)i * 6 + 3, 360, 388, 26, on);
      }
      break;
    case kModern:
      a.rect(0, 0, 800, 800, hex(0x060708));
      radial(a, [](float t) { return mix(hex(0x15181b), hex(0x060708), t); });
      if (!menu) a.ring(400, 400, 386, 3, ring);
      break;
    case kFallout: {
      static constexpr Stop kGlow[] = {{0, 0x05200e}, {0.7f, 0x021206}, {1, 0x000300}};
      a.rect(0, 0, 800, 800, hex(0x010a04));
      radial(a, [](float t) { return ramp(kGlow, 3, t); });
      a.ring(400, 400, 386, 3, menu ? hex(0x1a6a35) : ring);
      if (!menu) a.ring(400, 400, 376, 2, mix(ring, hex(0x010a04), 0.65f));
      break;
    }
    case kHellfire: {
      gauge::PixelCanvas px;
      constexpr int kN = gauge::kCells;
      px.b = (uint16_t *)lv_mem_alloc((size_t)kN * kN * 2);
      if (!px.b) break;
      gauge::steel(px, 3);
      static constexpr uint32_t kOn[3] = {0xf9a51c, 0xf06a12, 0xd9330f}, kHit[2] = {0xe8382a, 0xb3170f};
      for (int y = 0; y < kN; y++) {
        for (int x = 0; x < kN; x++) {
          const float dx = (float)x - 79.5f, dy = (float)y - 79.5f, r = gauge::vlen(dx, dy);
          if (r > 78.4f) px.set(x, y, gauge::px565(0x231f1a));
          else if (r < 70.4f) px.set(x, y, gauge::px565(0x120e0b));
          else if (r < 71.4f) px.set(x, y, gauge::px565(dy < dx ? 0x1d1915 : 0x7a7060));
          else if (r < 77.8f && !menu) {
            float an = gauge::angle_of((float)x, (float)y, 79.5f, 79.5f);
            if (an < 0) an += 360;
            const float u = an / 9;
            const int i = (int)u;
            uint32_t q = 0x0c0908;
            if (u - (float)i > 0.13f && u - (float)i < 0.87f && r >= 72 && r <= 77) {
              const uint32_t f = b == Back::Ring ? kHit[(i / 2) & 1] : (b == Back::Call ? kOn[i % 3] : 0x5a5144);
              q = r > 75.8f ? gauge::px_mix(f, 0xffffff, 0.28f) : (r < 73.2f ? gauge::px_mix(f, 0, 0.3f) : f);
            }
            px.set(x, y, gauge::px565(q));
          }
        }
      }
      for (int i = 0; menu && i < 12; i++) {
        const float p = 15 + 30 * (float)i;
        gauge::rivet(px, (int)lroundf(polar_x(80, 74.6f, p)), (int)lroundf(polar_y(80, 74.6f, p)));
      }
      gauge::Geo g;
      g.s = a.k;
      gauge::PixelLayer::paint(c, g, px.b);
      lv_mem_free(px.b);
      break;
    }
    case kBttf:
      gauge::stainless(c, a.k);
      for (int i = 0; i < 12; i++) {
        const float p = 15 + 30 * (float)i;
        gauge::cross_screw(c, a.X(polar_x(400, 380, p)), a.Y(polar_y(400, 380, p)), a.k, (float)(i * 37));
      }
      a.disc(400, 400, 361, hex(0x4b5257));
      a.disc(400, 401, 359, hex(0xd5dadd));
      a.disc(400, 400, 356, rgb(P.bg));
      if (b == Back::Ring) {  // flux tubes, running in from the rim
        for (int i = 0; i < 3; i++) {
          const float at = kArmAt[i], r0 = arm_r(i, 0) - 12, r1 = arm_r(i, 5) + 12;
          for (int pass = 0; pass < 2; pass++) {
            a.line(polar_x(400, r0, at), polar_y(400, r0, at), polar_x(400, r1, at), polar_y(400, r1, at), pass ? 20 : 26, hex(pass ? 0x0a0d0f : 0x333b41));
          }
          for (int j = 0; j < gauge::kFluxBulbs; j++) a.disc(polar_x(400, arm_r(i, j), at), polar_y(400, arm_r(i, j), at), 6, hex(0x3a3018));
        }
      }
      if (!menu) a.ring(400, 400, 350, 3, ring);
      break;
    case kKitt:
      gauge::black_glass(c, a.k);
      for (int i = 0; i < 60; i++) a.tick(400, 400, (float)i * 6 + 3, 366, 382, 26, gauge::kScanOff);
      a.ring(400, 400, 354, 2.5f, menu ? hex(0x2b1a18) : ring);
      break;
    case kIronMan:
      gauge::armour(c, a.k);
      gauge::hud_glass(c, a.k);
      if (b == Back::Ring) {  // a target: rings and four gold marks closing on the middle
        a.ring(400, 400, 236, 2, gauge::kHudFaint);
        a.ring(400, 400, 118, 2, gauge::kHudFaint);
        for (int i = 0; i < 4; i++) {
          const float at = 45 + 90 * (float)i;
          gauge::hud_arrow(c, a.X(polar_x(400, 312, at)), a.Y(polar_y(400, 312, at)), at + 180, 18 * a.k, 18 * a.k, gauge::kHudGold);
        }
      }
      if (!menu) a.ring(400, 400, 343, 3, ring);
      break;
    default: {
      const Rgb panel = hex(0x8ea598), lo = hex(0x5f7569), hi = hex(0xb4c6ba);
      a.rect(0, 0, 800, 800, panel);
      for (int i = 0; i < 12; i++) {
        const float p = 15 + 30 * (float)i, x = polar_x(400, 384, p), y = polar_y(400, 384, p);
        const float s = gauge::rad((float)(i * 111 + 20)), dx = 5 * cosf(s), dy = 5 * sinf(s);
        a.disc(x, y + 1.5f, 9, lo);
        a.disc(x, y, 8, hi);
        a.line(x - dx, y - dy, x + dx, y + dy, 3, lo);
      }
      a.disc(400, 400, 368, lo);
      a.disc(400, 400, 365, hex(0xd3a24a));
      a.disc(400, 400, 360, hex(0x0d100f));
      if (b == Back::Ring) {  // a sonar scope: range rings and bearings, the sweep turns over them
        a.ring(400, 400, 118, 2, hex(0x22302a));
        a.ring(400, 400, 236, 2, hex(0x22302a));
        a.rect(399, 46, 2, 708, hex(0x1a2420));
        a.rect(46, 399, 708, 2, hex(0x1a2420));
      }
      if (!menu) a.ring(400, 400, 356, 4, ring);
      break;
    }
  }
}

void live_draw(lv_event_t *e) {
  auto *fn = (void (*)(LivePen &))lv_event_get_user_data(e);
  lv_area_t o;
  lv_obj_get_coords(lv_obj_get_parent(lv_event_get_target(e)), &o);
  LvSurface s = LvSurface::from_event(e);
  LivePen p{s, s_k, (float)o.x1, (float)o.y1};
  fn(p);
}

void scan_draw(lv_event_t *e) {  // two lines in five a third darker
  lv_draw_ctx_t *dc = lv_event_get_draw_ctx(e);
  const lv_area_t &c = *dc->clip_area, &b = *dc->buf_area;
  const int stride = lv_area_get_width(&b);
  for (int y = c.y1; y <= c.y2; y++) {
    if (y % 5 > 1) continue;
    uint16_t *d = (uint16_t *)dc->buf + (y - b.y1) * stride + (c.x1 - b.x1);
    for (int n = c.x2 - c.x1 + 1; n > 0; n--, d++) *d = (uint16_t)(*d - ((*d >> 2) & 0x39E7) - ((*d >> 4) & 0x0861));
  }
}

const lv_img_dsc_t *paint_mini(uint8_t t, bool chosen);

}  // namespace

// ---------------------------------------------------------------- look

void use(uint8_t look, float scale) {
  if (look == s_look && scale == s_k) return;
  // Objects drawn in the old look are deleted asynchronously: keep their images until that has happened.
  free_list(s_old);
  s_old = s_images;
  s_images = nullptr;
  if (s_old) {
    if (s_sweep) lv_timer_del(s_sweep);
    s_sweep = lv_timer_create([](lv_timer_t *) {
      free_list(s_old);
      s_sweep = nullptr;
    }, 1500, nullptr);
    lv_timer_set_repeat_count(s_sweep, 1);
  }
  s_epoch++;
  s_look = look;
  s_theme = look & 0x3F;
  s_k = scale;
  T = ui_look(look);
  P = red() ? ui_theme(s_theme) : T;
}

uint8_t look_now() {
  return (uint8_t)((uint8_t)gauges_theme() | (gauges_red() ? kLookRed : 0) | (gauges_night() ? kLookNight : 0));
}
uint8_t look() { return s_look; }
uint32_t epoch() { return s_epoch; }
bool prepare() {
  Key k{};
  k.kind = kBack;
  k.look = s_look;
  if (!find(k)) return backdrop(Back::Menu) != nullptr;
  k.a = (uint8_t)Back::Ring;
  k.b = (uint8_t)Mark::Phone;
  k.d = (uint32_t)T.ok.full + 1;
  if (!find(k)) return backdrop(Back::Ring, Mark::Phone, T.ok) != nullptr;
  return false;
}
uint8_t theme() { return s_theme; }
bool red() { return (s_look & kLookRed) != 0; }
bool night() { return (s_look & kLookNight) != 0; }
const UiTheme &colours() { return T; }
Rgb art(uint32_t c) { return red() ? lit_red(hex(c)) : hex(c); }
Rgb rgb(lv_color_t c) {
  const uint32_t v = lv_color_to32(c);
  return Rgb{(float)((v >> 16) & 0xFF), (float)((v >> 8) & 0xFF), (float)(v & 0xFF)};
}
bool capitals() {
  return s_theme == k80s || s_theme == kFallout || s_theme == kHellfire || s_theme == kHunter || s_theme == kBttf || s_theme == kKitt || s_theme == kIronMan;
}

const char *lettered(char *out, size_t n, const char *s) {
  size_t k = 0;
  const bool up = capitals();
  for (; *s && k + 1 < n; s++) out[k++] = up && *s >= 'a' && *s <= 'z' ? (char)(*s - 32) : *s;
  out[k] = 0;
  return out;
}

// ---------------------------------------------------------------- live parts

lv_obj_t *live(lv_obj_t *parent, float x, float y, float w, float h, void (*fn)(LivePen &)) {
  lv_obj_t *o = lv_obj_create(parent);
  lv_obj_remove_style_all(o);
  const int x0 = (int)floorf(x * s_k), y0 = (int)floorf(y * s_k);
  lv_obj_set_pos(o, (lv_coord_t)x0, (lv_coord_t)y0);
  lv_obj_set_size(o, (lv_coord_t)((int)ceilf((x + w) * s_k) - x0), (lv_coord_t)((int)ceilf((y + h) * s_k) - y0));
  lv_obj_clear_flag(o, (lv_obj_flag_t)(LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE));
  lv_obj_add_event_cb(o, live_draw, LV_EVENT_DRAW_MAIN, (void *)fn);
  return o;
}

void touch(lv_obj_t *o, Box u) {
  if (!o) return;
  lv_area_t p;
  lv_obj_get_coords(lv_obj_get_parent(o), &p);
  const lv_area_t a = {(lv_coord_t)(p.x1 + (int)floorf(u.x0 * s_k) - 1), (lv_coord_t)(p.y1 + (int)floorf(u.y0 * s_k) - 1),
                       (lv_coord_t)(p.x1 + (int)ceilf(u.x1 * s_k) + 1), (lv_coord_t)(p.y1 + (int)ceilf(u.y1 * s_k) + 1)};
  lv_obj_invalidate_area(o, &a);
}

void own(gauge::Shape *s, lv_obj_t *parent) {
  s->attach(parent);
  lv_obj_add_event_cb(s->obj, [](lv_event_t *e) { delete (gauge::Shape *)lv_event_get_user_data(e); }, LV_EVENT_DELETE, s);
}

lv_obj_t *scanlines(lv_obj_t *parent) {
  if (s_theme != kFallout) return nullptr;
  lv_obj_t *o = lv_obj_create(parent);
  lv_obj_remove_style_all(o);
  lv_obj_set_size(o, LV_PCT(100), LV_PCT(100));
  lv_obj_clear_flag(o, (lv_obj_flag_t)(LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE));
  lv_obj_add_event_cb(o, scan_draw, LV_EVENT_DRAW_MAIN, nullptr);
  return o;
}

// ---------------------------------------------------------------- parts

const lv_img_dsc_t *plate(const Plate &p) {
  Key k{};
  k.kind = kPlate;
  k.a = (uint8_t)((uint8_t)p.tone | p.row << 2 | p.focus << 3 | p.chosen << 4 | p.more << 5 | p.lamp << 6 | p.icon_on << 7);
  k.b = (uint8_t)(p.key + 1);
  k.w = p.w;
  k.h = p.h;
  if (p.icon) memcpy(&k.c, p.icon, strlen(p.icon) < 4 ? strlen(p.icon) : 4);
  return image(k, p.w + 2 * kPad, p.h + 2 * kPad, false, !red_key(p), [&](Art &a) { paint_plate(a, p); });
}

lv_color_t plate_ink(const Plate &p) {
  if (p.chosen) return s_theme == kHellfire ? lv_color_hex(0xfff3d6) : (s_theme == kFallout ? lv_color_hex(0x021206) : T.ink);
  switch (s_theme) {
    case k80s: return p.focus ? T.accent : T.text;
    case kModern:
      if (p.row || p.tone == Tone::None) return T.text;
      return p.tone == Tone::Bad ? lv_color_white() : lv_color_hex(0x04200f);
    case kFallout:
      if (p.focus || p.tone == Tone::Ok) return lv_color_hex(0x021206);
      return p.tone == Tone::Bad ? T.bad : T.text;
    case kHellfire: return lv_color_hex(0xfff3d6);
    case kBttf: return p.focus ? T.accent : (p.tone == Tone::None || p.row ? T.text : (p.tone == Tone::Ok ? T.ok : T.bad));
    case kKitt: return kitt_lit(p) ? T.ink : T.text;
    case kIronMan:
      if (p.focus && p.tone == Tone::None) return T.ink;
      return p.tone != Tone::None ? lv_color_white() : T.text;
    case kHunter:
      if (red_key(p)) return p.tone == Tone::Ok ? lv_color_hex(0x120101) : (p.tone == Tone::Bad ? T.bad : T.text);
      return T.text;
    default: return T.text;
  }
}

const lv_img_dsc_t *knob(int d, const char *ic, Ink ink, bool focus, bool soft) {
  Key k{};
  k.kind = kKnob;
  k.a = (uint8_t)((uint8_t)ink | focus << 2 | soft << 3);
  k.w = (int16_t)d;
  memcpy(&k.c, ic, strlen(ic) < 4 ? strlen(ic) : 4);
  return image(k, d + 2 * kPad, d + 2 * kPad, false, true, [&](Art &a) {
    const float r = (float)d * 0.5f, cx = kPad + r, cy = kPad + r;
    const Rgb acc = rgb(P.accent);
    Rgb c = rgb(ink == Ink::Accent ? P.accent : (ink == Ink::Dim ? P.dim : P.text));
    if (s_theme == k60s) {
      a.disc(cx, cy + 3, r + 1, kBlack);
      shaded_disc(a, cx, cy, r, chrome);
      a.disc(cx, cy, r - 5, kBlack);
      shaded_disc(a, cx, cy, r - 6, dark);
      if (focus) a.ring(cx, cy, r - 8, 3, acc);
    } else if (s_theme == k70s) {
      a.disc(cx + 2, cy + 4, r + 2, kBlack);
      a.disc(cx, cy, r, hex(0x222424));
      for (int i = 0; i < 360; i += 12) a.tick(cx, cy, (float)i, r - 5, r, 2.5f, hex(night() ? 0x4a3a26 : 0x3f4242));
      shaded_disc(a, cx, cy, r - 7, rocker);
      if (focus) a.ring(cx, cy, r - 7, 4, acc);
    } else if (s_theme == k80s || s_theme == kKitt || pixels()) {
      Plate p;
      p.w = p.h = (int16_t)d;
      p.focus = focus;
      const uint8_t th = s_theme;
      paint_plate(a, p);
      if (th == kKitt && focus) c = rgb(plate_ink(p));
      if (pixels() || (th == k80s && ink == Ink::Text)) c = ink == Ink::Dim ? c : rgb(plate_ink(p));
    } else if (s_theme == kBttf) {
      a.disc(cx, cy + 3, r + 1, kBlack, 0.6f);
      a.disc(cx, cy, r, hex(0x4b5257));
      a.disc(cx, cy + 1, r - 1, hex(0xc3c9cd));
      a.disc(cx, cy, r - 5, hex(0x0a0a0b));
      if (focus) {
        a.disc(cx, cy, r - 5, mix(acc, hex(0x070606), 0.84f));
        a.ring(cx, cy, r - 9, 3, acc);
      }
    } else if (s_theme == kIronMan) {
      if (focus) a.disc(cx, cy, r + 4, acc, 0.28f);
      a.disc(cx, cy, r, focus ? acc : rgb(P.surface));
      if (!focus) a.ring(cx, cy, r - 1, 2, gauge::kHudDim);
      for (float t : {45.0f, 225.0f}) a.tick(cx, cy, t, r - 8, r - 1, 3, gauge::kHudGold);
      if (focus) c = rgb(T.ink);
    } else if (s_theme == kModern) {
      a.disc(cx, cy, r, hex(0x22282c));
      if (focus) a.ring(cx, cy, r - 1, 3, acc);
    } else {
      a.disc(cx, cy + 3, r, kBlack);
      a.disc(cx, cy, r, hex(0x5f7569));
      a.disc(cx, cy, r - 5, hex(focus ? 0xd3a24a : 0x8ea598));
      a.disc(cx, cy, r - 8, hex(0x171c1a));
    }
    icon(a, ic, cx, cy, (float)d * 0.5f, c);
    if (soft) {
      for (size_t i = 0, n = (size_t)a.s.w * (size_t)a.s.h; i < n; i++) a.s.px[i * 4 + 3] = (uint8_t)(a.s.px[i * 4 + 3] * 0.62f);
    }
  });
}

const lv_img_dsc_t *backdrop(Back b, Mark m, lv_color_t ring) {
  Key k{};
  k.kind = kBack;
  k.a = (uint8_t)b;
  k.b = (uint8_t)m;
  k.d = b == Back::Menu ? 0 : (uint32_t)ring.full + 1;
  k.look = s_look;
  if (!find(k) && b != Back::Menu) {  // full-screen pictures are big: at most two of the call card's
    Image **oldest = nullptr;
    int n = 0;
    for (Image **i = &s_images; *i; i = &(*i)->next) {
      if ((*i)->key.kind != kBack || (*i)->key.a == (uint8_t)Back::Menu) continue;
      n++;
      if (!oldest || (*i)->used < (*oldest)->used) oldest = i;
    }
    if (n >= 2) {
      Image *gone = *oldest;
      *oldest = gone->next;
      gone->next = nullptr;
      free_list(gone);
    }
  }
  return image(k, 800, 800, true, false, [&](Art &a) {
    const Rgb rc = rgb(ring);
    if (!red()) {
      paint_back(a, b, rc);
    } else {
      // The panel is turned red as a whole; the status ring and the telephone are already the red they should be.
      paint_back(a, b, hex(0x0d100f));
      for (size_t i = 0, n = (size_t)a.s.w * (size_t)a.s.h; i < n; i++) {
        uint8_t *p = a.s.px + i * 3;
        const Rgb r = lit_red(Rgb{(float)p[0], (float)p[1], (float)p[2]}, true);
        p[0] = (uint8_t)r.r;
        p[1] = (uint8_t)r.g;
        p[2] = (uint8_t)r.b;
      }
      if (b != Back::Menu) a.ring(400, 400, 356, 4, rc);
    }
    if (m == Mark::Phone) phone_mark(a, rgb(s_theme == kKitt ? T.bad : T.accent));
    else if (m == Mark::Bluetooth) icon(a, "\xEE\x86\xA7", 400, 188, 56, rgb(T.accent));
  });
}

lv_color_t level_ink(int level) {
  if (level == 0) return T.ok;
  if (level == 2) return T.bad;
  if (s_theme == k60s && night()) return lv_color_hex(0xffb347);
  return T.accent;
}

const lv_img_dsc_t *lamp(int level) {
  Key k{};
  k.kind = kLamp;
  k.a = (uint8_t)level;
  return image(k, kLampSize, kLampSize, false, false, [&](Art &a) {
    const float x = kLampSize * 0.5f, y = x;
    const Rgb c = s_theme == kFallout && level == 0 ? hex(0x2fae5c) : rgb(level_ink(level));
    switch (s_theme) {
      case k60s: jewel(a, x, y, 7, c); break;
      case k70s: a.rect(x - 8, y - 5, 16, 10, c, 2); break;
      case k80s:
        for (int i = 0; i < 3; i++) a.slant(x - 11 + 7 * (float)i, y - 8, 5, 16, 2, c);
        break;
      case kModern: a.disc(x, y, 6, c); break;
      case kFallout:
      case kHellfire:
        a.rect(x - 10, y - 10, 20, 20, kBlack);
        a.rect(x - 5, y - 5, 10, 10, c);
        if (s_theme == kHellfire) a.rect(x - 5, y - 5, 5, 5, mix(c, kWhite, 0.45f));
        break;
      case kBttf:
        a.disc(x, y, 10, hex(0x4b5257));
        a.disc(x, y, 7.5f, c);
        a.disc(x - 2.5f, y - 2.5f, 2.2f, kWhite, 0.7f);
        break;
      case kIronMan: {  // a hexagon
        float o[6][2], i6[6][2];
        for (int j = 0; j < 6; j++) {
          const float at = 60 * (float)j + 30;
          o[j][0] = a.X(polar_x(x, 11, at));
          o[j][1] = a.Y(polar_y(y, 11, at));
          i6[j][0] = a.X(polar_x(x, 8, at));
          i6[j][1] = a.Y(polar_y(y, 8, at));
        }
        gauge::poly(a.s, o, 6, gauge::kHudDim);
        gauge::poly(a.s, i6, 6, c);
        break;
      }
      case kKitt:
        a.rect(x - 11, y - 7, 22, 14, kBlack, 4);
        a.rect(x - 9, y - 5, 18, 10, c, 3);
        break;
      default:
        a.disc(x, y, 9, art(red() ? 0x5f7569 : 0x8ea598));
        a.disc(x, y, 6.5f, red() ? (level ? hex(0xff5a44) : hex(0x170302)) : c);  // red: only a problem's lamp is lit
    }
  });
}

const lv_img_dsc_t *toggle(bool on) {
  Key k{};
  k.kind = kToggle;
  k.a = on;
  return image(k, kToggleW, kToggleH, false, true, [&](Art &a) {
    const float x = kToggleW * 0.5f, y = kToggleH * 0.5f, s = on ? 1 : -1;
    const Rgb c = rgb(P.accent);
    switch (s_theme) {
      case k60s:
        shaded_rect(a, x - 34, y - 17, 68, 34, 17, chrome);
        a.rect(x - 30, y - 13, 60, 26, on ? mix(c, kBlack, 0.25f) : hex(0x14110d), 13);
        a.disc(x + 17 * s, y + 1, 15, kBlack);
        shaded_disc(a, x + 17 * s, y, 14, chrome);
        a.disc(x + 17 * s, y, 8, night() ? hex(0x5b7a67) : hex(0xe9ecef));
        break;
      case k70s:
        a.rect(x - 35, y - 18, 70, 36, kBlack, 4);
        a.rect(x - 33, y - 16, 33, 32, hex(on ? 0x1a1b1b : 0x3a3d3d), 2);
        a.rect(x, y - 16, 33, 32, hex(on ? 0x3a3d3d : 0x1a1b1b), 2);
        a.rect(x + 6, y - 3, 21, 6, on ? c : hex(0x0a0a0a), 1);
        a.rect(x - 26, y - 2, 18, 4, hex(0x0a0a0a), 1);
        break;
      case k80s:
        for (int i = 0; i < 4; i++) a.slant(x - 30 + 16 * (float)i, y - 15, 12, 30, 4, on && i > 1 ? c : hex(0x1c4a45));
        break;
      case kModern:
        a.rect(x - 32, y - 17, 64, 34, on ? c : rgb(P.line), 17);
        a.disc(x + 15 * s, y, 13, on ? kWhite : rgb(P.dim));
        break;
      case kFallout: a.text(&elc_vt_36, on ? "[ON]" : "[OFF]", x, y, Align::Center, on ? c : rgb(P.dim)); break;
      case kHellfire: {
        a.rect(x - 35, y - 20, 70, 40, kBlack);
        a.rect(x - 30, y - 15, 60, 30, hex(0x1d1915));
        if (on) a.rect(x - 30, y - 15, 30, 30, hex(0x3f7d18));
        else a.rect(x, y - 15, 30, 30, hex(0x6b1410));
        const float q = on ? x : x - 30;
        a.rect(q, y - 15, 30, 30, hex(0x8d8270));
        a.rect(q, y - 15, 30, 5, hex(0xd6cbb2));
        a.rect(q, y + 10, 30, 5, hex(0x4b443a));
        a.rect(q + 10, y - 5, 5, 10, hex(0x4b443a));
        break;
      }
      case kBttf:
        a.rect(x - 35, y - 18, 70, 36, hex(0xc3c9cd), 5);
        a.rect(x - 32, y - 15, 64, 30, hex(0x0a0a0b), 3);
        a.rect(x + 1, y - 13, 29, 26, on ? rgb(P.ok) : hex(0x1a1d20), 2);
        a.rect(x - 30, y - 13, 29, 26, on ? hex(0x1a1d20) : rgb(P.bad), 2);
        break;
      case kIronMan: {
        auto box = [&](float bx, float by, float bw, float bh, float be, Rgb f, Rgb line, float t) {
          gauge::hud_box(a.s, a.X(bx), a.Y(by), bw * a.k, bh * a.k, be * a.k, f, line, t * a.k);
        };
        box(x - 36, y - 18, 72, 36, 10, rgb(P.surface), on ? c : gauge::kHudDim, 2);
        box(on ? x + 1 : x - 31, y - 13, 30, 26, 6, on ? c : hex(0x1f4a5c), c, 0);
        break;
      }
      case kKitt:
        gauge::kitt_pad(a.s, a.X(x - 36), a.Y(y - 18), 35 * a.k, 36 * a.k, a.k, rgb(P.bad), !on);
        gauge::kitt_pad(a.s, a.X(x + 1), a.Y(y - 18), 35 * a.k, 36 * a.k, a.k, rgb(P.ok), on);
        break;
      default: {  // a bat-handle switch and its light
        const float tx = x + 14, dy = on ? -1 : 1;
        a.disc(tx, y, 17, hex(0x5f7569));
        a.disc(tx, y, 13, hex(0x171c1a));
        const float up[4][2] = {{tx - 8, y - 20}, {tx + 8, y - 20}, {tx + 5, y}, {tx - 5, y}};
        const float dn[4][2] = {{tx - 5, y}, {tx + 5, y}, {tx + 8, y + 20}, {tx - 8, y + 20}};
        a.poly(on ? up : dn, 4, hex(0xc9ced3));
        a.disc(tx, y + 20 * dy, 8, hex(0xf1efe4));
        a.ring(tx - 34, y, 10, 2, hex(0x8ea598));
        a.disc(tx - 34, y, 8, on ? hex(0x58d68a) : hex(0x1a2420));
      }
    }
  });
}

const lv_img_dsc_t *dot(bool on) {
  Key k{};
  k.kind = kDot;
  k.a = on;
  return image(k, kMarkSize, kMarkSize, false, true, [&](Art &a) {
    const float m = kMarkSize * 0.5f;
    const Rgb c = rgb(on ? P.accent : P.line);
    if (s_theme == k60s && on) jewel(a, m, m, 9, c);
    else if (s_theme == kBttf) {
      a.disc(m, m, on ? 8 : 5, hex(0x333b41));
      a.disc(m, m, on ? 6 : 3.5f, on ? c : gauge::kLedAmber.off);
    } else if (s_theme == kIronMan) {
      const float d = on ? 9 : 5, q[4][2] = {{a.X(m), a.Y(m - d)}, {a.X(m + d), a.Y(m)}, {a.X(m), a.Y(m + d)}, {a.X(m - d), a.Y(m)}};
      gauge::poly(a.s, q, 4, on ? gauge::kHudGold : rgb(P.line));
    } else if (pixels()) a.rect(m - (on ? 7 : 4), m - (on ? 7 : 4), on ? 14 : 8, on ? 14 : 8, c);
    else a.disc(m, m, on ? 7 : 4, s_theme == kHunter && !on ? hex(0x5f7569) : c);
  });
}

const lv_img_dsc_t *flame() {
  Key k{};
  k.kind = kFlame;
  return image(k, kFlameW, kFlameH, false, false, [&](Art &a) {
    static const uint32_t kC[4] = {0xffd84a, 0xf9a51c, 0xf06a12, 0xd9330f};
    for (int i = 0; i < 4; i++) a.rect(2 + 5 * (float)i, 22 - 5 * (float)(4 - i), 5, 10 * (float)(4 - i), hex(kC[i]));
  });
}

const lv_img_dsc_t *mini(uint8_t t, bool chosen) { return paint_mini(t, chosen); }

const lv_img_dsc_t *bright_dial() {
  Key k{};
  k.kind = kBright;
  return image(k, kDialSize, kDialSize, false, true, [&](Art &a) {
    constexpr float m = kDialSize * 0.5f;
    auto at = [](float t) { return -135 + 270 * t; };
    const Rgb text = rgb(P.text), dim = rgb(P.dim);
    switch (s_theme) {
      case k60s:
        shaded_disc(a, m, m, 172, chrome);
        a.disc(m, m, 164, kBlack);
        a.disc(m, m, 162, hex(night() ? 0x0c1610 : 0x14110d));
        for (int i = 0; i < 31; i++) a.tick(m, m, at((float)i / 30), i % 3 ? 144 : 134, 156, i % 3 ? 2 : 4, i % 3 ? dim : text);
        break;
      case k70s:
        a.disc(m, m, 172, hex(0x050505));
        a.disc(m, m, 166, hex(night() ? 0x1a140d : 0x161717));
        for (int i = 0; i < 21; i++) a.tick(m, m, at((float)i / 20), i % 2 ? 142 : 132, 160, i % 2 ? 3 : 8, text);
        break;
      case k80s:
        for (int i = 0; i < 27; i++) a.tick(m, m, at(((float)i + 0.5f) / 27), 134, 168, 22, hex(0x0f302d));
        break;
      case kModern: a.arc(m, m, 155, 22, -135, 135, rgb(P.line)); break;
      case kFallout:
        a.outline(2, 160, 356, 76, hex(0x2fae5c), 3);
        for (int i = 0; i < 10; i++) a.rect(12 + 34.2f * (float)i, 170, 28, 56, hex(0x0a3317));
        break;
      case kHellfire:
        for (int y = -35; y < 35; y++) {
          for (int x = -36; x < 36; x++) {
            const float dx = (float)x + 0.5f, dy = (float)y + 0.5f, r = gauge::vlen(dx, dy), an = gauge::angle_of(dx, dy, 0, 0);
            if (r < 26 || r >= 34 || fabsf(an) > 136) continue;
            const float u = (an + 135) / 13.5f, in = u - floorf(u);
            Rgb c = hex(0x0c0908);
            if (in > 0.12f && in < 0.88f && r >= 27 && r < 33 && u >= 0 && u < 20) {
              c = r > 31.6f ? hex(0x6c5f58) : (r < 28.2f ? hex(0x241812) : hex(0x33231a));
            }
            a.rect(m + 5 * (float)x, m + 5 * (float)y, 5, 5, c);
          }
        }
        break;
      case kBttf:
        a.arc(m, m, 155, 34, -138, 138, hex(0xc3c9cd));
        a.arc(m, m, 155, 28, -137, 137, hex(0x070606));
        for (int i = 0; i < 30; i++) a.tick(m, m, at(((float)i + 0.5f) / 30), 145, 165, 15, gauge::kLedAmber.off);
        break;
      case kIronMan:
        a.arc(m, m, 172, 2, -138, 138, gauge::kHudDim);
        for (int i = 0; i < 24; i++) a.tick(m, m, at(((float)i + 0.5f) / 24), 138, 160, 8, gauge::kHudFaint);
        for (int i = 0; i <= 4; i++) a.tick(m, m, at((float)i / 4), 120, 130, 3, gauge::kHudDim);
        break;
      case kKitt:
        for (int i = 0; i < 30; i++) {
          const gauge::Led &c = i < 15 ? gauge::kKittGreen : (i < 24 ? gauge::kKittAmber : gauge::kKittRed);
          a.tick(m, m, at(((float)i + 0.5f) / 30), 150, 172, 16, c.off);
          a.tick(m, m, at(((float)i + 0.5f) / 30), 128, 144, 13.5f, c.off);
        }
        break;
      default:  // a panel rheostat
        a.disc(m, m, 172, hex(0x5f7569));
        a.disc(m, m, 168, hex(0x8ea598));
        for (int i = 0; i < 21; i++) a.tick(m, m, at((float)i / 20), i % 2 ? 148 : 140, 160, i % 2 ? 2.5f : 5, hex(0x141a17));
        a.disc(m, m + 4, 116, hex(0x3f5048));
        a.disc(m, m, 112, hex(0x171c1a));
        for (int i = 0; i < 360; i += 15) a.tick(m, m, (float)i, 104, 112, 5, hex(0x2c3531));
    }
  });
}

const lv_img_dsc_t *clock_dial() {
  Key k{};
  k.kind = kClock;
  return image(k, kClockSize, kClockSize, false, true, [&](Art &a) {
    constexpr float m = kClockSize * 0.5f;
    const Rgb text = rgb(P.text);
    if (s_theme == k60s) {
      shaded_disc(a, m, m, 118, chrome);
      a.disc(m, m, 111, kBlack);
      a.disc(m, m, 109, hex(night() ? 0x0c1610 : 0x14110d));
      for (int i = 0; i < 12; i++) a.tick(m, m, 30 * (float)i, i % 3 ? 96 : 90, 104, i % 3 ? 2.5f : 5, text);
    } else {
      a.disc(m, m, 118, hex(0x050505));
      a.disc(m, m, 113, hex(night() ? 0x1a140d : 0x161717));
      for (int i = 0; i < 60; i++) a.tick(m, m, 6 * (float)i, i % 5 ? 98 : 84, 108, i % 5 ? 2 : 8, text);
    }
  });
}

namespace {
const lv_img_dsc_t *paint_mini(uint8_t t, bool chosen) {
  Key k{};
  k.kind = kMini;
  k.a = t;
  k.b = chosen;
  return image(k, kMiniSize, kMiniSize, false, true, [&](Art &full) {
    // ten themes take three rows: each dial is drawn at a little over 4/5 of its old size
    Art a{full.s, full.k * (kMiniSize / 178.0f), 0, 0};
    constexpr float m = 89, r = 57;
    const UiTheme q = ui_theme(t);
    const Rgb bg = rgb(q.bg), text = rgb(q.text), acc = rgb(q.accent);
    if (chosen) a.ring(m, m, 70, 7, rgb(P.accent));
    const lv_font_t *f = &elc_bc_34;
    switch (t) {
      case k60s:
        a.disc(m, m, r, hex(0xc9ced3));
        a.disc(m, m, r - 5, hex(0x5c6268));
        a.disc(m, m, r - 8, bg);
        for (int i = 0; i < 360; i += 30) a.tick(m, m, (float)i, r - 15, r - 9, 2, text);
        break;
      case k70s:
        a.disc(m, m, r, hex(0x2a2c2c));
        a.disc(m, m, r - 4, hex(0x101111));
        for (int i = 0; i < 360; i += 30) a.tick(m, m, (float)i, r - 13, r - 5, 4, text);
        f = &elc_bs_34;
        break;
      case k80s:
        a.disc(m, m, r, bg);
        for (int i = 0; i < 360; i += 15) a.tick(m, m, (float)i + 7.5f, r - 13, r - 3, 9, i < 120 ? acc : (i < 225 ? rgb(q.ok) : hex(0x123a36)));
        f = &elc_sa_38;
        break;
      case kModern:
        a.disc(m, m, r, bg);
        a.arc(m, m, r - 6, 5, 60, 135, rgb(q.line));
        a.arc(m, m, r - 6, 5, -135, 60, acc);
        f = &elc_sa_38;
        break;
      case kFallout:
        a.disc(m, m, r, hex(0x04180b));
        a.ring(m, m, r - 5, 2.5f, text);
        f = &elc_vt_56;
        break;
      case kHellfire:
        a.disc(m, m, r, hex(0x4b443a));
        a.disc(m, m, r - 5, hex(0x0c0908));
        for (int i = 0; i < 360; i += 18) a.tick(m, m, (float)i + 9, r - 14, r - 6, 12, hex(i < 120 ? 0xd9330f : (i < 240 ? 0xf06a12 : 0xf9a51c)));
        a.disc(m, m, r - 15, bg);
        f = &elc_vt_56;
        break;
      case kBttf:
        a.disc(m, m, r, hex(0xa7adb2));
        for (int d = -49; d <= 49; d += 7) {
          const float q = sqrtf(r * r - (float)(d * d));
          a.rect(m - q, m + (float)d, 2 * q, 1.2f, kWhite, 0, 0.25f);
        }
        for (int i = -112; i <= 112; i += 14) a.tick(m, m, (float)i, r - 12, r - 4, 7, (i < 0 ? gauge::kLedGreen : (i < 70 ? gauge::kLedAmber : gauge::kLedRed)).on);
        a.rect(m - 32, m - 22, 64, 37, hex(0x22262a), 4);
        a.rect(m - 30, m - 20, 60, 33, hex(0x070606), 3);
        gauge::text(a.s, f, "Aa", a.X(m), a.Y(m - 4), Align::Center, gauge::kLedRed.on);
        a.rect(m - 18, m + 20, 36, 6, hex(0xb01f1b), 1);
        return;
      case kKitt:
        a.disc(m, m, r, bg);
        for (int i = -112; i <= 112; i += 9) {
          const Rgb c = (i < -20 ? gauge::kKittGreen : (i < 55 ? gauge::kKittAmber : gauge::kKittRed)).on;
          a.tick(m, m, (float)i, r - 8, r - 1, 5.5f, c);
          a.tick(m, m, (float)i, r - 14, r - 10, 4.5f, c);
        }
        gauge::text(a.s, &elc_sa_38, "Aa", a.X(m), a.Y(m - 4), Align::Center, text);
        for (int i = 0; i < 5; i++) a.rect(m - 20 + 8.4f * (float)i, m + 18, 6.4f, 6, mix(rgb(q.bad), bg, 0.38f * (float)abs(i - 2)), 1);
        return;
      case kIronMan:
        gauge::fill_annulus(a.s, Box{0, 0, (float)a.s.w, (float)a.s.h}, a.X(m), a.Y(m), 0, r * a.k, [&](float x, float y, Rgb &o) {
          const float u = x / a.k - m, v = y / a.k - m, d = gauge::vlen(u, v), at = fabsf(gauge::angle_of(u, v, 0, 0));
          o = at < 25 || at > 155 ? mix(hex(0xfff0b0), hex(0xb07818), clampf((u + v) / (2 * r) + 0.5f, 0, 1))
                                  : mix(hex(0xff5a52), hex(0x7a0810), clampf((u + v) / (2 * r) + 0.5f, 0, 1));
          return cover((d - r) * a.k);
        });
        a.disc(m, m, r - 9, hex(0x04131b));
        a.ring(m, m, r - 13, 1.5f, gauge::kHudDim);
        f = &elc_sa_38;
        break;
      default:
        a.disc(m, m, r, hex(0x8ea598));
        a.disc(m, m, r - 9, hex(0xd3a24a));
        a.disc(m, m, r - 11, bg);
        for (int i = 22; i < 360; i += 45) a.disc(polar_x(m, r - 4.5f, (float)i), polar_y(m, r - 4.5f, (float)i), 2, hex(0x5f7569));
        f = &elc_np_32;
    }
    gauge::text(a.s, f, "Aa", a.X(m), a.Y(m - 4), Align::Center, text);
    a.rect(m - 18, m + 17, 36, 5, acc, t == kFallout || t == kHellfire || t == k80s ? 0 : 2);
  });
}
}  // namespace

// ---------------------------------------------------------------- live pixel numerals

void pixel_number(LivePen &p, float cx, float y, const char *s, int k, Ramp r) {
  // Drawn into a small cell picture once per text, then only copied.
  constexpr int kN = gauge::kCells;
  constexpr uint16_t kClear = 0x0020;
  static constexpr gauge::PixelRamp kRed = {0xff8a5c, 0xe0261a, 0xb8140e, 0x7a0a08}, kAmber = {0xffd84a, 0xf9a51c, 0xf06a12, 0xa83a08};
  static uint16_t *cells = nullptr;
  static char last[12] = "";
  static int last_k = 0;
  static Ramp last_r = Ramp::Red;
  const int rows = 9 * k + 4;
  if (!cells) cells = (uint16_t *)lv_mem_alloc((size_t)kN * kN * 2);
  if (!cells) return;
  if (strcmp(last, s) != 0 || last_k != k || last_r != r) {
    snprintf(last, sizeof(last), "%s", s);
    last_k = k;
    last_r = r;
    for (int i = 0; i < kN * rows; i++) cells[i] = kClear;
    gauge::PixelCanvas c;
    c.b = cells;
    c.number(80, 1, s, k, r == Ramp::Red ? kRed : kAmber);
  }
  const float q = 5 * p.k, ox = p.X(cx) - 80 * q, oy = p.Y(y) - q;
  for (int j = 0; j < rows; j++) {
    const float y0 = oy + (float)j * q;
    if (y0 + q < (float)p.s.clip_y0 || y0 > (float)p.s.clip_y1) continue;
    for (int i = 0; i < kN; i++) {
      const uint16_t c = cells[j * kN + i];
      if (c == kClear) continue;
      const float x0 = ox + (float)i * q;
      if (x0 + q < (float)p.s.clip_x0 || x0 > (float)p.s.clip_x1) continue;
      gauge::fill(p.s, Box{x0, y0, x0 + q, y0 + q}, [&](float u, float v, Rgb &o) {
        o = gauge::px_rgb(c);
        return clampf(fminf(u + 0.5f, x0 + q) - fmaxf(u - 0.5f, x0), 0, 1) * clampf(fminf(v + 0.5f, y0 + q) - fmaxf(v - 0.5f, y0), 0, 1);
      });
    }
  }
}

// ---------------------------------------------------------------- figures

namespace {
/** Sizes of the theme's figures: cell, stroke or colon width, and the room between. */
struct Fig {
  float w, h, t, gap, colon;
};
Fig fig(bool big) {
  if (s_theme == k80s) return big ? Fig{52, 92, 12, 20, 12} : Fig{30, 52, 7, 14, 7};
  if (s_theme == kBttf) return big ? Fig{52, 92, 11, 16, 12} : Fig{30, 52, 7, 11, 9};
  if (s_theme == kKitt) return big ? Fig{52, 92, 11, 16, 12} : Fig{30, 52, 7, 11, 7};
  if (s_theme == kHunter) return big ? Fig{78, 116, 0, 0, 36} : Fig{34, 50, 0, 0, 18};
  return big ? Fig{70, 90, 0, 10, 30} : Fig{35, 45, 0, 5, 15};
}
}  // namespace

float figures_half(const char *s, bool big) {
  const Fig f = fig(big);
  float w = -f.gap;
  for (; *s; s++) w += (*s == ':' ? f.colon : f.w) + f.gap;
  return w * 0.5f;
}

void figures(LivePen &p, float cx, float cy, const char *s, bool big) {
  const Fig f = fig(big);
  if (s_theme == kHellfire) {
    pixel_number(p, cx, cy - f.h * 0.5f, s, big ? 2 : 1, big ? Ramp::Red : Ramp::Amber);
    return;
  }
  const bool bttf = s_theme == kBttf, kitt = s_theme == kKitt, segments = s_theme == k80s || bttf || kitt;
  const gauge::Led led = kitt ? gauge::kKittRed : (big ? gauge::kLedGreen : gauge::kLedAmber);  // not the 80s
  const Rgb accent = bttf || kitt ? led.on : rgb(T.accent), ghost = bttf || kitt ? led.off : hex(0x0a1f1d);
  const float slant = bttf ? 0 : gauge::kSegSlant;
  const float y = cy - f.h * 0.5f;
  float x = cx - figures_half(s, big);
  if (bttf) {  // in a window
    const float q = big ? 14 : 12, v = big ? 12 : 8;
    p.rect(x - q, y - v, 2 * (cx - x + q), f.h + 2 * v, hex(0x4b5257), 7);
    p.rect(x - q + 2, y - v + 2, 2 * (cx - x + q) - 4, f.h + 2 * v - 4, hex(0x070606), 5);
  }
  for (; *s; s++) {
    if (*s == ':') {
      if (segments && !bttf) {
        for (float v = 0.3f; v < 0.8f; v += 0.4f) p.rect(x + f.h * (1 - v) * 0.12f, y + f.h * v - f.t * 0.5f, f.t, f.t, accent);
      } else {
        const float r = bttf ? (big ? 6 : 4.5f) : (big ? 7 : 3.5f), d = big ? 20 : 9;
        p.disc(x + f.colon * 0.5f, cy - d, r, accent);
        p.disc(x + f.colon * 0.5f, cy + d, r, accent);
      }
      x += f.colon + f.gap;
      continue;
    }
    if (segments) {
      gauge::seven_seg(p.s, p.X(x), p.Y(y), f.w * p.k, f.h * p.k, f.t * p.k, 0x7F, ghost, slant);
      gauge::seven_seg(p.s, p.X(x), p.Y(y), f.w * p.k, f.h * p.k, f.t * p.k, gauge::seven_seg_bits(*s), accent, slant);
    } else {  // a drum behind its window
      const char one[2] = {*s, 0};
      p.rect(x - 5, y - 5, f.w + 10, f.h + 10, red() ? hex(0x4a0f0a) : hex(0x5f7569), 4);
      p.rect(x + 0.8f, y, f.w - 1.6f, f.h, red() ? hex(0x1c0403) : hex(0x1a1f1d));
      p.text(big ? &elc_np_128d : &elc_np_44, one, x + f.w * 0.5f, cy, Align::Center, rgb(T.text));
      p.rect(x, y, f.w, f.h * 0.16f, kBlack, 0, 0.55f);
      p.rect(x, y + f.h * 0.84f, f.w, f.h * 0.16f, kBlack, 0, 0.55f);
    }
    x += f.w + f.gap;
  }
}

// ---------------------------------------------------------------- objects

namespace {
int px(float u) { return (int)lroundf(u * s_k); }

lv_color_t role_ink(const Plate *p, Role r) {
  if (p) {
    if (r == Role::Main || p->chosen || (s_theme == kFallout && p->focus) || (s_theme == kKitt && kitt_lit(*p)) ||
        (s_theme == kIronMan && (p->focus || p->tone != Tone::None)))
      return plate_ink(*p);
    if (s_theme == kHellfire) {  // on steel
      static constexpr uint32_t kOn[5] = {0, 0xd8ccb2, 0xffd84a, 0xa6e85a, 0xffb09a};
      return lv_color_hex(kOn[(uint8_t)r]);
    }
  }
  switch (r) {
    case Role::Dim: return T.dim;
    case Role::Accent: return T.accent;
    case Role::Ok: return T.ok;
    case Role::Bad: return T.bad;
    default: return T.text;
  }
}

Plate *plate_of(lv_obj_t *o) { return (Plate *)lv_obj_get_user_data(o); }

/** The image, and the colour of every text on it. In Fallout the pointer of a chosen row pushes its text along. */
void dress(lv_obj_t *o) {
  const Plate &p = *plate_of(o);
  const lv_img_dsc_t *img = plate(p);
  if (img) lv_obj_set_style_bg_img_src(o, img, 0);
  bool first = true;
  for (uint32_t i = 0; i < lv_obj_get_child_cnt(o); i++) {
    lv_obj_t *c = lv_obj_get_child(o, (int32_t)i);
    if (!lv_obj_check_type(c, &lv_label_class)) continue;
    lv_obj_set_style_text_color(c, role_ink(&p, (Role)(uintptr_t)lv_obj_get_user_data(c)), 0);
    if (first && p.row && s_theme == kFallout) lv_obj_set_style_translate_x(c, p.focus ? px(22) : 0, 0);
    first = false;
  }
}

lv_obj_t *bare(lv_obj_t *parent, float x, float y, float w, float h) {
  lv_obj_t *o = lv_obj_create(parent);
  lv_obj_remove_style_all(o);
  lv_obj_set_pos(o, (lv_coord_t)px(x), (lv_coord_t)px(y));
  lv_obj_set_size(o, (lv_coord_t)px(w), (lv_coord_t)px(h));
  lv_obj_clear_flag(o, (lv_obj_flag_t)(LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE));
  return o;
}

void pressable(lv_obj_t *o, lv_event_cb_t cb, void *ud) {
  if (!cb) return;
  lv_obj_add_flag(o, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_set_style_bg_img_recolor(o, T.text, LV_STATE_PRESSED);
  lv_obj_set_style_bg_img_recolor_opa(o, LV_OPA_30, LV_STATE_PRESSED);
  lv_obj_add_event_cb(o, cb, LV_EVENT_CLICKED, ud);
}
}  // namespace

lv_obj_t *button(lv_obj_t *parent, float x, float y, const Plate &p, lv_event_cb_t cb, void *ud) {
  lv_obj_t *o = bare(parent, x - kPad, y - kPad, (float)(p.w + 2 * kPad), (float)(p.h + 2 * kPad));
  Plate *own_p = (Plate *)lv_mem_alloc(sizeof(Plate));
  *own_p = p;
  lv_obj_set_user_data(o, own_p);
  lv_obj_add_event_cb(o, [](lv_event_t *e) { lv_mem_free(plate_of(lv_event_get_target(e))); }, LV_EVENT_DELETE, nullptr);
  dress(o);
  pressable(o, cb, ud);
  return o;
}

lv_obj_t *words(lv_obj_t *o, const char *text, const lv_font_t *f, float x, float y, Align a, Role r, float max_w) {
  Plate *p = plate_of(o);
  lv_obj_t *l = lv_label_create(o);
  lv_obj_remove_style_all(l);
  lv_obj_set_style_text_font(l, f, 0);
  lv_obj_set_user_data(l, (void *)(uintptr_t)r);
  lv_obj_set_style_text_color(l, role_ink(p, r), 0);
  const float pad = p ? (float)kPad : 0.0f;
  const int lh = lv_font_get_line_height(f), w = px(max_w);
  if (max_w > 0) {
    lv_label_set_long_mode(l, LV_LABEL_LONG_DOT);
    lv_obj_set_size(l, (lv_coord_t)w, (lv_coord_t)lh);
    lv_obj_set_style_text_align(l, a == Align::Left ? LV_TEXT_ALIGN_LEFT : (a == Align::Right ? LV_TEXT_ALIGN_RIGHT : LV_TEXT_ALIGN_CENTER), 0);
    lv_obj_set_pos(l, (lv_coord_t)(px(x + pad) - (a == Align::Left ? 0 : (a == Align::Right ? w : w / 2))), (lv_coord_t)(px(y + pad) - lh / 2));
  } else {
    lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_pos(l, (lv_coord_t)px(x + pad), (lv_coord_t)(px(y + pad) - lh / 2));
    if (a == Align::Center) lv_obj_set_style_translate_x(l, LV_PCT(-50), 0);
    if (a == Align::Right) lv_obj_set_style_translate_x(l, LV_PCT(-100), 0);
  }
  lv_label_set_text(l, text);
  if (p && p->focus) dress(o);
  return l;
}

void set_role(lv_obj_t *l, Role r) {
  if ((Role)(uintptr_t)lv_obj_get_user_data(l) == r) return;
  lv_obj_set_user_data(l, (void *)(uintptr_t)r);
  lv_obj_set_style_text_color(l, role_ink(plate_of(lv_obj_get_parent(l)), r), 0);
}

void restyle(lv_obj_t *o, bool focus, bool chosen) {
  Plate *p = plate_of(o);
  if (p->focus == focus && p->chosen == chosen) return;
  p->focus = focus;
  p->chosen = chosen;
  dress(o);
}

lv_obj_t *round_button(lv_obj_t *parent, const char *ic, float cx, float cy, int d, lv_event_cb_t cb, void *ud) {
  const float r = (float)d * 0.5f + kPad;
  lv_obj_t *o = bare(parent, cx - r, cy - r, 2 * r, 2 * r);
  const lv_img_dsc_t *img = knob(d, ic);
  if (img) lv_obj_set_style_bg_img_src(o, img, 0);
  pressable(o, cb, ud);
  lv_obj_set_ext_click_area(o, (lv_coord_t)px(10));
  return o;
}

lv_obj_t *picture(lv_obj_t *parent, const lv_img_dsc_t *img, float cx, float cy, float w, float h) {
  lv_obj_t *o = bare(parent, cx - w * 0.5f, cy - h * 0.5f, w, h);
  if (img) lv_obj_set_style_bg_img_src(o, img, 0);
  return o;
}

size_t image_bytes() { return s_bytes; }
uint32_t last_paint_ms() { return s_paint_ms; }

}  // namespace skin
