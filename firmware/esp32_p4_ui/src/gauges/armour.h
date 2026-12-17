#pragma once

/**
 * Parts of the Iron Man theme shared by its faces, the menu and the call card: the red and gold armour round the rim,
 * the helmet display's glass inside it with its faint hexagon grid, and the display's boxes with cut corners. Sizes are
 * in pixels unless a function takes k (pixels to a design unit); the circle is the 800-unit square at the origin.
 */

#include <initializer_list>

#include "paint.h"

namespace gauge {

// The helmet display
constexpr Rgb kHudCyan = hex(0x6fe6ff), kHudWhite = hex(0xe8fbff), kHudDim = hex(0x2f8aa6), kHudFaint = hex(0x0f3a48),
              kHudPale = hex(0x7fb8cc), kHudBack = hex(0x02070a), kHudPanel = hex(0x061820);
// The armour, and the alarms
constexpr Rgb kHudGold = hex(0xf2b33d), kHudAlarm = hex(0xff4a3a), kHudAlarmText = hex(0xffd0c8), kHudAlarmBack = hex(0x3a0606),
              kHudAlarmFill = hex(0xa3141c);
/** The display's glass reaches this far; the armour starts at kArmourIn. */
constexpr float kHudGlassR = 346, kArmourIn = 352;

namespace armour_detail {
struct Stop {
  float t;
  uint32_t c;
};
inline Rgb ramp(const Stop *s, int n, float t) {
  if (t <= s[0].t) return hex(s[0].c);
  for (int i = 1; i < n; i++) {
    if (t <= s[i].t) return mix(hex(s[i - 1].c), hex(s[i].c), (t - s[i - 1].t) / (s[i].t - s[i - 1].t));
  }
  return hex(s[n - 1].c);
}
constexpr Stop kRed[] = {{0, 0xff5a52}, {0.22f, 0xc0121c}, {0.5f, 0x5e050b}, {0.74f, 0xb3101a}, {1, 0xe8343a}};
constexpr Stop kGold[] = {{0, 0xfff0b0}, {0.35f, 0xe2a338}, {0.65f, 0x8a5a12}, {1, 0xf4cc6a}};
/** Red lacquer across the square, upper left light to lower right. u, v in units. */
inline Rgb red_at(float u, float v) { return ramp(kRed, 5, clampf(((u - 80) * 640 + v * 800) / 1049600.0f, 0, 1)); }
inline Rgb gold_at(float u, float v) { return ramp(kGold, 4, clampf((u + v) / 1600.0f, 0, 1)); }
}  // namespace armour_detail

/** The armour: black outside, then a red ring from kArmourIn to the edge with gold plates at the top and the bottom (as
 *  on the faceplate), panel seams, a gold trim inside. Paints over everything in the square. */
inline void armour(Canvas888 &c, float k) {
  using namespace armour_detail;
  const float cx = 400 * k, cy = 400 * k;
  fill(c, Box{0, 0, (float)c.w, (float)c.h}, [&](float, float, Rgb &o) {
    o = Rgb{0, 0, 0};
    return 1.0f;
  });
  fill_annulus(c, Box{0, 0, 800 * k, 800 * k}, cx, cy, 351 * k, 400 * k, [&](float x, float y, Rgb &o) {
    const float r = vlen(x - cx, y - cy) / k, a = angle_of(x, y, cx, cy);
    const float cov = cover((r - 399.5f) * k) * cover((351 - r) * k);
    if (cov <= 0) return 0.0f;
    const float u = x / k, v = y / k, aa = fabsf(a);
    const bool gold = aa < 23 || aa > 157;
    Rgb col = gold ? gold_at(u, v) : red_at(u, v);
    // a rounded plate: lighter along its middle, darker at both edges
    const float across = clampf((r - 352) / 48, 0, 1), bulge = sinf(across * kPi);
    col = mul(col, 0.62f + 0.48f * bulge);
    if (aa < 60) col = mix(col, Rgb{255, 255, 255}, 0.16f * cover(fabsf(r - 393) * k - 2.5f * k) * (1 - aa / 60));
    if (aa > 120) col = mix(col, Rgb{0, 0, 0}, 0.3f * cover(fabsf(r - 358) * k - 4 * k) * ((aa - 120) / 60));
    // seams between the plates
    for (float s : {23.0f, 68.0f, 112.0f, 157.0f}) {
      const float d = fabsf(aa - s) * kPi / 180 * r * k;
      col = mix(col, hex(0x200104), cover(d - 1.75f * k));
      const float dl = fabsf(aa - s - (a < 0 ? -0.7f : 0.7f)) * kPi / 180 * r * k;
      col = mix(col, hex(0xffb0a8), 0.45f * cover(dl - 0.6f * k));
    }
    o = col;
    return cov;
  });
  ring_shaded(c, cx, cy, 348.5f * k, 355.5f * k, [&](float x, float y) { return armour_detail::gold_at(x / k, y / k); });
  ring(c, cx, cy, 346 * k, 349 * k, hex(0x120204));
}

/** The helmet display: dark glass lit from the middle (tint is the colour there), a faint grid of hexagons, a fine ring
 *  at the edge and a dashed one outside it. */
inline void hud_glass(Canvas888 &c, float k, Rgb tint = hex(0x0b2c3a), bool hexes = true) {
  using namespace armour_detail;
  const float cx = 400 * k, cy = 400 * k, gy = 372 * k, R = kHudGlassR * k;
  const Stop glass[] = {{0, 0}, {0.62f, 0x04131b}, {1, 0x02070a}};
  constexpr float s = 13, w = s * 1.7320508f, rin = w * 0.5f;
  const Rgb grid = hex(0x1d6a82);
  fill_annulus(c, box_circle(cx, cy, R + 1), cx, cy, 0, R, [&](float x, float y, Rgb &o) {
    const float cov = cover(vlen(x - cx, y - cy) - R);
    if (cov <= 0) return 0.0f;
    const float t = clampf(vlen(x - cx, y - gy) / (380 * k), 0, 1);
    o = t < glass[1].t ? mix(tint, hex(glass[1].c), t / glass[1].t) : mix(hex(glass[1].c), hex(glass[2].c), (t - glass[1].t) / (1 - glass[1].t));
    if (hexes) {
      // pointy-topped hexagons of side s: rows 1.5 s apart, every other row shifted by half a cell
      const float u = x / k, v = y / k;
      const int j0 = (int)floorf((v - s) / (1.5f * s));
      float best = 1e9f;
      for (int j = j0; j <= j0 + 1; j++) {
        const float off = (j & 1) ? 0.0f : w * 0.5f, hy = s + 1.5f * s * (float)j;
        const float hx = off + w * roundf((u - off) / w);
        const float dx = u - hx, dy = v - hy;
        best = fminf(best, fmaxf(fabsf(dx), fmaxf(fabsf(0.5f * dx + 0.8660254f * dy), fabsf(-0.5f * dx + 0.8660254f * dy))));
      }
      o = mix(o, grid, 0.22f * cover(fabsf(rin - best) * k - 0.5f * fmaxf(k, 0.8f)));
    }
    return cov;
  });
  ring(c, cx, cy, 337.25f * k, 338.75f * k, kHudDim, 0.6f);
  // dashes of 2 and 40 units with 9 between, along the circle
  const float rd = 341 * k;
  fill_annulus(c, box_circle(cx, cy, rd + 2 * k), cx, cy, rd - 1.5f * k, rd + 1.5f * k, [&](float x, float y, Rgb &o) {
    const float r = vlen(x - cx, y - cy), at = (angle_of(x, y, cx, cy) + 180) * kPi / 180 * 341;
    const float p = fmodf(at, 60);
    if (!((p >= 0 && p < 2) || (p >= 11 && p < 51))) return 0.0f;
    o = kHudCyan;
    return 0.5f * cover(fabsf(r - rd) - k);
  });
}

/** Corners of a box with cut corners of e, clockwise from the top left cut. */
inline void chamfer(float (*p)[2], float x, float y, float w, float h, float e) {
  const float q[8][2] = {{x + e, y}, {x + w - e, y}, {x + w, y + e}, {x + w, y + h - e}, {x + w - e, y + h}, {x + e, y + h}, {x, y + h - e}, {x, y + e}};
  for (int i = 0; i < 8; i++) {
    p[i][0] = q[i][0];
    p[i][1] = q[i][1];
  }
}
/** A filled box with cut corners and an edge of t in `line` (t = 0: none). */
template <class S>
void hud_box(S &s, float x, float y, float w, float h, float e, Rgb fill_c, Rgb line, float t, float opa = 1.0f) {
  float p[8][2];
  if (t > 0) {
    chamfer(p, x, y, w, h, e);
    poly(s, p, 8, line, opa);
  }
  chamfer(p, x + t, y + t, w - 2 * t, h - 2 * t, fmaxf(e - t * 0.414f, 0.0f));
  poly(s, p, 8, fill_c, opa);
}
/** Only the edge of such a box, over what is there. */
template <class S>
void hud_frame(S &s, float x, float y, float w, float h, float e, Rgb line, float t, float opa = 1.0f) {
  const float q[8][2] = {{x + e, y}, {x + w - e, y}, {x + w, y + e}, {x + w, y + h - e}, {x + w - e, y + h}, {x + e, y + h}, {x, y + h - e}, {x, y + e}};
  for (int i = 0; i < 8; i++) {
    const float *a = q[i], *b = q[(i + 1) % 8];
    seg(s, a[0], a[1], b[0], b[1], t, line, opa);
  }
}

/** A small triangle pointing at angle `psi` (0 = up) with its tip at (x, y), l long and w wide. */
template <class S>
void hud_arrow(S &s, float x, float y, float psi, float l, float w, Rgb c) {
  const float ux = sinf(rad(psi)), uy = -cosf(rad(psi)), bx = x - ux * l, by = y - uy * l;
  const float p[3][2] = {{x, y}, {bx - uy * w * 0.5f, by + ux * w * 0.5f}, {bx + uy * w * 0.5f, by - ux * w * 0.5f}};
  // clockwise on the screen whichever way it points
  const float cr = (p[1][0] - p[0][0]) * (p[2][1] - p[0][1]) - (p[1][1] - p[0][1]) * (p[2][0] - p[0][0]);
  if (cr > 0) {
    poly(s, p, 3, c);
  } else {
    const float q[3][2] = {{p[0][0], p[0][1]}, {p[2][0], p[2][1]}, {p[1][0], p[1][1]}};
    poly(s, q, 3, c);
  }
}

}  // namespace gauge
