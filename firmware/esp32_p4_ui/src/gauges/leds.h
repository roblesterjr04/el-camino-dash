#pragma once

/**
 * Parts shared by the BTTF and KITT themes, on their faces, in the menu and on the call card: LED figures in seven and
 * fourteen segments, the flux capacitor's light tubes, the red scanner and the voice box. The functions take either kind
 * of surface (paint.h); the Shapes at the end are the live versions for a face.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <initializer_list>

#include "widgets.h"

namespace gauge {

/** A lamp colour and the same lamp when it is off. */
struct Led {
  Rgb on, off;
};
// BTTF's time circuits
constexpr Led kLedRed{hex(0xff3b2f), hex(0x2a0c0a)}, kLedGreen{hex(0x4dff6a), hex(0x0b2410)}, kLedAmber{hex(0xffb02e), hex(0x2a1c08)};
// KITT
constexpr Led kKittRed{hex(0xff2a1a), hex(0x330b08)}, kKittAmber{hex(0xffb21e), hex(0x33240a)}, kKittGreen{hex(0x4fe04a), hex(0x0f2d0f)};

// ---------------------------------------------------------------- fourteen-segment letters

/** Segments a to n of a letter or digit, bit 0 = a: a top, b c right, d bottom, e f left, g h middle, i l upright,
 *  j k upper diagonals (right, left), m n lower ones. */
inline uint16_t seg14_bits(char ch) {
  static const char *const kL[26] = {"abcefgh", "abcdhil", "adef", "abcdil", "adefg", "aefg", "acdefh", "bcefgh", "adil",
                                     "bcde", "efgjm", "def", "bcefkj", "bcefkm", "abcdef", "abefgh", "abcdefm", "abefghm",
                                     "acdfgh", "ail", "bcdef", "efjn", "bcefnm", "kjnm", "kjl", "adjn"};
  static const char *const kN[10] = {"abcdef", "bc", "abdegh", "abcdgh", "bcfgh", "acdfgh", "acdefgh", "abc", "abcdefgh", "abcdfgh"};
  const char *p = ch >= 'A' && ch <= 'Z' ? kL[ch - 'A'] : (ch >= '0' && ch <= '9' ? kN[ch - '0'] : (ch == '-' ? "gh" : ""));
  uint16_t b = 0;
  for (; *p; p++) b |= (uint16_t)(1u << (*p - 'a'));
  return b;
}

/** One upright figure at x, y; w x h, stroke t, in pixels. */
template <class S>
void fourteen_seg(S &s, float x, float y, float w, float h, float t, uint16_t bits, Rgb c) {
  const float g = t * 0.14f, a = t * 0.5f, m = x + w * 0.5f, l = x + a, r = x + w - a, top = y + a, bot = y + h - a, my = y + h * 0.5f;
  auto flat = [&](float x0, float x1, float yy) {
    const float p[6][2] = {{x0 + a, yy - a}, {x1 - a, yy - a}, {x1, yy}, {x1 - a, yy + a}, {x0 + a, yy + a}, {x0, yy}};
    poly(s, p, 6, c);
  };
  auto up = [&](float xx, float y0, float y1) {
    const float p[6][2] = {{xx - a, y0 + a}, {xx, y0}, {xx + a, y0 + a}, {xx + a, y1 - a}, {xx, y1}, {xx - a, y1 - a}};
    poly(s, p, 6, c);
  };
  const float q = t * 0.62f;
  auto slope = [&](float x0, float y0, float x1, float y1) {
    const float dx = x1 - x0, dy = y1 - y0, n = a * 0.85f / vlen(dx, dy), nx = -dy * n, ny = dx * n;
    const float p[4][2] = {{x0 - nx, y0 - ny}, {x1 - nx, y1 - ny}, {x1 + nx, y1 + ny}, {x0 + nx, y0 + ny}};
    poly(s, p, 4, c);
  };
  auto has = [&](char k) { return (bits >> (k - 'a') & 1) != 0; };
  if (has('a')) flat(l + g, r - g, top);
  if (has('d')) flat(l + g, r - g, bot);
  if (has('g')) flat(l + g, m - g, my);
  if (has('h')) flat(m + g, r - g, my);
  if (has('f')) up(l, top + g, my - g);
  if (has('b')) up(r, top + g, my - g);
  if (has('e')) up(l, my + g, bot - g);
  if (has('c')) up(r, my + g, bot - g);
  if (has('i')) up(m, top + t * 0.6f, my - g);
  if (has('l')) up(m, my + g, bot - t * 0.6f);
  if (has('k')) slope(l + q, top + q, m - q * 0.35f, my - q * 0.45f);
  if (has('j')) slope(r - q, top + q, m + q * 0.35f, my - q * 0.45f);
  if (has('n')) slope(l + q, bot - q, m - q * 0.35f, my + q * 0.45f);
  if (has('m')) slope(r - q, bot - q, m + q * 0.35f, my + q * 0.45f);
}

// ---------------------------------------------------------------- flux capacitor

constexpr int kFluxBulbs = 6;
constexpr float kFluxPeriod = 1.2f;  // seconds for a pulse to run in and the next to start
/** Brightness of bulb j (0 nearest the middle) at time t in seconds: the pulses run inward. */
inline float flux_level(int j, float t) {
  float p = t / kFluxPeriod - 0.1f * (float)(kFluxBulbs - 1 - j);
  p -= floorf(p);
  if (p < 0.35f) return lerpf(1.0f, 0.12f, p / 0.35f);
  return p < 0.92f ? 0.12f : lerpf(0.12f, 1.0f, (p - 0.92f) / 0.08f);
}
/** Bulb j's brightness when charged (0 to 1): the dark between pulses fills in until every bulb burns. */
inline float flux_level(int j, float t, float charge) { return lerpf(flux_level(j, t), 1.0f, 0.8f * charge * charge); }
/** A lit bulb of radius q. hot: white-blue, as at 88 miles per hour. charge: from amber towards white, the glow wider. */
template <class S>
void flux_bulb(S &s, float x, float y, float q, float level, bool hot, float charge = 0) {
  const Rgb glow = hot ? hex(0xbfe4ff) : mix(hex(0xffc95a), hex(0xd8eeff), charge);
  disc(s, x, y, q * (2.2f + 1.6f * charge), glow, (0.35f + 0.3f * charge) * level);
  disc(s, x, y, q * 1.15f, hot ? hex(0xffffff) : mix(hex(0xfff6d8), hex(0xffffff), charge), level);
}

/**
 * How charged the flux capacitor is, 0 to 1, from engine speed. It builds slowly, as in the film (about six seconds
 * from idle to full), and lets go faster. The pulses run faster as it charges, and towards the redline the box floods
 * with white light. One for the whole screen: gauges_update() steps it once a frame and every flux capacitor reads it.
 */
struct FluxCharge {
  static constexpr float kFromRpm = 1800, kFullRpm = 5000;  // the tach's red starts at 5000
  static constexpr float kRise = 0.16f, kFall = 0.45f;     // per second
  float v = 0;
  float t = 0;  // where the pulses are, in seconds at rest
  void step(float rpm, float dt) {
    const float to = clampf((rpm - kFromRpm) / (kFullRpm - kFromRpm), 0, 1);
    v = to > v ? fminf(to, v + kRise * dt) : fmaxf(to, v - kFall * dt);
    t += dt * (1.0f + 3.0f * v);
    if (t > 7200.0f) t -= 7200.0f;  // a whole number of pulses
  }
  /** How white the box is: nothing until it is well charged, all white when full. */
  static float white(float v) {
    const float u = clampf((v - 0.55f) / 0.45f, 0, 1);
    return u * u * (3 - 2 * u);
  }
};
inline FluxCharge &flux_charge() {
  static FluxCharge c;
  return c;
}
constexpr float kFluxArm[3] = {-52, 52, 180};
inline float flux_r(float r, int j) { return r * (0.22f + 0.125f * (float)j); }

/** The unlit part: the box, the three tubes and their ends. Centre and r in pixels. */
template <class S>
void flux_box(S &c, float cx, float cy, float r, bool box = true) {
  if (box) {
    round_rect(c, cx - r * 1.12f, cy - r * 1.12f, r * 2.24f, r * 2.3f, r * 0.12f, hex(0x4b5257));
    round_rect(c, cx - r * 1.09f, cy - r * 1.09f, r * 2.18f, r * 2.24f, r * 0.1f, hex(0xb9bfc4));
    round_rect(c, cx - r, cy - r, r * 2, r * 2.06f, r * 0.14f, hex(0x050607));
  }
  for (float a : kFluxArm) {
    const float x0 = polar_x(cx, r * 0.13f, a), y0 = polar_y(cy, r * 0.13f, a), x1 = polar_x(cx, r * 0.86f, a), y1 = polar_y(cy, r * 0.86f, a);
    seg(c, x0, y0, x1, y1, r * 0.17f, hex(0x3b444b));
    seg(c, x0, y0, x1, y1, r * 0.12f, hex(0x12171b));
    for (int j = 0; j < kFluxBulbs; j++) disc(c, polar_x(cx, flux_r(r, j), a), polar_y(cy, flux_r(r, j), a), r * 0.035f, hex(0x4a3c1c));
    if (box) {
      const float x = polar_x(cx, r * 0.9f, a), y = polar_y(cy, r * 0.9f, a);
      disc(c, x, y, r * 0.085f, hex(0x8d1a17));
      disc(c, x - r * 0.02f, y - r * 0.02f, r * 0.045f, hex(0xe0584f));
    }
  }
  disc(c, cx, cy, r * 0.11f, hex(0x59636b));
  disc(c, cx, cy, r * 0.07f, hex(0xfff6d8));
}
/** What is lit at time t. */
template <class S>
void flux_light(S &s, float cx, float cy, float r, float t, bool hot, float charge = 0) {
  for (float a : kFluxArm) {
    for (int j = 0; j < kFluxBulbs; j++) {
      flux_bulb(s, polar_x(cx, flux_r(r, j), a), polar_y(cy, flux_r(r, j), a), r * 0.035f, flux_level(j, t, charge), hot, charge);
    }
  }
}
/** How far the white light reaches past the box: halo times r. */
inline float flux_reach(float r, float halo) { return r * halo; }
/**
 * The white-out: light that fills the box (or, with no box, the round window) from the middle out and spills past it,
 * w from 0 to 1. At 1 the whole box is white. Square-ish, as the box is.
 */
template <class S>
void flux_white(S &s, float cx, float cy, float r, float w, bool box, float halo) {
  if (w <= 0.004f) return;
  const float in = box ? r * 1.13f : r * 1.06f, out = fmaxf(flux_reach(r, halo), in + 1), span = out - in;
  const Rgb core = hex(0xffffff), edge = hex(0xbfe4ff);
  fill(s, Box{cx - out, cy - out, cx + out, cy + out}, [&](float x, float y, Rgb &o) {
    const float dx = x - cx, dy = y - cy;
    float d;
    if (box) {
      const float x2 = dx * dx, y2 = dy * dy;
      d = sqrtf(sqrtf(x2 * x2 + y2 * y2));  // a rounded square
    } else {
      d = sqrtf(dx * dx + dy * dy);
    }
    if (d >= out) return 0.0f;
    if (d <= in) {  // brightest in the middle, where the tubes meet; the edges catch up as it fills
      const float u = d / in;
      o = mix(core, edge, u * (1.0f - w));
      return powf(w, 0.45f + 1.8f * u);
    }
    const float f = 1.0f - (d - in) / span;
    o = mix(edge, core, f);
    return w * w * 0.75f * f * f;
  });
}

// ---------------------------------------------------------------- scanner and voice box

constexpr float kScanPeriod = 2.4f;  // seconds there and back
/** Brightness of lamp i of n at time t in seconds: a spot that runs to and fro with a fading tail. */
inline float scan_level(int i, int n, float t) {
  const float p = t / kScanPeriod - floorf(t / kScanPeriod), a = 0.5f * ((float)i + 0.5f) / (float)n;
  float v = 0;
  for (float c : {a, 1 - a, a - 1, -a}) {
    const float d = p - c;
    if (d >= -0.018f && d < 0) v = fmaxf(v, 1 + d / 0.018f * 0.7f);
    else if (d >= 0 && d < 0.24f) v = fmaxf(v, (1 - d / 0.24f) * (1 - d / 0.24f));
  }
  return v;
}
constexpr Rgb kScanOff = hex(0x2a0806), kScanOn = hex(0xff3a24);

/** The voice box's three levels (low, voice, high) between the audio card's reports (0..10, 20 a second): up at once,
 *  down over a third of a second. */
struct VoiceLevels {
  float v[3] = {0, 0, 0};
  void step(const uint8_t to[3], float dt) {
    for (int i = 0; i < 3; i++) v[i] = fmaxf((float)to[i], v[i] - 30.0f * dt);
  }
  /** How far bar i reaches from the middle, when `most` is as far as it goes. */
  int bar(int i, int most) const { return (int)(fminf(v[i], 10) * (float)most / 10 + 0.5f); }
};
/** Made-up levels for the phone demo and the preview: they move as a voice would. */
inline void demo_levels(float t, uint8_t out[3]) {
  static const uint8_t kOuter[12] = {4, 1, 5, 3, 6, 4, 1, 3, 6, 5, 3, 4}, kInner[12] = {5, 3, 6, 4, 6, 5, 3, 6, 4, 6, 5, 3};
  const uint32_t i = (uint32_t)(t / 0.15f);
  out[0] = (uint8_t)(kOuter[(i + i / 12 * 7) % 12] * 10 / 6);
  out[1] = (uint8_t)(kInner[(i + i / 12 * 5) % 12] * 10 / 6);
  out[2] = (uint8_t)(kOuter[(i + 5 + i / 12 * 7) % 12] * 10 / 6);
}
struct VoiceBox {  // in pixels, around cx, cy
  float cx = 0, cy = 0, w = 62, h = 9, pitch = 13, gap = 26, k = 1;
  int rows = 13;
  float left() const { return cx - (1.5f * w + gap) * k; }
  float top() const { return cy - (float)rows * pitch * 0.5f * k; }
  Box box() const { return Box{left(), top(), left() + (3 * w + 2 * gap) * k, top() + (float)rows * pitch * k}; }
  template <class S>
  void frame(S &s) const {
    const float x = left() - 16 * k, y = top() - 12 * k, fw = (3 * w + 2 * gap + 32) * k, fh = ((float)rows * pitch + 20) * k;
    round_rect(s, x - k, y - k, fw + 2 * k, fh + 2 * k, 9 * k, hex(0x45302d));
    round_rect(s, x + k, y + k, fw - 2 * k, fh - 2 * k, 7 * k, Rgb{0, 0, 0});
  }
  /** The bars with `level[c]` lit on each side of the middle; level < 0: none. */
  template <class S>
  void bars(S &s, const int *level) const {
    for (int c = 0; c < 3; c++) {
      for (int j = 0; j < rows; j++) {
        const int d = abs(j - rows / 2);
        const Rgb q = d > level[c] ? kScanOff : hex(d > 1 ? 0xff2a1a : 0xff5a40);
        round_rect(s, left() + (float)c * (w + gap) * k, top() + (float)j * pitch * k, w * k, h * k, 2 * k, q);
      }
    }
  }
};

/** A lit or dark push button of KITT's console, without its lettering. In pixels; k pixels to a unit. */
template <class S>
void kitt_pad(S &s, float x, float y, float w, float h, float k, Rgb c, bool on) {
  round_rect(s, x, y, w, h, 7 * k, Rgb{0, 0, 0});
  round_rect(s, x + 1.5f * k, y + 1.5f * k, w - 3 * k, h - 3 * k, 6 * k, on ? c : mix(c, Rgb{0, 0, 0}, 0.82f));
  round_rect(s, x + 5 * k, y + 4 * k, w - 10 * k, h * 0.34f, 4 * k, hex(0xffffff), on ? 0.28f : 0.06f);
}
constexpr Rgb kKittInk = hex(0x120404);
inline Rgb kitt_pad_ink(Rgb c, bool on) { return on ? kKittInk : mix(c, hex(0x1a1010), 0.35f); }

// ---------------------------------------------------------------- sheet steel

/** Brushed stainless steel over the whole square. */
inline void stainless(Canvas888 &c, float k) {
  static constexpr uint32_t kS[4] = {0xb9bfc4, 0x8f969c, 0xa7adb2, 0x6c7379};
  static constexpr float kT[4] = {0, 0.3f, 0.55f, 1};
  const float n = 800 * k;
  fill(c, Box{0, 0, (float)c.w, (float)c.h}, [&](float x, float y, Rgb &o) {
    const float t = clampf((x / n * 0.25f + y / n) / 1.0625f, 0, 1);
    const int i = t < kT[1] ? 0 : (t < kT[2] ? 1 : 2);
    o = mix(hex(kS[i]), hex(kS[i + 1]), (t - kT[i]) / (kT[i + 1] - kT[i]));
    // The grain runs across, and changes slowly along it.
    const uint32_t row = (uint32_t)(y / k);
    const float g = hash01(row * 2654435761u + 88u) * 0.75f + noise1(x / k * 0.006f, row * 7919u) * 0.25f - 0.5f;
    const float a = fabsf(g) * 0.24f;
    o = g > 0 ? mix(o, hex(0xffffff), a) : mix(o, Rgb{0, 0, 0}, a);
    return 1.0f;
  });
}
/** KITT's console: near black, a little lighter towards the top. */
inline void black_glass(Canvas888 &c, float k) {
  fill(c, Box{0, 0, (float)c.w, (float)c.h}, [&](float x, float y, Rgb &o) {
    o = mix(hex(0x191414), hex(0x050404), clampf(vlen(x - 400 * k, y - 240 * k) / (600 * k), 0, 1));
    return 1.0f;
  });
}
/** Cross-head screw, in pixels. */
inline void cross_screw(Canvas888 &c, float x, float y, float k, float turn) {
  disc(c, x, y + 1.5f * k, 11 * k, hex(0x3c4247));
  disc(c, x, y, 10 * k, hex(0xc9ced2));
  disc(c, x, y, 8.5f * k, hex(0x9aa1a7));
  for (float a : {turn, turn + 90}) {
    const float dx = 6 * k * cosf(rad(a)), dy = 6 * k * sinf(rad(a));
    seg(c, x - dx, y - dy, x + dx, y + dy, 3 * k, hex(0x3a4045));
  }
}

// ---------------------------------------------------------------- live parts of a face

/** A row of right-aligned LED figures. Ghosts (all segments, unlit) belong to the dial. All sizes in pixels. */
class Figures : public Shape {
 public:
  static constexpr int kMax = 8;
  float x = 0, y = 0, w = 10, h = 20, t = 3, gap = 4, slant = 0;
  int n = 1;
  bool letters = false;  // fourteen segments, from the left
  Led led = kLedRed;

  /** n cells from x (units). */
  void at(const Geo &g, float x_, float y_, int n_, float w_, float h_, float t_, float gap_, Led c) {
    n = n_;
    w = g.L(w_);
    h = g.L(h_);
    t = g.L(t_);
    gap = g.L(gap_);
    x = g.X(x_);
    y = g.Y(y_);
    led = c;
  }
  /** n cells centred on cx. */
  void mid(const Geo &g, float cx, float y_, int n_, float w_, float h_, float t_, float gap_, Led c) {
    at(g, cx - ((float)n_ * (w_ + gap_) - gap_) * 0.5f - h_ * slant * 0.5f, y_, n_, w_, h_, t_, gap_, c);
  }
  /** The same place and colour as `o`. */
  void like(const Figures &o) {
    x = o.x, y = o.y, w = o.w, h = o.h, t = o.t, gap = o.gap, slant = o.slant, n = o.n, letters = o.letters, led = o.led;
  }
  /** Digits, '-', spaces and at most one '.' (a point after the digit before it), or letters. */
  void set(const char *s) {
    char cell[kMax];
    int point = -1, k = n;
    memset(cell, ' ', sizeof(cell));
    if (letters) {
      for (k = 0; k < n && s[k]; k++) cell[k] = s[k];
    } else {
      for (int i = (int)strlen(s) - 1; i >= 0 && k >= 0; i--) {
        if (s[i] == '.') point = k - 1;
        else if (k > 0) cell[--k] = s[i];
      }
    }
    for (int i = 0; obj && i < n; i++) {
      if (cell[i] != cell_[i] || (point == i) != (point_ == i)) invalidate(cell_box(i));
    }
    memcpy(cell_, cell, sizeof(cell_));
    point_ = point;
  }
  void set_color(Rgb c) {
    if (c.r == led.on.r && c.g == led.on.g && c.b == led.on.b) return;
    led.on = c;
    invalidate(box_union(cell_box(0), cell_box(n - 1)));
  }
  void ghosts(Canvas888 &c) const {
    for (int i = 0; i < n; i++) one(c, i, 0x3FFF, led.off);
  }
  /** Figures that never change, on the dial. */
  void fixed(Canvas888 &c, const char *s) {
    ghosts(c);
    set(s);
    paint(c);
  }
  void draw(LvSurface &s) override { paint(s); }

 private:
  Box cell_box(int i) const {
    const float x0 = x + (float)i * (w + gap);
    return Box{x0 - 1, y - 1, x0 + w + gap + h * slant + 1, y + h + 1};
  }
  template <class S>
  void one(S &s, int i, uint16_t bits, Rgb c) const {
    const float x0 = x + (float)i * (w + gap);
    if (letters) fourteen_seg(s, x0, y, w, h, t, bits, c);
    else seven_seg(s, x0, y, w, h, t, (uint8_t)(bits & 0x7F), c, slant);
  }
  template <class S>
  void paint(S &s) const {
    for (int i = 0; i < n; i++) {
      const Box b = cell_box(i);
      if (b.x1 < (float)s.clip_x0 || b.y1 < (float)s.clip_y0 || b.x0 > (float)s.clip_x1 || b.y0 > (float)s.clip_y1) continue;
      one(s, i, letters ? seg14_bits(cell_[i]) : seven_seg_bits(cell_[i]), led.on);
      if (i == point_) {
        const float q = t, px = x + (float)(i + 1) * (w + gap) - gap * 0.5f - q * 0.5f + q * 0.5f * slant;
        round_rect(s, px, y + h - q, q, q, slant > 0 ? 0.0f : q * 0.5f, led.on);
      }
    }
  }
  char cell_[kMax] = {' ', ' ', ' ', ' ', ' ', ' ', ' ', ' '};
  int point_ = -1;
};

/** Parts that move by themselves are redrawn at most 30 times a second. */
struct Beat {
  float t = 0, next = 0;
  bool step(float dt) {
    t += dt;
    if (t < next) return false;
    next = t + 0.03f;
    if (t > 7200.0f) t = next = 0;
    return true;
  }
};

class Flux : public Shape {
 public:
  float cx = 0, cy = 0, r = 10;
  float halo = 1.35f;  // how far the white-out spills past the middle, times r
  bool hot = false, boxed = true;
  void place(const Geo &g, float cx_, float cy_, float r_) {
    cx = g.X(cx_);
    cy = g.Y(cy_);
    r = g.L(r_);
  }
  void run(float dt) {
    if (!beat_.step(dt)) return;
    const FluxCharge &q = flux_charge();
    t_ = q.t;
    charge_ = q.v;
    const float w = FluxCharge::white(charge_);
    if (w > 0 || white_ > 0) {
      const float o = fmaxf(flux_reach(r, halo), r * 1.13f) + 2;
      invalidate(Box{cx - o, cy - o, cx + o, cy + o});
    } else {
      for (float a : kFluxArm) {
        const float r0 = flux_r(r, 0), r1 = flux_r(r, kFluxBulbs - 1);
        invalidate(box_seg(polar_x(cx, r0, a), polar_y(cy, r0, a), polar_x(cx, r1, a), polar_y(cy, r1, a), r * 0.15f + 1));
      }
    }
    white_ = w;
  }
  void draw(LvSurface &s) override {
    flux_light(s, cx, cy, r, t_, hot, charge_);
    flux_white(s, cx, cy, r, white_, boxed, halo);
  }

 private:
  Beat beat_;
  float t_ = 0, charge_ = 0, white_ = 0;
};

/** A straight strip of n lamps, in pixels. The housing belongs to the dial. */
class Scanner : public Shape {
 public:
  float x = 0, y = 0, w = 100, h = 16, g = 4;
  int n = 16;
  void place(const Geo &o, float cx, float y_, float w_, float h_, int n_) {
    x = o.X(cx - w_ * 0.5f);
    y = o.Y(y_);
    w = o.L(w_);
    h = o.L(h_);
    g = o.L(4);
    n = n_;
  }
  static void housing(Canvas888 &c, const Geo &o, float cx, float y, float w, float h) {
    round_rect(c, o.X(cx - w * 0.5f - 9), o.Y(y - 9), o.L(w + 18), o.L(h + 18), o.L(7), hex(0x2b1a18));
    round_rect(c, o.X(cx - w * 0.5f - 7), o.Y(y - 7), o.L(w + 14), o.L(h + 14), o.L(5), Rgb{0, 0, 0});
  }
  void run(float dt) {
    if (beat_.step(dt)) invalidate(Box{x, y, x + w, y + h});
  }
  void draw(LvSurface &s) override {
    const float q = (w - (float)(n - 1) * g) / (float)n;
    for (int i = 0; i < n; i++) round_rect(s, x + (float)i * (q + g), y, q, h, g * 0.5f, mix(kScanOff, kScanOn, scan_level(i, n, beat_.t)));
  }

 private:
  Beat beat_;
};

/** A console button of KITT's with its lettering. */
class Pad : public Shape {
 public:
  void place(const Geo &g, float x, float y, float w, float h, Rgb c, const lv_font_t *f, const char *s) {
    b_ = Box{g.X(x), g.Y(y), g.X(x + w), g.Y(y + h)};
    k_ = g.s;
    c_ = c;
    f_ = f;
    snprintf(s_, sizeof(s_), "%s", s);
  }
  void set(bool on) {
    if (on == on_) return;
    on_ = on;
    invalidate(b_);
  }
  void say(const char *s, Rgb c) {
    if (strcmp(s, s_) == 0 && c.r == c_.r && c.g == c_.g && c.b == c_.b) return;
    snprintf(s_, sizeof(s_), "%s", s);
    c_ = c;
    invalidate(b_);
  }
  void hide(bool h) {
    if (h == hidden_) return;
    hidden_ = h;
    invalidate(b_);
  }
  void draw(LvSurface &s) override {
    if (hidden_) return;
    kitt_pad(s, b_.x0, b_.y0, b_.x1 - b_.x0, b_.y1 - b_.y0, k_, c_, on_);
    if (s_[0]) text(s, f_, s_, (b_.x0 + b_.x1) * 0.5f, (b_.y0 + b_.y1) * 0.5f, Align::Center, kitt_pad_ink(c_, on_));
  }

 private:
  Box b_{0, 0, 0, 0};
  float k_ = 1;
  Rgb c_{0, 0, 0};
  const lv_font_t *f_ = nullptr;
  char s_[24] = "";
  bool on_ = false, hidden_ = false;
};

}  // namespace gauge
