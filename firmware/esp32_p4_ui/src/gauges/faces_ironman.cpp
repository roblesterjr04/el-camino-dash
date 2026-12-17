// Iron Man theme (the first film): red and gold armour round the rim, the helmet's display inside it. Cyan scales with a
// gold pointer, a heading tape like the helmet's, the arc reactor as the tachometer, a systems check on the right screen,
// hologram album art and fighter-style tapes for range and fuel.
// The painter runs per pixel: always build it optimised, even in -Os firmware builds.
#pragma GCC optimize("O3", "fast-math")

#include "armour.h"
#include "face.h"
#include "leds.h"

namespace gauge {

namespace {

const Rgb kC = kHudCyan, kW = kHudWhite, kD = kHudDim, kF = kHudFaint, kP = kHudPale, kGo = kHudGold, kAl = kHudAlarm;
const Rgb kRedOff = hex(0x3a0b0b), kRedZone = hex(0x5a1010);

void txt(Canvas888 &c, const Geo &g, const lv_font_t *f, const char *s, float x, float y, Rgb col, Align a = Align::Center) {
  text(c, f, s, g.X(x), g.Y(y), a, col);
}
lv_obj_t *lbl(lv_obj_t *root, const Geo &g, const lv_font_t *f, Rgb col, float x, float y, float w, Align a = Align::Center,
              int spacing = 0) {
  lv_obj_t *l = label(root, f, col, g.X(x), g.Y(y), g.L(w), a);
  if (spacing) lv_obj_set_style_text_letter_space(l, (lv_coord_t)lroundf(g.L((float)spacing)), 0);
  return l;
}
/** "M P H": the display's spaced captions, painted. */
void spaced(Canvas888 &c, const Geo &g, const lv_font_t *f, const char *s, float x, float y, Rgb col, Align a = Align::Center) {
  char b[64];
  size_t n = 0;
  for (const char *p = s; *p && n + 2 < sizeof(b); p++) {
    b[n++] = *p;
    if (p[1] && *p != ' ') b[n++] = ' ';
  }
  b[n] = 0;
  txt(c, g, f, b, x, y, col, a);
}
void base(Canvas888 &c, const Geo &g, Rgb tint = hex(0x0b2c3a)) {
  armour(c, g.s);
  hud_glass(c, g.s, tint);
}
void box(Canvas888 &c, const Geo &g, float x, float y, float w, float h, Rgb line, float t = 2, float e = 14) {
  hud_box(c, g.X(x), g.Y(y), g.L(w), g.L(h), g.L(fminf(e, h * 0.3f)), kHudBack, line, g.L(t));
}
void band(Canvas888 &c, const Geo &g, float cx, float cy, float r, float w, float a0, float a1, Rgb col, float opa = 1) {
  arc_band(c, g.X(cx), g.Y(cy), g.L(r - w * 0.5f), g.L(r + w * 0.5f), a0, a1, col, false, opa);
}

// ---------------------------------------------------------------- live parts

/** A scale of radial ticks lit up to a value, the last one white, with a soft glow; past red_at they light red. A gold
 *  pointer stands outside it at the value. The unlit ticks are the dial's. */
class Scale : public Shape {
 public:
  Geo g;
  float cx = 400, cy = 400, a0 = -130, sweep = 260, r0 = 300, r1 = 326, red_at = 2;
  int n = 60;
  bool glow = true, pointer = true;
  float tick_a(int i) const { return a0 + sweep * ((float)i + 0.5f) / (float)n; }
  float tick_r1(int i) const { return i % 5 ? r1 : r1 + 6; }
  bool red(int i) const { return ((float)i + 0.5f) / (float)n >= red_at; }
  void ghosts(Canvas888 &c) const {
    for (int i = 0; i < n; i++) one(c, i, red(i) ? kRedOff : kF);
  }
  void set(float f) {
    f = clampf(f, 0, 1);
    const int lit = (int)(f * (float)n + 0.5f);
    if (lit != lit_) {
      const int a = LV_MAX(LV_MIN(lit, lit_) - 1, 0), b = LV_MIN(LV_MAX(lit, lit_), n - 1);
      for (int i = a; i <= b; i++) invalidate(tick_box(i));
      lit_ = lit;
    }
    const float at = a0 + sweep * f;
    if (pointer && fabsf(at - at_) > 0.2f) {
      invalidate(point_box(at_));
      invalidate(point_box(at));
      at_ = at;
    }
  }
  void draw(LvSurface &s) override {
    for (int i = 0; i < lit_; i++) {
      const Box b = tick_box(i);
      if (b.x1 < (float)s.clip_x0 || b.x0 > (float)s.clip_x1 || b.y1 < (float)s.clip_y0 || b.y0 > (float)s.clip_y1) continue;
      const Rgb c = red(i) ? kAl : (i == lit_ - 1 ? kW : kC);
      if (glow && !red(i)) tick(s, g.X(cx), g.Y(cy), tick_a(i), g.L(r0 - 3), g.L(r1 + 3), g.L(9), mix(kHudBack, c, 0.22f));
      one(s, i, c);
    }
    if (pointer) hud_arrow(s, g.X(cx) + g.L(r1 + 4) * sinf(rad(at_)), g.Y(cy) - g.L(r1 + 4) * cosf(rad(at_)), at_ + 180, g.L(18), g.L(13), kGo);
  }

 private:
  template <class S>
  void one(S &s, int i, Rgb c) const {
    tick(s, g.X(cx), g.Y(cy), tick_a(i), g.L(r0), g.L(tick_r1(i)), g.L(i % 5 ? 4.2f : 5), c);
  }
  Box tick_box(int i) const {
    const float a = tick_a(i);
    return box_grow(box_seg(g.X(polar_x(cx, r0, a)), g.Y(polar_y(cy, r0, a)), g.X(polar_x(cx, r1 + 6, a)), g.Y(polar_y(cy, r1 + 6, a)), 0), g.L(8));
  }
  Box point_box(float at) const {
    return box_grow(box_circle(g.X(polar_x(cx, r1 + 13, at)), g.Y(polar_y(cy, r1 + 13, at)), g.L(10)), 2);
  }
  int lit_ = 0;
  float at_ = -1000;
};

/** A heading tape, as across the top of the helmet display: 100 degrees of it, the heading under a gold mark. */
class Tape : public Shape {
 public:
  Geo g;
  float cx = 400, y = 192, w = 240;
  void set(float deg, bool valid) {
    if (valid == valid_ && fabsf(wrap180(deg - deg_)) < 0.25f) return;
    deg_ = deg;
    valid_ = valid;
    invalidate(Box{g.X(cx - w * 0.5f - 10), g.Y(y - 34), g.X(cx + w * 0.5f + 10), g.Y(y + 38)});
  }
  void draw(LvSurface &s) override {
    const float k = w / 100, half = w * 0.5f + 8;
    round_rect(s, g.X(cx - w * 0.5f - 6), g.Y(y - 30), g.L(w + 12), g.L(64), 0, kHudBack, 0.7f);
    static const char *const kName[8] = {"N", "NE", "E", "SE", "S", "SW", "W", "NW"};
    const int first = (int)floorf((deg_ - 50) / 5) * 5;
    for (int d = first; d <= (int)deg_ + 51; d += 5) {
      const float x = cx + ((float)d - deg_) * k, off = fabsf(x - cx);
      if (off > w * 0.5f) continue;
      const float fade = clampf((half - off) / (0.18f * 2 * half), 0, 1);
      const int dd = ((d % 360) + 360) % 360;
      const bool major = dd % 45 == 0;
      const Rgb c = !valid_ ? kF : (major ? kW : kD);
      round_rect(s, g.X(x - 1), g.Y(y + (major ? 0 : 8)), g.L(2), g.L(major ? 18 : 10), 0, mix(kHudBack, c, fade));
      if (major) text(s, &elc_sm_22, kName[dd / 45], g.X(x), g.Y(y - 14), Align::Center, mix(kHudBack, valid_ ? kC : kD, fade));
    }
    const float p[3][2] = {{g.X(cx), g.Y(y + 22)}, {g.X(cx + 9), g.Y(y + 36)}, {g.X(cx - 9), g.Y(y + 36)}};
    poly(s, p, 3, kGo);
  }

 private:
  float deg_ = 0;
  bool valid_ = false;
};

/** A bead on a ring at an angle: the end of the clock's arcs. */
class Bead : public Shape {
 public:
  Geo g;
  float cx = 400, cy = 400, r = 290, rad_ = 9;
  Rgb c = kW;
  void set(float a) {
    if (fabsf(a - at_) < 0.1f) return;
    invalidate(box(at_));
    invalidate(box(a));
    at_ = a;
  }
  void draw(LvSurface &s) override { disc(s, g.X(polar_x(cx, r, at_)), g.Y(polar_y(cy, r, at_)), g.L(rad_), c); }

 private:
  Box box(float a) const { return box_grow(box_circle(g.X(polar_x(cx, r, a)), g.Y(polar_y(cy, r, a)), g.L(rad_)), 2); }
  float at_ = 0;
};

/** The arc reactor's light: the ring round the coils and the core. It glows brighter with the revs, and breathes. */
class ReactorLight : public Shape {
 public:
  Geo g;
  float cx = 400, cy = 356, R = 140;
  void run(float dt, float level) {
    t_ += dt;
    if (t_ > 2.6f * 1000) t_ = 0;
    if (t_ < next_) return;
    next_ = t_ + 0.066f;  // 15 a second is plenty for a slow breath
    const float breathe = 0.86f + 0.14f * cosf(t_ / 2.6f * 2 * kPi);
    const int q = (int)lroundf(clampf(level, 0, 1) * breathe * 40);
    if (q == q_) return;
    q_ = q;
    invalidate(box_circle(g.X(cx), g.Y(cy), g.L(R * 0.91f) + 2));
  }
  void draw(LvSurface &s) override {
    const float lv = (float)q_ / 40, X = g.X(cx), Y = g.Y(cy);
    ring(s, X, Y, g.L(R * 0.845f), g.L(R * 0.9f), mix(hex(0x0d3542), kC, 0.25f + 0.6f * lv));
    disc(s, X, Y, g.L(R * 0.36f), mix(hex(0x0b2630), kC, 0.35f + 0.65f * lv));
    disc(s, X, Y, g.L(R * 0.25f), mix(kC, kW, lv));
    ring(s, X, Y, g.L(R * 0.31f - 1), g.L(R * 0.31f + 1), kW, 0.5f);
  }

 private:
  float t_ = 0, next_ = 0;
  int q_ = -1;
};

/** The media progress bar: a cut-cornered bar to the position, a gold mark under its end. */
class Progress : public Shape {
 public:
  Geo g;
  float x0 = 168, x1 = 632, y = 488;
  void set(float f) {
    const float x = x0 + (x1 - x0) * clampf(f, 0, 1);
    if (fabsf(x - x_) < 0.6f) return;
    const float a = fminf(x, x_), b = fmaxf(x, x_);
    invalidate(Box{g.X(a - 16), g.Y(y - 16), g.X(b + 16), g.Y(y + 28)});
    x_ = x;
  }
  void draw(LvSurface &s) override {
    if (x_ - x0 > 1) {
      round_rect(s, g.X(x0), g.Y(y - 14), g.L(x_ - x0), g.L(28), 0, kC, 0.15f);
      hud_box(s, g.X(x0), g.Y(y - 9), g.L(fmaxf(x_ - x0, 13)), g.L(18), g.L(6), kC, kC, 0);
    }
    const float p[3][2] = {{g.X(x_), g.Y(y + 12)}, {g.X(x_ + 9), g.Y(y + 26)}, {g.X(x_ - 9), g.Y(y + 26)}};
    poly(s, p, 3, kGo);
  }

 private:
  float x_ = 168;
};

/** Sound bars under the title: they follow the audio card's three bands, low on the left, high on the right. */
class SoundBars : public Shape {
 public:
  static constexpr int kN = 24;
  Geo g;
  float x0 = 250, x1 = 550, base = 640, hmax = 66;
  void run(float dt, const uint8_t level[3]) {
    lv_.step(level, dt);
    if (!beat_.step(dt)) return;
    const float w = (x1 - x0) / kN;
    Box b{1e9f, 1e9f, -1e9f, -1e9f};
    for (int j = 0; j < kN; j++) {
      const float env = 0.35f + 0.65f * sinf(kPi * ((float)j + 0.5f) / kN);
      const float jit = 0.55f + 0.45f * (0.5f + 0.5f * sinf(beat_.t * (3.1f + 0.37f * (float)(j % 7)) + (float)j * 1.7f));
      const float v = fminf(lv_.v[j * 3 / kN], 10) / 10;
      const int h = (int)lroundf((3 + (hmax - 3) * env * v * jit) / 2) * 2;
      if (h == h_[j]) continue;
      const int lo = LV_MIN(h, h_[j]), hi = LV_MAX(h, h_[j]);
      h_[j] = h;
      b = box_union(b, Box{g.X(x0 + (float)j * w), g.Y(base - (float)hi - 1), g.X(x0 + (float)(j + 1) * w), g.Y(base - (float)lo + 1)});
    }
    if (b.x1 > 0) invalidate(b);
  }
  void draw(LvSurface &s) override {
    const float w = (x1 - x0) / kN;
    for (int j = 0; j < kN; j++) {
      if (h_[j] <= 0) continue;
      round_rect(s, g.X(x0 + (float)j * w + 2), g.Y(base - (float)h_[j]), g.L(w - 4), g.L((float)h_[j]), 0, kC, j % 3 == 1 ? 1.0f : 0.6f);
    }
  }

 private:
  Beat beat_;
  VoiceLevels lv_;
  int h_[kN] = {};
};

/** Dark lines across the hologram, so the cover looks projected. */
class HoloLines : public Shape {
 public:
  Box b{0, 0, 0, 0};
  float step = 5, k = 1;
  bool on = false;
  void show(bool v) {
    if (v == on) return;
    on = v;
    invalidate(b);
  }
  void draw(LvSurface &s) override {
    if (!on) return;
    for (float y = b.y0; y < b.y1; y += step * k) round_rect(s, b.x0, y, b.x1 - b.x0, 1.6f * k, 0, kHudBack, 0.45f);
  }
};

/** A tape that scrolls past a fixed pointer box, as on a fighter's display: range on the left, gallons on the right. */
class Ladder : public Shape {
 public:
  Geo g;
  float x = 138, y0 = 236, y1 = 566, step = 10;
  bool right = false, tenths = false;
  void set(float v, bool valid) {
    if (valid == valid_ && fabsf(v - v_) < step * 0.02f) return;
    v_ = v;
    valid_ = valid;
    const float s = right ? -1 : 1, xa = x - s * 4, xb = x + s * 140;
    invalidate(Box{g.X(fminf(xa, xb)), g.Y(y0 - 4), g.X(fmaxf(xa, xb)), g.Y(y1 + 4)});
  }
  void draw(LvSurface &s) override {
    const float sg = right ? -1 : 1, px = (y1 - y0) / (4 * step), cy = (y0 + y1) * 0.5f;
    const float v = valid_ ? v_ : 0;
    const float base = roundf(v / step) * step;
    char b[16];
    for (int q = -40; q <= 40; q++) {
      const float val = base + (float)q * step * 0.5f, y = cy - (val - v) * px;
      if (y < y0 || y > y1 || val < 0) continue;
      const bool major = (q & 1) == 0;
      const float l = major ? 18 : 9;
      round_rect(s, g.X(right ? x - l : x), g.Y(y - 1), g.L(l), g.L(2), 0, major ? kW : kD);
      if (major && fabsf(y - cy) > 26) {
        if (tenths) snprintf(b, sizeof(b), "%d", (int)lroundf(val));
        else snprintf(b, sizeof(b), "%d", (int)lroundf(val));
        text(s, &elc_sm_22, b, g.X(x + sg * 30), g.Y(y), right ? Align::Right : Align::Left, kP);
      }
    }
    // the pointer box, its point towards the tape
    const float bx = x + sg * 8, w = 94;
    float o[5][2] = {{bx, cy}, {bx + sg * 14, cy - 20}, {bx + sg * (14 + w), cy - 20}, {bx + sg * (14 + w), cy + 20}, {bx + sg * 14, cy + 20}};
    float in[5][2] = {{bx + sg * 3.6f, cy}, {bx + sg * 15.4f, cy - 17.5f}, {bx + sg * (11.5f + w), cy - 17.5f}, {bx + sg * (11.5f + w), cy + 17.5f}, {bx + sg * 15.4f, cy + 17.5f}};
    for (auto *p : {o, in}) {
      float q[5][2];
      for (int i = 0; i < 5; i++) {
        const int j = right ? (5 - i) % 5 : i;  // clockwise on the screen on both sides
        q[i][0] = g.X(p[j][0]);
        q[i][1] = g.Y(p[j][1]);
      }
      poly(s, q, 5, p == o ? kC : kHudBack);
    }
    if (!valid_) snprintf(b, sizeof(b), "---");
    else if (tenths) snprintf(b, sizeof(b), "%.1f", (double)v);
    else snprintf(b, sizeof(b), "%d", (int)lroundf(v));
    text(s, &elc_sm_28, b, g.X(bx + sg * (14 + w * 0.5f)), g.Y(cy), Align::Center, kW);
  }

 private:
  float v_ = -1;
  bool valid_ = false;
};

/** The status line at the top of the right screen: a box with arrows at both ends, red while something is wrong. */
class Banner : public Shape {
 public:
  Geo g;
  float y = 104;
  void set(bool bad) {
    if (bad == bad_) return;
    bad_ = bad;
    invalidate(Box{g.X(222), g.Y(y - 3), g.X(578), g.Y(y + 47)});
  }
  void draw(LvSurface &s) override {
    hud_box(s, g.X(225), g.Y(y), g.L(350), g.L(44), g.L(12), bad_ ? kHudAlarmBack : kHudBack, bad_ ? kAl : kD, g.L(2));
    const Rgb a = bad_ ? kAl : kC;
    const float l[3][2] = {{g.X(237), g.Y(y + 22)}, {g.X(249), g.Y(y + 11)}, {g.X(249), g.Y(y + 33)}};
    const float r[3][2] = {{g.X(563), g.Y(y + 22)}, {g.X(551), g.Y(y + 33)}, {g.X(551), g.Y(y + 11)}};
    poly(s, l, 3, a);
    poly(s, r, 3, a);
  }

 private:
  bool bad_ = true;
};

/** A small warning tag: outlined, filled red while it warns. */
class Tag : public Shape {
 public:
  Geo g;
  float cx = 0, cy = 0;
  const char *name = "";
  void set(bool on) {
    if (on == on_) return;
    on_ = on;
    invalidate(Box{g.X(cx - 48), g.Y(cy - 22), g.X(cx + 48), g.Y(cy + 22)});
  }
  void draw(LvSurface &s) override {
    hud_box(s, g.X(cx - 46), g.Y(cy - 20), g.L(92), g.L(40), g.L(10), on_ ? kHudAlarmFill : kHudBack, on_ ? kAl : kD, g.L(2));
    text(s, &elc_sm_22, name, g.X(cx), g.Y(cy), Align::Center, on_ ? hex(0xffffff) : kD);
  }

 private:
  bool on_ = true;
};

/** An arc fill with a softer, wider one under it: the display's glow. */
struct GlowArc {
  ArcFill *halo = nullptr, *arc = nullptr;
  void make(Face *f, ArcFill *h, ArcFill *a, const Geo &g, float cx, float cy, float r, float w, float p0, float p1, Rgb c, float halo_k = 1.7f) {
    (void)f;
    halo = h;
    arc = a;
    for (ArcFill *x : {halo, arc}) {
      x->cx = g.X(cx);
      x->cy = g.Y(cy);
      x->r = g.L(r);
      x->psi0 = p0;
      x->psi1 = p1;
      x->round_caps = false;
    }
    halo->width = g.L(w * halo_k);
    arc->width = g.L(w);
    colour(c);
  }
  void colour(Rgb c) {
    halo->c0 = halo->c1 = mix(hex(0x041820), c, 0.28f);
    arc->c0 = arc->c1 = c;
  }
  void set(float f) {
    halo->set(f);
    arc->set(f);
  }
  void alarm(bool on, Rgb c) {
    halo->set_override(on, mix(hex(0x1a0405), c, 0.3f));
    arc->set_override(on, c);
  }
};

// ---------------------------------------------------------------- speedometer

class IronSpeedo : public Face {
 public:
  static void lay(const Geo &g, Scale &s) {
    s.g = g;
    s.red_at = 100 / 120.0f;
  }
  void paint(Canvas888 &c, const Geo &g) override {
    base(c, g);
    Scale s;
    lay(g, s);
    s.ghosts(c);
    char b[8];
    for (int q = 0; q <= 120; q += 20) {
      snprintf(b, sizeof(b), "%d", q);
      const float a = -130 + 260 * (float)q / 120;
      txt(c, g, &elc_sm_28, b, polar_x(400, 270, a), polar_y(400, 270, a), q >= 100 ? kAl : kP);
    }
    for (float a : {45.0f, 135.0f, 225.0f, 315.0f}) band(c, g, 400, 392, 196, 2, a - 30, a + 30, kD, 0.8f);
    for (float a : {90.0f, 270.0f}) hud_arrow(c, g.X(polar_x(400, 196, a)), g.Y(polar_y(392, 196, a)), a + 180, g.L(14), g.L(14), kC);
    box(c, g, 342, 232, 116, 40, kC);
    spaced(c, g, &elc_sm_28, "MPH", 400, 470, kC);
    box(c, g, 286, 512, 228, 46, kD);
  }
  void build(lv_obj_t *root, const Geo &g) override {
    scale_ = add<Scale>(root);
    lay(g, *scale_);
    tape_ = add<Tape>(root);
    tape_->g = g;
    speed_ = lbl(root, g, &elc_sa_180d, kW, 400, 368, 400);
    head_ = lbl(root, g, &elc_sm_22, kW, 400, 252, 112);
    odo_ = lbl(root, g, &elc_sm_28, kW, 400, 535, 224);
    trip_ = lbl(root, g, &elc_sm_22, kC, 400, 584, 300, Align::Center, 1);
    note_ = lbl(root, g, &elc_sm_22, hex(0xffb347), 400, 535, 440);
  }
  void update(const GaugeData &d, float dt) override {
    const float v = mph_.step(d.fresh ? d.mph : 0, dt, 8.0f);
    scale_->set(v / 120.0f);
    char b[24];
    snprintf(b, sizeof(b), "%d", d.fresh ? LV_CLAMP(0, (int)(d.mph + 0.5f), 999) : 0);
    set_text(speed_, b);
    tape_->set(hd_.step(d.heading_deg, dt, 4.0f), d.heading_valid);
    strcpy(b, "--");
    if (d.heading_valid) snprintf(b, sizeof(b), "%d\xC2\xB0 %s", (int)(d.heading_deg + 0.5f) % 360, cardinal(d.heading_deg));
    set_text(head_, b);
    const bool note = d.banner && d.banner[0];
    set_text(note_, note ? d.banner : "");
    show(odo_, !note);
    b[0] = 0;
    if (!note) snprintf(b, sizeof(b), d.odo_valid ? "%.1f MI" : "------", (double)d.odo_mi);
    set_text(odo_, b);
    b[0] = 0;
    if (d.odo_valid) snprintf(b, sizeof(b), "TRIP  %.1f", (double)d.trip_mi);
    set_text(trip_, b);
  }

 private:
  Scale *scale_ = nullptr;
  Tape *tape_ = nullptr;
  lv_obj_t *speed_ = nullptr, *head_ = nullptr, *odo_ = nullptr, *trip_ = nullptr, *note_ = nullptr;
  Smooth mph_;
  SmoothHeading hd_;
};

// ---------------------------------------------------------------- tachometer: the arc reactor

/** One copper coil of the reactor: w across, h along the radius, its middle r out at angle a. Pixels. */
void coil(Canvas888 &c, float cx, float cy, float r, float a, float w, float h) {
  const float ux = sinf(rad(a)), uy = -cosf(rad(a)), tx = -uy, ty = ux;  // out, and across
  auto rect = [&](float u0, float u1, float v0, float v1, Rgb col, float opa) {
    // u along the radius (out), v across; clockwise on the screen
    const float q[4][2] = {{cx + ux * (r + u1) + tx * v0, cy + uy * (r + u1) + ty * v0}, {cx + ux * (r + u1) + tx * v1, cy + uy * (r + u1) + ty * v1},
                           {cx + ux * (r + u0) + tx * v1, cy + uy * (r + u0) + ty * v1}, {cx + ux * (r + u0) + tx * v0, cy + uy * (r + u0) + ty * v0}};
    poly(c, q, 4, col, opa);
  };
  const float hw = w * 0.5f, hh = h * 0.5f, e = w * 0.05f;
  rect(-hh - e, hh + e, -hw - e, hw + e, hex(0x2a1406), 1);
  rect(-hh, hh, -hw, hw, hex(0xb8632a), 1);
  const float pitch = h / 12;
  for (int j = 0; j < 12; j++) {
    const float u = hh - pitch * ((float)j + 0.45f);
    rect(u - pitch * 0.45f, u, -hw + e * 0.5f, hw - e * 0.5f, hex(j % 2 ? 0xe7a060 : 0x7a3a14), 1);
  }
  rect(-hh, hh, -hw, -hw + w * 0.22f, hex(0xffffff), 0.14f);
}

class IronTach : public Face {
 public:
  static constexpr float kRx = 400, kRy = 356, kR = 140;
  static void lay(const Geo &g, Scale &s) {
    s.g = g;
    s.red_at = 5 / 6.0f;
  }
  void paint(Canvas888 &c, const Geo &g) override {
    base(c, g);
    Scale s;
    lay(g, s);
    s.ghosts(c);
    for (int q = 0; q <= 6; q++) {
      const char n[2] = {(char)('0' + q), 0};
      const float a = -130 + 260 * (float)q / 6;
      txt(c, g, &elc_sm_28, n, polar_x(400, 270, a), polar_y(400, 270, a), q >= 5 ? kAl : kP);
    }
    // the reactor: a soft glow, a steel housing, the coils round a lit core
    const float X = g.X(kRx), Y = g.Y(kRy), R = g.L(kR);
    fill_annulus(c, box_circle(X, Y, R * 1.42f), X, Y, R * 0.9f, R * 1.42f, [&](float x, float y, Rgb &o) {
      const float t = vlen(x - X, y - Y) / (R * 1.42f);
      o = kC;
      return t < 0.55f ? 0.18f : 0.18f * (1 - t) / 0.45f;
    });
    disc_shaded(c, X, Y, R, [&](float x, float y) {
      const float t = clampf(((x - X) + (y - Y)) / (4 * R) + 0.5f, 0, 1);
      return t < 0.45f ? mix(hex(0xe8eef0), hex(0x7d8a91), t / 0.45f)
                       : (t < 0.7f ? mix(hex(0x7d8a91), hex(0x3a4248), (t - 0.45f) / 0.25f) : mix(hex(0x3a4248), hex(0xb9c4c9), (t - 0.7f) / 0.3f));
    });
    disc(c, X, Y, R * 0.93f, hex(0x0a1418));
    disc(c, X, Y, R * 0.8f, hex(0x0d3542));
    for (int j = 0; j < 10; j++) tick(c, X, Y, (float)j * 36, R * 0.46f, R * 0.8f, R * 0.07f, kW, false);
    for (int j = 0; j < 10; j++) coil(c, X, Y, R * 0.66f, (float)j * 36 + 18, R * 0.3f, R * 0.36f);
    disc_shaded(c, X, Y, R * 0.47f, [&](float x, float y) {
      const float t = clampf(((x - X) + (y - Y)) / (2 * R) + 0.5f, 0, 1);
      return mix(hex(0xe8eef0), hex(0x3a4248), t);
    });
    disc(c, X, Y, R * 0.4f, hex(0x0b2630));
    spaced(c, g, &elc_sm_22, "RPM", 400, 612, kC);
    box(c, g, 330, 640, 140, 44, kC);
  }
  void build(lv_obj_t *root, const Geo &g) override {
    scale_ = add<Scale>(root);
    lay(g, *scale_);
    core_ = add<ReactorLight>(root);
    core_->g = g;
    core_->cx = kRx;
    core_->cy = kRy;
    core_->R = kR;
    rpm_ = lbl(root, g, &elc_sa_56, kW, 400, 560, 300);
    head_ = lbl(root, g, &elc_sm_22, kW, 400, 662, 136);
  }
  void update(const GaugeData &d, float dt) override {
    const float v = rpm_s_.step(d.fresh ? d.rpm : 0, dt, 10.0f);
    scale_->set(v / 6000.0f);
    core_->run(dt, 0.55f + 0.45f * clampf(v / 6000.0f, 0, 1));
    char b[16];
    snprintf(b, sizeof(b), "%d", d.fresh ? LV_CLAMP(0, (int)d.rpm, 9999) : 0);
    set_text(rpm_, b);
    strcpy(b, "--");
    if (d.heading_valid) snprintf(b, sizeof(b), "%s  %d\xC2\xB0", cardinal(d.heading_deg), (int)(d.heading_deg + 0.5f) % 360);
    set_text(head_, b);
  }

 private:
  Scale *scale_ = nullptr;
  ReactorLight *core_ = nullptr;
  lv_obj_t *rpm_ = nullptr, *head_ = nullptr;
  Smooth rpm_s_;
};

// ---------------------------------------------------------------- clock

class IronClock : public Face {
 public:
  bool uses_sensors() const override { return false; }
  static void lay(const Geo &g, Scale &s) {
    s.g = g;
    s.a0 = 0;
    s.sweep = 360;
    s.r0 = 316;
    s.r1 = 328;
    s.glow = false;
    s.pointer = false;
  }
  void paint(Canvas888 &c, const Geo &g) override {
    base(c, g);
    Scale s;
    lay(g, s);
    s.ghosts(c);
    band(c, g, 400, 400, 290, 6, 0, 360, kF);
    band(c, g, 400, 400, 264, 14, 0, 360, hex(0x2a1d08));
    // two rings, as the display's own: a dashed one and four short arcs
    const float X = g.X(400), Y = g.Y(400);
    fill_annulus(c, box_circle(X, Y, g.L(238)), X, Y, g.L(234), g.L(238), [&](float x, float y, Rgb &o) {
      const float r = vlen(x - X, y - Y), at = fmodf((angle_of(x, y, X, Y) + 180) * kPi / 180 * 236, 94);
      if (!(at < 60 || (at >= 74 && at < 80))) return 0.0f;
      o = kD;
      return cover(fabsf(r - g.L(236)) - g.L(1));
    });
    for (int a = 0; a < 360; a += 90) band(c, g, 400, 400, 222, 3, (float)a, (float)a + 40, kC, 0.6f);
    static const char *const kN[4] = {"12", "3", "6", "9"};
    for (int i = 0; i < 4; i++) txt(c, g, &elc_sm_22, kN[i], polar_x(400, 196, 90.0f * (float)i), polar_y(400, 196, 90.0f * (float)i), kD);
    box(c, g, 286, 226, 228, 46, kD);
  }
  void build(lv_obj_t *root, const Geo &g) override {
    secs_ = add<Scale>(root);
    lay(g, *secs_);
    min_.make(this, add<ArcFill>(root), add<ArcFill>(root), g, 400, 400, 290, 6, 0, 360, kC, 2.4f);
    hour_.make(this, add<ArcFill>(root), add<ArcFill>(root), g, 400, 400, 264, 14, 0, 360, kGo, 1.5f);
    for (Bead **b : {&mb_, &hb_}) {
      *b = add<Bead>(root);
      (*b)->g = g;
    }
    mb_->r = 290;
    hb_->r = 264;
    hb_->c = hex(0xfff0c0);
    date_ = lbl(root, g, &elc_sm_22, kC, 400, 249, 220, Align::Center, 2);
    time_ = lbl(root, g, &elc_sa_136d, kW, 400, 392, 420);
    ampm_ = lbl(root, g, &elc_sm_28, kGo, 400, 490, 120, Align::Center, 4);
    sec_ = lbl(root, g, &elc_sm_28, kC, 400, 548, 120);
    place_ = lbl(root, g, &elc_sm_22, kP, 400, 604, 300);
  }
  void update(const GaugeData &d, float) override {
    char b[32];
    secs_->set(((float)(int)d.second + 1) / 60.0f);
    const float ma = (float)d.minute * 6 + d.second * 0.1f, ha = (float)(d.hour % 12) * 30 + (float)d.minute * 0.5f;
    min_.set(ma / 360);
    hour_.set(ha / 360);
    mb_->set(ma);
    hb_->set(ha);
    snprintf(b, sizeof(b), "%d:%02d", hour12(d.hour), d.minute);
    set_text(time_, b);
    set_text(ampm_, d.hour < 12 ? "AM" : "PM");
    snprintf(b, sizeof(b), "%02d", (int)d.second);
    set_text(sec_, b);
    date_caps(b, sizeof(b), d);
    set_text(date_, d.time_valid ? b : "NO TIME SOURCE");
    set_color(date_, d.time_valid ? kC : kAl);
    set_text(place_, d.place_text ? d.place_text : "");
  }

 private:
  Scale *secs_ = nullptr;
  GlowArc min_, hour_;
  Bead *mb_ = nullptr, *hb_ = nullptr;
  lv_obj_t *date_ = nullptr, *time_ = nullptr, *ampm_ = nullptr, *sec_ = nullptr, *place_ = nullptr;
};

// ---------------------------------------------------------------- fuel economy

class IronEcon : public Face {
 public:
  void paint(Canvas888 &c, const Geo &g) override {
    base(c, g);
    for (float x : {138.0f, 662.0f}) round_rect(c, g.X(x - 1), g.Y(236), g.L(2), g.L(330), 0, kD);
    txt(c, g, &elc_sm_22, "RANGE", 168, 210, kC, Align::Left);
    txt(c, g, &elc_sm_22, "GALLONS", 632, 210, kC, Align::Right);
    spaced(c, g, &elc_sm_22, "AVERAGE MPG", 400, 206, kC);
    box(c, g, 318, 412, 164, 48, kC);
    // the flight path marker
    ring(c, g.X(400), g.Y(530), g.L(13.25f), g.L(16.75f), kGo);
    round_rect(c, g.X(352), g.Y(529), g.L(33), g.L(3.5f), 0, kGo);
    round_rect(c, g.X(415), g.Y(529), g.L(33), g.L(3.5f), 0, kGo);
    round_rect(c, g.X(398.2f), g.Y(496), g.L(3.5f), g.L(19), 0, kGo);
  }
  void build(lv_obj_t *root, const Geo &g) override {
    range_ = add<Ladder>(root);
    range_->g = g;
    gal_ = add<Ladder>(root);
    gal_->g = g;
    gal_->x = 662;
    gal_->step = 1;
    gal_->right = gal_->tenths = true;
    avg_ = lbl(root, g, &elc_sa_136d, kW, 400, 318, 400);
    now_ = lbl(root, g, &elc_sm_28, kW, 400, 436, 160);
  }
  void update(const GaugeData &d, float dt) override {
    const bool ok = d.fresh && d.econ_valid;
    range_->set(range_s_.step(ok ? d.dte_mi : 0, dt, 3.0f), ok);
    gal_->set(gal_s_.step(d.fresh ? clampf(d.fuel_pct / 100.0f * d.tank_gal, 0, 99.9f) : 0, dt, 3.0f), d.fresh);
    char b[16] = "---";
    if (ok) snprintf(b, sizeof(b), "%.1f", (double)clampf(d.mpg_avg, 0, 99.9f));
    set_text(avg_, b);
    strcpy(b, "NOW  --");
    if (ok) snprintf(b, sizeof(b), "NOW  %d", LV_CLAMP(0, (int)(d.mpg_inst + 0.5f), 99));
    set_text(now_, b);
  }

 private:
  Ladder *range_ = nullptr, *gal_ = nullptr;
  lv_obj_t *avg_ = nullptr, *now_ = nullptr;
  Smooth range_s_, gal_s_;
};

// ---------------------------------------------------------------- media

class IronMedia : public Face {
 public:
  bool uses_sensors() const override { return false; }
  static constexpr float kArtX = 312, kArtY = 92, kArtD = 176;
  void paint(Canvas888 &c, const Geo &g) override {
    base(c, g);
    // the projector and its beam
    fill(c, Box{g.X(306), g.Y(270), g.X(494), g.Y(328)}, [&](float x, float y, Rgb &o) {
      const float v = (y - g.Y(272)) / g.L(54);
      if (v < 0 || v > 1) return 0.0f;
      const float half = g.L(lerpf(92, 46, v));
      o = kC;
      return cover(fabsf(x - g.X(400)) - half) * 0.45f * v;
    });
    for (int pass = 0; pass < 2; pass++) {
      const float rx = g.L(pass ? 34 : 60), ry = g.L(pass ? 5 : 11), X = g.X(400), Y = g.Y(328);
      fill(c, Box{X - rx - 1, Y - ry - 1, X + rx + 1, Y + ry + 1}, [&](float x, float y, Rgb &o) {
        o = pass ? kW : kC;
        return cover((vlen((x - X) / rx, (y - Y) / ry) - 1) * ry) * (pass ? 1.0f : 0.7f);
      });
    }
    // the hologram's frame; a note stands in it while there is no cover
    const float x = g.X(kArtX), y = g.Y(kArtY), d = g.L(kArtD), t = g.L(4), l = g.L(28);
    round_rect_ring(c, x - g.L(1), y - g.L(1), d + g.L(2), d + g.L(2), 0, g.L(2), kC, 0.8f);
    text(c, &elc_icons_56, "\xEE\x90\x85", x + d * 0.5f, y + d * 0.5f, Align::Center, kD);
    for (int i = 0; i < 2; i++) {
      const float cx = i ? x + d + g.L(2) : x - g.L(6), cy = i ? y + d + g.L(2) : y - g.L(6), sx = i ? -1 : 1;
      round_rect(c, i ? cx - l + t : cx, cy, l, t, 0, kW);
      round_rect(c, i ? cx : cx, i ? cy - l + t : cy, t, l, 0, kW);
      (void)sx;
    }
    hud_box(c, g.X(168), g.Y(479), g.L(464), g.L(18), g.L(6), kF, kF, 0);
    round_rect(c, g.X(246), g.Y(641), g.L(308), g.L(2), 0, kD);
  }
  void build(lv_obj_t *root, const Geo &g) override {
    art_.build(root, g.X(kArtX + kArtD * 0.5f), g.Y(kArtY + kArtD * 0.5f), g.L(kArtD), 0, Rgb{0, 0, 0}, 0, true, kHudBack, kC);
    lines_ = add<HoloLines>(root);
    lines_->b = Box{g.X(kArtX), g.Y(kArtY), g.X(kArtX + kArtD), g.Y(kArtY + kArtD)};
    lines_->k = g.s;
    bar_ = add<Progress>(root);
    bar_->g = g;
    sound_ = add<SoundBars>(root);
    sound_->g = g;
    title_ = lbl(root, g, &elc_sa_46, kW, 400, 390, 560);
    artist_ = lbl(root, g, &elc_sm_28, kC, 400, 438, 560);
    t0_ = lbl(root, g, &elc_sm_22, kW, 168, 526, 120, Align::Left);
    t1_ = lbl(root, g, &elc_sm_22, kD, 632, 526, 120, Align::Right);
    under_ = lbl(root, g, &elc_sm_22, kD, 400, 676, 440, Align::Center, 4);
  }
  void update(const GaugeData &d, float dt) override {
    art_.update(d.media_connected ? d.art_px : nullptr, d.art_w, d.art_h, d.art_stride, d.art_id);
    lines_->show(art_.visible());
    set_text(title_, media_title(d));
    set_text(artist_, media_artist(d));
    const bool t = d.media_connected && d.media_duration > 0;
    bar_->set(t ? d.media_elapsed / d.media_duration : radio_signal(d));
    sound_->run(dt, d.media_level);
    char b[12] = "";
    if (t) fmt_mmss(b, sizeof(b), d.media_elapsed);
    set_text(t0_, b);
    b[0] = 0;
    if (t) fmt_mmss(b, sizeof(b), d.media_duration);
    set_text(t1_, b);
    set_text(under_, !d.media_connected ? "" : (!t && d.media_detail && d.media_detail[0] ? d.media_detail : (d.media_radio ? "RADIO" : "BLUETOOTH")));
  }

 private:
  ArtDisc art_;
  HoloLines *lines_ = nullptr;
  Progress *bar_ = nullptr;
  SoundBars *sound_ = nullptr;
  lv_obj_t *title_ = nullptr, *artist_ = nullptr, *t0_ = nullptr, *t1_ = nullptr, *under_ = nullptr;
};

// ---------------------------------------------------------------- right display: systems check

class IronRight : public Face {
 public:
  static constexpr float kFy = 318, kDy = 544, kDr = 70;
  static constexpr float kDx[3] = {214, 400, 586};
  void paint(Canvas888 &c, const Geo &g) override {
    base(c, g);
    ring(c, g.X(400), g.Y(kFy), g.L(149.25f), g.L(150.75f), kD, 0.7f);
    band(c, g, 400, kFy, 132, 22, -135, 135, kF);
    band(c, g, 400, kFy, 132, 22, -135, -135 + 270 * 0.12f, kRedOff);
    for (int j = 0; j < 11; j++) tick(c, g.X(400), g.Y(kFy), -135 + 27 * (float)j, g.L(150), g.L(160), g.L(2), kD, false);
    static const float kRed[3][2] = {{0.8125f, 1}, {0, 0.14f}, {1, 1}};
    static const char *const kName[3] = {"TEMP", "OIL", "AMP"};
    for (int i = 0; i < 3; i++) {
      const float X = g.X(kDx[i]), Y = g.Y(kDy);
      disc(c, X, Y, g.L(kDr), kHudBack, 0.8f);
      ring(c, X, Y, g.L(kDr - 1), g.L(kDr + 1), kD, 0.8f);
      band(c, g, kDx[i], kDy, kDr - 12, 10, -130, 130, kF);
      if (kRed[i][0] < 1) band(c, g, kDx[i], kDy, kDr - 12, 10, -130 + 260 * kRed[i][0], -130 + 260 * kRed[i][1], kRedZone);
      (void)kName;
    }
    tick(c, g.X(kDx[2]), g.Y(kDy), 0, g.L(kDr - 20), g.L(kDr - 4), g.L(2), kD, false);  // 0 A
  }
  void build(lv_obj_t *root, const Geo &g) override {
    banner_ = add<Banner>(root);
    banner_->g = g;
    fuel_.make(this, add<ArcFill>(root), add<ArcFill>(root), g, 400, kFy, 132, 22, -135, 135, kC, 1.6f);
    static const char *const kName[3] = {"TEMP", "OIL", "AMP"};
    for (int i = 0; i < 3; i++) {
      for (int j = 0; j < (i == 2 ? 2 : 1); j++) {
        ArcFill *a = dial_[i][j] = add<ArcFill>(root);
        a->cx = g.X(kDx[i]);
        a->cy = g.Y(kDy);
        a->r = g.L(kDr - 12);
        a->width = g.L(10);
        a->round_caps = false;
        a->c0 = a->c1 = kC;
        a->psi0 = i == 2 ? (j ? -130 : 0) : -130;
        a->psi1 = i == 2 ? (j ? 0 : 130) : 130;
        a->from_end = i == 2 && j == 1;  // discharge runs back from the middle
      }
      val_[i] = lbl(root, g, &elc_sa_38, kW, kDx[i], kDy + 2, 2 * kDr - 24);
      name_[i] = lbl(root, g, &elc_sm_22, kC, kDx[i], kDy + kDr + 22, 140, Align::Center, 4);
      set_text(name_[i], kName[i]);
    }
    static const char *const kTag[3] = {"GEN", "OIL", "HOT"};
    for (int i = 0; i < 3; i++) {
      tag_[i] = add<Tag>(root);
      tag_[i]->g = g;
      tag_[i]->cx = 290 + 110 * (float)i;
      tag_[i]->cy = 678;
      tag_[i]->name = kTag[i];
    }
    g_ = g;
    fuel_v_ = lbl(root, g, &elc_sa_136d, kW, 386, 306, 240, Align::Center);
    pct_ = lbl(root, g, &elc_sa_38, kC, 466, 330, 60, Align::Left);
    set_text(pct_, "%");
    fuel_cap_ = lbl(root, g, &elc_sm_22, kC, 400, 384, 260, Align::Center, 4);
    say_ = lbl(root, g, &elc_sm_22, kC, 400, 126, 300, Align::Center, 2);
  }
  void update(const GaugeData &d, float dt) override {
    t_ += dt;
    if (t_ > 3600) t_ = 0;
    const bool f = d.fresh;
    const bool low_fuel = f && d.fuel_pct < 12, hot = f && d.coolant_f > 230;
    const bool low_oil = f && d.rpm > 400 && d.oil_psi < 8, gen = f && d.charging == 0;
    const bool bad = low_oil || hot || gen;
    // the fuel ring; on reserve it flickers like the old reactor running down
    fuel_.set(s_[0].step(f ? d.fuel_pct / 100.0f : 0, dt, 2.0f));
    float flick = 1;
    if (low_fuel) {
      const float p = fmodf(t_, 1.9f) / 1.9f;
      flick = p < 0.07f ? 1 : p < 0.10f ? 0.3f : p < 0.44f ? 1 : p < 0.47f ? 0.55f : p < 0.52f ? 1 : p < 0.54f ? 0.4f : 1;
    }
    fuel_.alarm(low_fuel, mix(hex(0x2a0808), kAl, flick));
    char b[24] = "--";
    if (f) snprintf(b, sizeof(b), "%d", LV_CLAMP(0, (int)(d.fuel_pct + 0.5f), 100));
    set_text(fuel_v_, b);
    {  // the number and its % sign, centred together
      const float wn = text_width(&elc_sa_136d, b), wp = text_width(&elc_sa_38, "%"), gap = g_.L(6);
      const float left = g_.X(400) - (wn + gap + wp) * 0.5f;
      lv_obj_set_x(fuel_v_, (lv_coord_t)lroundf(left + wn * 0.5f - g_.L(120)));
      lv_obj_set_x(pct_, (lv_coord_t)lroundf(left + wn + gap));
    }
    set_color(fuel_v_, low_fuel ? mix(hex(0x3a0a0a), kHudAlarmText, flick) : kW);
    set_color(pct_, low_fuel ? kAl : kC);
    b[0] = 0;
    if (low_fuel && d.econ_valid) snprintf(b, sizeof(b), "%d MI LEFT", LV_CLAMP(0, (int)(d.dte_mi + 0.5f), 999));
    set_text(fuel_cap_, b[0] ? b : "FUEL");
    set_color(fuel_cap_, low_fuel ? kAl : kC);
    // the three dials
    const float u[3] = {
        s_[1].step(f ? (d.coolant_f - 100.0f) / 160.0f : 0, dt, 2.0f),
        s_[2].step(f ? d.oil_psi / 60.0f : 0, dt, 4.0f),
        s_[3].step(f ? d.amp / 100.0f : 0, dt, 4.0f),
    };
    const bool warn[3] = {hot, low_oil, false};
    dial_[0][0]->set(u[0]);
    dial_[1][0]->set(u[1]);
    dial_[2][0]->set(fmaxf(u[2], 0));
    dial_[2][1]->set(fmaxf(-u[2], 0));
    for (int i = 0; i < 3; i++) {
      for (int j = 0; j < (i == 2 ? 2 : 1); j++) dial_[i][j]->set_override(warn[i], kAl);
      b[0] = 0;
      if (f) {
        if (i == 0) snprintf(b, sizeof(b), "%d\xC2\xB0", LV_CLAMP(-99, (int)d.coolant_f, 999));
        else if (i == 1) snprintf(b, sizeof(b), "%d", LV_CLAMP(0, (int)(d.oil_psi + 0.5f), 999));
        else snprintf(b, sizeof(b), "%+d", LV_CLAMP(-99, (int)d.amp, 99));
      } else {
        strcpy(b, "--");
      }
      set_text(val_[i], b);
      set_color(val_[i], warn[i] ? kHudAlarmText : kW);
      set_color(name_[i], warn[i] ? kAl : kC);
    }
    tag_[0]->set(gen);
    tag_[1]->set(low_oil);
    tag_[2]->set(hot);
    // the status line; a warning in it blinks
    const bool red = bad || low_fuel;
    banner_->set(red);
    set_text(say_, !f ? "" : low_oil ? "LOW OIL PRESSURE" : hot ? "OVERHEATING" : gen ? "NOT CHARGING" : low_fuel ? "RESERVE POWER"
                 : d.charging < 0 ? "KEY OFF" : "ALL SYSTEMS NORMAL");
    set_color(say_, red ? kHudAlarmText : kC);
    show(say_, !red || fmodf(t_, 1.0f) < 0.5f);
  }

 private:
  Banner *banner_ = nullptr;
  GlowArc fuel_;
  ArcFill *dial_[3][2] = {};
  Tag *tag_[3] = {};
  lv_obj_t *val_[3] = {}, *name_[3] = {}, *fuel_v_ = nullptr, *pct_ = nullptr, *fuel_cap_ = nullptr, *say_ = nullptr;
  Smooth s_[4];
  float t_ = 0;
  Geo g_;
};
constexpr float IronRight::kDx[3];

}  // namespace

Face *make_ironman(GaugeFace f) {
  switch (f) {
    case GaugeFace::Speedo:
      return new IronSpeedo();
    case GaugeFace::Tach:
      return new IronTach();
    case GaugeFace::Clock:
      return new IronClock();
    case GaugeFace::Econ:
      return new IronEcon();
    case GaugeFace::Media:
      return new IronMedia();
    case GaugeFace::Right:
    default:
      return new IronRight();
  }
}

}  // namespace gauge
