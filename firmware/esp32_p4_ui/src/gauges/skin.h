#pragma once

/**
 * The look of everything that is not a gauge: the menu, its pages and the call card, per theme. The fixed parts (the rim
 * around a page, buttons, rows, knobs, lamps, small dials) are painted once with the dial painter and kept as images, so
 * scrolling a page only copies pixels. What moves is drawn live with a Pen from a live() object.
 *
 * Everything is in design units on the 800-unit circle, like the faces.
 */

#include <lvgl.h>
#include <ui_theme.h>

#include "widgets.h"

namespace skin {

using gauge::Canvas888;
using gauge::hex;
using gauge::LvSurface;
using gauge::mix;
using gauge::Rgb;

enum ThemeId : uint8_t { k60s = 0, kFallout = 1, kModern = 2, kHellfire = 3, k80s = 4, kHunter = 5, k70s = 6, kBttf = 7, kKitt = 8, kIronMan = 9 };

/** Draw for this look (theme | kLookRed | kLookNight) from now on, `scale` pixels to a unit. Images of another look are
 *  freed a moment later, when nothing can be showing them any more. */
void use(uint8_t look, float scale);
/** The look the gauges have now: what an overlay should be drawn for. */
uint8_t look_now();
/** The look in use. */
uint8_t look();
/** Counts the changes of look. Anything showing images of an older count has to be rebuilt at once. */
uint32_t epoch();
/** Paint the big pictures ahead of need, one per call; false when there is nothing left to do. */
bool prepare();
uint8_t theme();
bool red();
bool night();
/** The colours and fonts of the look in use. */
const UiTheme &colours();
/** A colour of the theme's own art (0xRRGGBB, as by day), in the light of the look in use (rigged for red). */
Rgb art(uint32_t rgb);
Rgb rgb(lv_color_t c);
/** 80s, Fallout, Hellfire, Hunter, BTTF, KITT and Iron Man letter their buttons and titles in capitals. */
bool capitals();
/** `s` as this theme letters it (ASCII letters; the rest of UTF-8 passes through). Returns `out`. */
const char *lettered(char *out, size_t n, const char *s);

// ---------------------------------------------------------------- pen

/** The dial painter in design units, from an origin in pixels. */
template <class S>
struct Pen {
  S &s;
  float k, x0, y0;
  float X(float u) const { return x0 + u * k; }
  float Y(float v) const { return y0 + v * k; }

  void rect(float x, float y, float w, float h, Rgb c, float r = 0, float opa = 1) {
    gauge::round_rect(s, X(x), Y(y), w * k, h * k, r * k, c, opa);
  }
  /** Outline of width t, centred on the edge of the rectangle. */
  void outline(float x, float y, float w, float h, Rgb c, float t, float r = 0) {
    const float a = t * 0.5f;
    gauge::round_rect_ring(s, X(x - a), Y(y - a), (w + t) * k, (h + t) * k, r > 0 ? (r + a) * k : 0.0f, t * k, c);
  }
  void disc(float cx, float cy, float r, Rgb c, float opa = 1) { gauge::disc(s, X(cx), Y(cy), r * k, c, opa); }
  /** Circle of width t, centred on radius r. */
  void ring(float cx, float cy, float r, float t, Rgb c, float opa = 1) {
    gauge::ring(s, X(cx), Y(cy), (r - t * 0.5f) * k, (r + t * 0.5f) * k, c, opa);
  }
  void tick(float cx, float cy, float psi, float r0, float r1, float w, Rgb c) {
    gauge::tick(s, X(cx), Y(cy), psi, r0 * k, r1 * k, w * k, c);
  }
  void arc(float cx, float cy, float r, float t, float a0, float a1, Rgb c) {
    gauge::arc_band(s, X(cx), Y(cy), (r - t * 0.5f) * k, (r + t * 0.5f) * k, a0, a1, c, false);
  }
  void line(float ax, float ay, float bx, float by, float w, Rgb c, float opa = 1) {
    gauge::seg(s, X(ax), Y(ay), X(bx), Y(by), w * k, c, opa);
  }
  void poly(const float (*p)[2], int n, Rgb c, float opa = 1) {
    float q[8][2];
    for (int i = 0; i < n; i++) {
      q[i][0] = X(p[i][0]);
      q[i][1] = Y(p[i][1]);
    }
    gauge::poly(s, q, n, c, opa);
  }
  /** Tapered hand from `tail` behind the centre (or from radius r0) to r, w wide at its foot, with a shadow. */
  void needle(float cx, float cy, float psi, float r, float w, Rgb c, float tail = 0, float r0 = 0, bool shadow = true) {
    const float ux = cosf(gauge::rad(psi)), uy = sinf(gauge::rad(psi)), foot = r0 > 0 ? r0 : -tail;
    for (int pass = shadow ? 0 : 1; pass < 2; pass++) {
      const float ox = pass ? cx : cx + 4, oy = pass ? cy : cy + 7, a = w * 0.28f, b = w * 0.5f;
      const float tx = gauge::polar_x(ox, r, psi), ty = gauge::polar_y(oy, r, psi);
      const float fx = gauge::polar_x(ox, foot, psi), fy = gauge::polar_y(oy, foot, psi);
      const float p[4][2] = {{tx - ux * a, ty - uy * a}, {tx + ux * a, ty + uy * a}, {fx + ux * b, fy + uy * b}, {fx - ux * b, fy - uy * b}};
      poly(p, 4, pass ? c : Rgb{0, 0, 0}, pass ? 1.0f : 0.5f);
    }
  }
  /** A block leaning like the 80s numerals: foot at x, w wide. */
  void slant(float x, float y, float w, float h, float lean, Rgb c) {
    const float p[4][2] = {{x + lean, y}, {x + w + lean, y}, {x + w, y + h}, {x, y + h}};
    poly(p, 4, c);
  }
  void text(const lv_font_t *f, const char *str, float x, float y, gauge::Align a, Rgb c) { gauge::text(s, f, str, X(x), Y(y), a, c); }
};
using LivePen = Pen<LvSurface>;

/** An object over x, y, w, h of `parent` (a page at unit 0, 0) whose picture fn() draws, in the page's units. */
lv_obj_t *live(lv_obj_t *parent, float x, float y, float w, float h, void (*fn)(LivePen &));
/** Redraw part of a live object (the page's units). */
void touch(lv_obj_t *o, gauge::Box units);
/** A Shape that lives and dies with its object. */
void own(gauge::Shape *s, lv_obj_t *parent);
/** Fallout's scanlines over all of `parent`; nullptr in the other themes. */
lv_obj_t *scanlines(lv_obj_t *parent);

// ---------------------------------------------------------------- painted parts

enum class Tone : uint8_t { None, Ok, Bad };

/** Around every plate image, for shadows, outlines and lean. */
constexpr int kPad = 6;

struct Plate {
  int16_t w = 100, h = 56;  // of the plate itself, without kPad
  Tone tone = Tone::None;
  bool row = false;     // a list row or a card (else a button)
  bool focus = false;   // the knob is on it
  bool chosen = false;  // filled: the current one of a set
  int8_t key = 0;       // a soft key of the call card: -1 left, +1 right, with its mark
  bool more = false;    // an arrow at the right end: opens something
  bool lamp = false;    // 60s: a jewel at the right end while focused
  const char *icon = nullptr;
  bool icon_on = false;  // the icon in the accent colour
};
/** Image of (w + 2 kPad) x (h + 2 kPad) units. */
const lv_img_dsc_t *plate(const Plate &p);
/** Text colour on it. */
lv_color_t plate_ink(const Plate &p);

enum class Ink : uint8_t { Text, Accent, Dim };
/** Round (or square) button with an icon: (d + 2 kPad) units square. `soft`: one of the menu's outer items. */
const lv_img_dsc_t *knob(int d, const char *icon, Ink ink = Ink::Text, bool focus = false, bool soft = false);

/** What a page or a card is painted on. */
enum class Back : uint8_t {
  Menu,
  Ring,      // a call rings: the ring in `ring`, Hunter's scope, Hellfire's red blocks
  Call,      // a call is on
  Quiet,     // held
};
enum class Mark : uint8_t { None, Phone, Bluetooth };
const lv_img_dsc_t *backdrop(Back b, Mark m = Mark::None, lv_color_t ring = lv_color_black());

constexpr int kLampSize = 26;
/** 0 fine, 1 needs a look, 2 failed. */
const lv_img_dsc_t *lamp(int level);
lv_color_t level_ink(int level);
constexpr int kToggleW = 112, kToggleH = 62;
const lv_img_dsc_t *toggle(bool on);
constexpr int kMarkSize = 28;
/** Menu position mark. */
const lv_img_dsc_t *dot(bool on);
constexpr int kMiniSize = 146;
/** A little gauge in theme t. */
const lv_img_dsc_t *mini(uint8_t t, bool chosen);
constexpr int kFlameW = 24, kFlameH = 44;
/** Hellfire's pointer beside the chosen menu item. */
const lv_img_dsc_t *flame();
constexpr int kDialSize = 360, kClockSize = 250;
/** The fixed part of the brightness gauge (360 units square) and of the 60s / 70s zone clock (250). */
const lv_img_dsc_t *bright_dial();
const lv_img_dsc_t *clock_dial();

/** Hellfire's numerals as live pixels: cells are 5 units; centred on cx with the top at y, k cells to a pixel. */
enum class Ramp : uint8_t { Red, Amber };
void pixel_number(LivePen &p, float cx, float y, const char *s, int k, Ramp ramp);

/** A time in the theme's own figures ("4:16", "04:32", "1:04:32"), for the themes that do not simply print it: seven
 *  segments (80s, BTTF, KITT), pixels (Hellfire), drums (Hunter). Centred; `big` for the clock, else the call timer. */
void figures(LivePen &p, float cx, float cy, const char *s, bool big);
/** BTTF: the flux tubes that run in from the rim while a call rings, unlit, and their bulbs after t seconds. */
constexpr float kArmAt[3] = {-58, 58, 180};
inline float arm_r(int arm, int bulb) { return gauge::lerpf(arm == 2 ? 264 : 222, 336, (float)bulb / 5); }
/** Half the width of that, for what stands beside it. */
float figures_half(const char *s, bool big);

// ---------------------------------------------------------------- objects

enum class Role : uint8_t { Main, Dim, Accent, Ok, Bad };

/** A button, row or card with its plate's top left corner at x, y of the parent (which needs kPad units of room around
 *  it). Clickable when cb is given. Positions inside it, for words(), count from the plate's corner. */
lv_obj_t *button(lv_obj_t *parent, float x, float y, const Plate &p, lv_event_cb_t cb = nullptr, void *ud = nullptr);
/** Text on a button (or on any object, where a Role then simply means the theme's colour), centred on y. max_w > 0: one
 *  line, cut with an ellipsis. */
lv_obj_t *words(lv_obj_t *o, const char *text, const lv_font_t *f, float x, float y, gauge::Align a, Role r, float max_w = 0);
void set_role(lv_obj_t *words, Role r);
void restyle(lv_obj_t *button, bool focus, bool chosen);
/** A round icon button centred on cx, cy. */
lv_obj_t *round_button(lv_obj_t *parent, const char *icon, float cx, float cy, int d, lv_event_cb_t cb, void *ud = nullptr);
/** An image centred on cx, cy, w x h units. */
lv_obj_t *picture(lv_obj_t *parent, const lv_img_dsc_t *img, float cx, float cy, float w, float h);

/** Bytes of images kept, for the `perf` commands. */
size_t image_bytes();
/** Milliseconds the last part took to paint. */
uint32_t last_paint_ms();

}  // namespace skin
