#pragma once

/**
 * Live gauge parts. Each Shape is an LVGL object covering the face whose DRAW_MAIN event paints with
 * the anti-aliased primitives in paint.h. A Shape only invalidates the pixels that changed (a needle's
 * old and new footprint, the added or removed span of an arc), so moving parts stay cheap.
 */

#include "paint.h"

namespace gauge {

/** Face geometry: faces are designed on an 800-unit square; this maps units to pixels. */
struct Geo {
  float x0 = 0, y0 = 0;  // top-left of the square, in pixels
  float s = 1;           // pixels per unit
  float X(float u) const { return x0 + u * s; }
  float Y(float v) const { return y0 + v * s; }
  float L(float len) const { return len * s; }
  float cx() const { return X(400); }
  float cy() const { return Y(400); }
};

/** Exponential smoothing toward a target: needles glide between 20 Hz sensor frames. */
struct Smooth {
  float v = 0;
  bool init = false;
  float step(float target, float dt, float rate) {
    if (!init) {
      v = target;
      init = true;
      return v;
    }
    v += (target - v) * (1.0f - expf(-rate * dt));
    return v;
  }
};

class Shape {
 public:
  virtual ~Shape() = default;
  lv_obj_t *obj = nullptr;
  /** Creates the object covering `parent` (which must sit at the screen origin). */
  void attach(lv_obj_t *parent);
  void invalidate(Box b);
  virtual void draw(LvSurface &s) = 0;
};

enum class NeedleStyle : uint8_t {
  Classic,  // tapered red blade with a lighter spine
  Pointer,  // short blade from r_start to the tip (sub-gauge windows)
  Hand,     // clock hand: tapered, cream
  Line,     // plain thin line (Modern / Fallout accents)
};

class Needle : public Shape {
 public:
  float cx = 0, cy = 0;
  float len = 100, tail = 0, r_start = 0;
  float w_base = 10, w_tip = 4;
  Rgb color = hex(0xe52620);
  NeedleStyle style = NeedleStyle::Classic;
  float psi = 0;

  void set(float new_psi);
  Box bbox(float at) const;
  void draw(LvSurface &s) override;
};

/** Chrome pivot cap or screw head, drawn above needles. */
class Hub : public Shape {
 public:
  float cx = 0, cy = 0, r = 20;
  bool screw_slot = false;
  Rgb light = hex(0xffffff);  // what it is lit by
  void draw(LvSurface &s) override;
};

/**
 * Filled arc: the span psi0..psi1 filled to `frac`. The fill colour runs from c0 at psi0 to c1 at psi1
 * (fixed along the arc, so growing the fill only repaints the new part).
 */
class ArcFill : public Shape {
 public:
  float cx = 0, cy = 0, r = 100, width = 10;
  float psi0 = -130, psi1 = 130;
  Rgb c0 = hex(0xff7a2f), c1 = hex(0xff7a2f);
  bool round_caps = true;
  bool from_end = false;  // fill from psi1 backwards
  bool tip = false;       // bright dot at the moving end
  float frac = 0;
  /** Override colour (e.g. red when over the limit); repaints the whole fill when it changes. */
  bool use_override = false;
  Rgb override_c = hex(0xff3b30);

  void set(float f);
  void set_override(bool on, Rgb c);
  void draw(LvSurface &s) override;

 private:
  float end_psi(float f) const;
  Box span_box(float fa, float fb) const;
};

/** Warning lamp window (an arc band) that glows when on. */
class Lamp : public Shape {
 public:
  float cx = 0, cy = 0, r0 = 0, r1 = 0, psi0 = 0, psi1 = 0;
  Rgb off = hex(0x2a1a10), on = hex(0xffa53a);
  bool lit = false;
  void set(bool v);
  void draw(LvSurface &s) override;
};

/** Up to 64 separate blocks, each lit or not (bar graphs, rings of ticks). Unlit ones are the dial's business; only the
 *  blocks that change are repainted. */
class Blocks : public Shape {
 public:
  ~Blocks() override { delete[] items_; }
  /** Upright block. */
  void add_rect(float x, float y, float w, float h, Rgb c);
  /** Radial block between r0..r1 and psi0..psi1 around (cx, cy). */
  void add_arc(float cx, float cy, float r0, float r1, float psi0, float psi1, Rgb c);
  /** Bit i = block i. `alt` blocks use the alarm colour. */
  void set(uint64_t lit, uint64_t alt = 0);
  Rgb alarm = hex(0xff4b3a);
  void draw(LvSurface &s) override;
  /** Every block in its unlit colour `f(i)`, onto the dial. */
  template <class F>
  static void ghosts(Canvas888 &c, const Blocks &b, F &&f) {
    for (int i = 0; i < b.n_; i++) paint_one(c, b.items_[i], f(i));
  }

 private:
  struct Item {
    Box box;
    bool arc;
    float v[6];
    Rgb c;
  };
  template <class S>
  static void paint_one(S &s, const Item &i, Rgb c) {
    if (i.arc) arc_band(s, i.v[0], i.v[1], i.v[2], i.v[3], i.v[4], i.v[5], c, false);
    else round_rect(s, i.v[0], i.v[1], i.v[2], i.v[3], 0.0f, c);
  }
  Item *push();
  Item *items_ = nullptr;
  int n_ = 0;
  uint64_t lit_ = 0, alt_ = 0;
};
/** The first n bits. */
inline uint64_t first_bits(int n) { return n <= 0 ? 0 : (n >= 64 ? ~0ull : (1ull << n) - 1); }

/** A heading that turns the short way round through north. */
struct SmoothHeading {
  float v = 0;
  bool init = false;
  float step(float target, float dt, float rate) {
    if (!init) {
      v = target;
      init = true;
      return v;
    }
    v += wrap180(target - v) * (1.0f - expf(-rate * dt));
    if (v < 0) v += 360.0f;
    if (v >= 360.0f) v -= 360.0f;
    return v;
  }
};

/** A compass card that turns under a fixed mark: degrees every 30 (a ring), or N E S W (a small gyro or dash compass). */
class CompassCard : public Shape {
 public:
  float cx = 0, cy = 0;
  float r_out = 100, r_text = 66;
  bool degrees = false;
  float k = 1;  // pixels per design unit
  Rgb ink = hex(0xffffff), north = hex(0xffffff), dead = hex(0x808080);  // dead: no heading
  const lv_font_t *font = nullptr;
  /** Heading; valid = false greys the card out, north up. */
  void set(float deg, bool valid);
  void draw(LvSurface &s) override;

 private:
  float deg_ = 0;
  bool valid_ = false;
};

/** Mechanical counter: one window per digit, in a frame. */
class Drums : public Shape {
 public:
  static constexpr int kMax = 8;
  float cx = 0, y = 0, w = 10, h = 20, k = 1;
  float gap = 4, rim = 8;  // between the wheels and around them, design units
  const lv_font_t *font = nullptr;
  Rgb frame_c = hex(0x404040), back = hex(0x101010), ink = hex(0xffffff), last_ink = hex(0x101010);
  bool last_white = false;  // the tenths wheel is the other way round: last_ink on `ink`
  void place(const Geo &g, float cx, float y, float w, float h);
  void set(const char *s);
  /** Height of the figures in pixels (to centre them in the windows). */
  void figures(float px) { cap_ = px; }
  void draw(LvSurface &s) override;

 private:
  Box cell(int i, int n) const;
  Box frame(size_t n) const;
  char s_[kMax + 1] = "";
  float cap_ = 22;
};

/** Fallout CRT scanlines over everything beneath it. */
class Scanlines : public Shape {
 public:
  float period = 5, dark = 0.30f;
  void draw(LvSurface &s) override;
};

/**
 * Album art as a square tile with rounded corners and a thin rim. The source image is scaled (centre
 * crop, bilinear) into an RGB565+alpha image once per new art_id; Fallout gets a green phosphor tint.
 */
class ArtDisc {
 public:
  ~ArtDisc();
  void build(lv_obj_t *root, float cx, float cy, float d, float corner, Rgb rim, float rim_w, bool green = false,
             Rgb green_lo = hex(0x010a04), Rgb green_hi = hex(0x5dff8f));
  /** Returns true when the disc appeared or disappeared (the face then moves its text). */
  bool update(const uint16_t *px, int w, int h, int stride, uint32_t id);
  bool visible() const { return vis_; }

 private:
  void render(const uint16_t *px, int w, int h, int stride);
  lv_obj_t *img_ = nullptr;
  lv_img_dsc_t dsc_{};
  uint8_t *buf_ = nullptr;
  int d_ = 0;
  float corner_ = 0;
  uint32_t id_ = 0;
  bool vis_ = false;
  Rgb rim_{0, 0, 0};
  float rim_w_ = 0;
  bool green_ = false;
  Rgb g_lo_{0, 0, 0}, g_hi_{0, 0, 0};
};

// ---------------------------------------------------------------- LVGL helpers

/** Label whose line box is centred on (cx, cy) with a fixed width, so text changes never move it. */
lv_obj_t *label(lv_obj_t *parent, const lv_font_t *font, Rgb color, float cx, float cy, float w, Align align);
/** Set text only if it differs (setting text always repaints the label). */
void set_text(lv_obj_t *lbl, const char *s);
/** Move a label made by label() so its line box is centred on cy. */
void move_label(lv_obj_t *lbl, float cy);
void set_color(lv_obj_t *lbl, Rgb c);
/** Plain filled rectangle (Fallout bar segments, pills). */
lv_obj_t *rect(lv_obj_t *parent, float x, float y, float w, float h, Rgb c, float radius = 0, float opa = 1.0f);
void set_bg(lv_obj_t *o, Rgb c);
void show(lv_obj_t *o, bool visible);

}  // namespace gauge
