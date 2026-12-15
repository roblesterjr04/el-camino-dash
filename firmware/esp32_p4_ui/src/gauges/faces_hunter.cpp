// Hunter theme: a submarine's control room. Seafoam panel with slotted bolts, brass bezel, drum counters, an engine order
// telegraph, a gyrocompass, tank levels with hull-opening lights, a 24-hour clock with ship's bells, a sonar waterfall
// and a periscope. Rigged for red it is all shades of red, as a control room is at night.
// The painter runs per pixel: always build it optimised, even in -Os firmware builds.
#pragma GCC optimize("O3", "fast-math")

#include <stdio.h>
#include <string.h>

#include <initializer_list>

#include "face.h"

namespace gauge {

namespace {

// The colours of the rig in use, set by rig() before a face is made (one face exists at a time).
bool s_red = false;
Rgb kPanel, kPanelLo, kPanelHi, kBlack, kDark, kWell, kWhite, kDim, kBrass, kBrassOff, kRed, kGreen, kOnRed, kCut;

/** Any other colour: itself, or rigged for red a red as bright as it was. */
Rgb tone(uint32_t h) {
  const Rgb c = hex(h);
  if (!s_red) return c;
  const float y = (0.30f * c.r + 0.59f * c.g + 0.11f * c.b) / 255.0f;
  return Rgb{255.0f * clampf(y * 1.05f, 0, 1), 74.0f * y * y, 53.0f * y * y};
}

/** Rigged for red: what reads is mid red, so that kRed, the warnings, is left as the brightest thing on the panel. */
void rig(bool red) {
  s_red = red;
  kPanel = hex(red ? 0x3a0a07 : 0x8ea598);
  kPanelLo = hex(red ? 0x210504 : 0x5f7569);
  kPanelHi = hex(red ? 0x5c120c : 0xb4c6ba);
  kBlack = hex(red ? 0x080101 : 0x0d100f);
  kDark = hex(red ? 0x1c0403 : 0x1d2321);
  kWell = hex(red ? 0x170302 : 0x1a1f1d);
  kWhite = hex(red ? 0xe23a28 : 0xf1efe4);
  kDim = hex(red ? 0xa32a1d : 0x98a39c);
  kBrass = hex(red ? 0xe23a28 : 0xd3a24a);
  kBrassOff = hex(red ? 0x3a0a07 : 0x3a3526);
  kRed = hex(red ? 0xff5a44 : 0xe8402f);
  kGreen = hex(red ? 0xc03122 : 0x58d68a);
  kOnRed = hex(red ? 0x080101 : 0x140302);
  kCut = hex(red ? 0x9a281b : 0x24302a);
}

/** Warnings flash when everything is red, since their colour no longer sets them apart: on for 2/3 of a 0.9 s beat. */
struct Flash {
  float t = 0;
  bool step(bool warning, float dt) {
    if (!warning || !s_red) {
      t = 0;
      return true;
    }
    t += dt;
    if (t >= 0.9f) t = fmodf(t, 0.9f);
    return t < 0.6f;
  }
};

const char *const kDash = "\xE2\x80\x94";

/** Text on the dial with its baseline at y (design units). */
void txt(Canvas888 &c, const Geo &g, const lv_font_t *f, const char *s, float x, float y, Rgb col) {
  text(c, f, s, g.X(x), on_base(f, g.Y(y)), Align::Center, col);
}
lv_obj_t *lbl(lv_obj_t *root, const Geo &g, const lv_font_t *f, Rgb col, float x, float y, float w) {
  return label(root, f, col, g.X(x), on_base(f, g.Y(y)), g.L(w), Align::Center);
}
void box(Canvas888 &c, const Geo &g, float x, float y, float w, float h, Rgb col, float r = 0) {
  round_rect(c, g.X(x), g.Y(y), g.L(w), g.L(h), g.L(r), col);
}
/** "low oil" → "LOW OIL" (ASCII letters only; the rest of UTF-8 passes through). */
void upper(char *out, size_t n, const char *s) {
  size_t k = 0;
  for (; s && *s && k + 1 < n; s++) out[k++] = *s >= 'a' && *s <= 'z' ? (char)(*s - 32) : *s;
  while (k && ((unsigned char)out[k - 1] & 0xC0) == 0x80 && s && *s) k--;  // never cut a character in half
  out[k] = 0;
}

/** The panel, its bolts and the round instrument. */
void housing_body(Canvas888 &c, const Geo &g, Rgb face) {
  const float cx = g.cx(), cy = g.cy();
  fill(c, Box{0, 0, (float)c.w, (float)c.h}, [&](float, float, Rgb &o) {
    o = kPanel;
    return 1.0f;
  });
  for (int i = 0; i < 8; i++) {
    const float a = 22.5f + 45.0f * (float)i, x = polar_x(cx, g.L(376), a), y = polar_y(cy, g.L(376), a);
    const float s = rad(a * 3.7f + 20.0f), dx = g.L(8) * cosf(s), dy = g.L(8) * sinf(s);
    disc(c, x, y + g.L(1.5f), g.L(13), kPanelLo);
    disc(c, x, y, g.L(12), kPanelHi);
    bar(c, x - dx, y - dy, x + dx, y + dy, g.L(4), kPanelLo);
  }
  disc(c, cx, cy, g.L(354), kPanelLo);
  disc(c, cx, cy, g.L(349), kBrass);
  disc(c, cx, cy, g.L(342), face);
}

/** The owner's boats, one a display, engraved in the panel above and below the instrument. */
struct Boat {
  const char *name, *hull;
};
const Boat kGeorgia = {"USS GEORGIA", "729"}, kNevada = {"USS NEVADA", "733"}, kJeffersonCity = {"USS JEFFERSON CITY", "759"};
void engrave(Canvas888 &c, const Geo &g, const Boat &b) {
  // A light edge below the cut, as engraving catches the light.
  text_arc(c, &elc_b_22, b.name, g.cx(), g.cy() + g.L(1.3f), g.L(377), 0, true, kPanelHi, g.L(1));
  text_arc(c, &elc_b_22, b.name, g.cx(), g.cy(), g.L(377), 0, true, kCut, g.L(1));
  text_arc(c, &elc_b_22, b.hull, g.cx(), g.cy() + g.L(1.3f), g.L(377), 180, false, kPanelHi, g.L(3));
  text_arc(c, &elc_b_22, b.hull, g.cx(), g.cy(), g.L(377), 180, false, kCut, g.L(3));
}

void housing(Canvas888 &c, const Geo &g, const Boat &boat, Rgb face) {
  housing_body(c, g, face);
  engrave(c, g, boat);
}

void housing(Canvas888 &c, const Geo &g, const Boat &boat) { housing(c, g, boat, kBlack); }

/** Silver dolphins (the enlisted submarine warfare insignia): a boat bow on, bow planes out, a dolphin on each side. About
 *  252 x 70 design units around (x, y). */
void silver_dolphins(Canvas888 &c, const Geo &g, float x, float y) {
  auto shape = [](float px, float py) {  // distance in design units; the two sides mirror
    const float ax = fabsf(px);
    auto cap = [&](float x0, float y0, float r0, float x1, float y1, float r1) { return sd_uneven_capsule(ax, py, x0, y0, r0, x1, y1, r1); };
    float d = cap(27, 5, 1.6f, 40, -1, 7.5f);                 // beak
    d = fminf(d, cap(40, -1, 7.5f, 64, -6, 10.0f));           // head
    d = fminf(d, cap(64, -6, 10.0f, 92, 1, 6.5f));            // body
    d = fminf(d, cap(92, 1, 6.5f, 112, 14, 2.6f));            // tail
    d = fminf(d, cap(111, 13, 3.0f, 126, 6, 1.2f));           // flukes
    d = fminf(d, cap(111, 13, 3.0f, 118, 28, 1.2f));
    d = fminf(d, cap(66, -13, 5.0f, 82, -25, 1.0f));          // dorsal fin
    d = fminf(d, cap(56, 3, 4.5f, 68, 18, 1.2f));             // flipper
    d = fminf(d, cap(0, 14, 4.0f, 46, 14, 1.8f));             // bow plane
    d = fminf(d, sd_circle(px, py, 0, 9, 17));                // hull
    d = fminf(d, sd_round_rect(px, py, -6.5f, -32, 13, 34, 3));  // sail
    return d;
  };
  fill(c, Box{g.X(x - 130), g.Y(y - 36), g.X(x + 130), g.Y(y + 34)}, [&](float px, float py, Rgb &o) {
    const float u = (px - g.X(x)) / g.s, v = (py - g.Y(y)) / g.s, d = shape(u, v);
    if (d > 1.5f) return 0.0f;
    // Cast metal: lit from above, falling away at the edges.
    const float lift = clampf(-d / 5.0f, 0, 1), up = shape(u, v - 2.5f) - d;
    o = mix(tone(0x59646a), tone(0xdde4e6), clampf(0.30f + 0.45f * lift + 0.16f * up, 0, 1));
    return cover(d * g.s);
  });
  for (float side : {-1.0f, 1.0f}) {
    disc(c, g.X(x + 41 * side), g.Y(y - 3), g.L(1.8f), kDark);
    seg(c, g.X(x + 29 * side), g.Y(y + 5.5f), g.X(x + 39 * side), g.Y(y + 3), g.L(1.2f), kDark);
  }
  ring(c, g.X(x), g.Y(y + 9), g.L(11), g.L(12.2f), tone(0x59646a));
}

/** Triangle pointing at radius r1, its base at r0 and ±w degrees wide. */
template <class S>
void pointer(S &s, float cx, float cy, float a, float r0, float r1, float w, Rgb col) {
  const float p[3][2] = {{polar_x(cx, r1, a), polar_y(cy, r1, a)},
                         {polar_x(cx, r0, a + w), polar_y(cy, r0, a + w)},
                         {polar_x(cx, r0, a - w), polar_y(cy, r0, a - w)}};
  poly(s, p, 3, col);
}

// ---------------------------------------------------------------- live parts (shared ones, in this theme's colours)

void dress(CompassCard &c) {
  c.ink = kWhite;
  c.north = kBrass;
  c.dead = kPanelLo;
  c.font = &elc_np_26;
}
void dress(Drums &d) {
  d.frame_c = kPanelLo;
  d.back = kWell;
  d.ink = kWhite;
  d.last_ink = kBlack;
  d.font = &elc_np_32;
}

// ---------------------------------------------------------------- speedometer

class HunterSpeedo : public Face {
 public:
  void paint(Canvas888 &c, const Geo &g) override {
    housing(c, g, kGeorgia);
    txt(c, g, &elc_np_32, "MPH", 400, 464, kDim);
  }
  void build(lv_obj_t *root, const Geo &g) override {
    card_ = add<CompassCard>(root);
    dress(*card_);
    card_->cx = g.cx();
    card_->cy = g.cy();
    card_->k = g.s;
    card_->r_out = g.L(332);
    card_->r_text = g.L(268);
    card_->degrees = true;
    mark_ = add<Mark>(root);
    mark_->g = g;
    speed_ = add<Drums>(root);
    dress(*speed_);
    speed_->place(g, 400, 262, 108, 158);
    speed_->font = &elc_np_150d;
    speed_->figures(104);
    odo_ = add<Drums>(root);
    dress(*odo_);
    odo_->place(g, 400, 544, 30, 40);
    odo_->last_white = true;
    point_ = lbl(root, g, &elc_np_44, kBrass, 400, 230, 260);
    knots_ = lbl(root, g, &elc_np_32, kBrass, 400, 514, 300);
    plate_ = rect(root, g.X(250), g.Y(538), g.L(300), g.L(48), kRed, g.L(5));
    note_ = label(root, &elc_np_26, kOnRed, g.X(400), g.Y(562), g.L(288), Align::Center);
  }
  void update(const GaugeData &d, float dt) override {
    char b[40];
    if (d.heading_valid) {
      const float h = d.heading_deg;
      card_->set(h, true);
      snprintf(b, sizeof(b), "%s %03d\xC2\xB0", cardinal(d.heading_deg), (int)(d.heading_deg + 0.5f) % 360);
    } else {
      card_->set(0, false);
      snprintf(b, sizeof(b), "%s", kDash);
    }
    set_text(point_, b);
    const int mph = d.fresh ? LV_CLAMP(0, (int)(d.mph + 0.5f), 999) : 0;
    snprintf(b, sizeof(b), "%02d", mph);
    speed_->set(b);
    snprintf(b, sizeof(b), "%d KNOTS", d.fresh ? (int)(d.mph * 0.868976f + 0.5f) : 0);
    set_text(knots_, b);
    const bool note = d.banner && d.banner[0];
    show(plate_, note);
    set_bg(plate_, flash_.step(note, dt) ? kRed : kPanelHi);
    set_text(note_, note ? d.banner : "");
    b[0] = 0;
    if (!note) {
      if (d.odo_valid) snprintf(b, sizeof(b), "%06ld", (long)(d.odo_mi * 10.0f + 0.5f) % 10000000L);
      else snprintf(b, sizeof(b), "------");
    }
    odo_->set(b);
  }

 private:
  /** The brass lubber line at the top: the card turns under it. */
  struct Mark : public Shape {
    Geo g;
    void draw(LvSurface &s) override {
      const float p[3][2] = {{g.X(382), g.Y(60)}, {g.X(418), g.Y(60)}, {g.X(400), g.Y(104)}};
      poly(s, p, 3, kBrass);
    }
  };
  CompassCard *card_ = nullptr;
  Mark *mark_ = nullptr;
  Drums *speed_ = nullptr, *odo_ = nullptr;
  lv_obj_t *point_ = nullptr, *knots_ = nullptr, *plate_ = nullptr, *note_ = nullptr;
  Flash flash_;
};

// ---------------------------------------------------------------- tachometer

/** Engine order telegraph: 1000 rpm an order. */
class Telegraph : public Shape {
 public:
  Geo g;
  static constexpr int kN = 6;
  static float angle(float u) { return -135.0f + 270.0f * u; }
  template <class S>
  static void order(S &s, const Geo &g, int i, bool on) {
    static const char *const kNames[kN] = {"STOP", "1/3", "2/3", "STD", "FULL", "FLANK"};
    arc_band(s, g.cx(), g.cy(), g.L(200), g.L(298), angle((float)i / kN) + 0.7f, angle((float)(i + 1) / kN) - 0.7f, on ? kWhite : kDark, false);
    const float a = angle(((float)i + 0.5f) / kN);
    text(s, i == 5 ? &elc_np_26 : &elc_np_32, kNames[i], polar_x(g.cx(), g.L(250), a), polar_y(g.cy(), g.L(250), a), Align::Center,
         on ? kBlack : (i == 5 ? kRed : kDim));
  }
  void set(float rpm) {
    const float u = clampf(rpm / 6000.0f, 0, 1);
    const int at = LV_MIN((int)(u * kN), kN - 1);
    if (at != at_) {
      invalidate(wedge(at_));
      invalidate(wedge(at));
      at_ = at;
    }
    if (fabsf(angle(u) - a_) > 0.05f) {
      hand();
      a_ = angle(u);
      hand();
    }
  }
  void draw(LvSurface &s) override {
    order(s, g, at_, true);
    pointer(s, g.cx(), g.cy(), a_, g.L(162), g.L(194), 6, kBrass);
    tick(s, g.cx(), g.cy(), a_, g.L(301), g.L(336), g.L(10), kBrass);
  }

 private:
  Box wedge(int i) const { return box_arc_band(g.cx(), g.cy(), g.L(200), g.L(298), angle((float)i / kN), angle((float)(i + 1) / kN)); }
  void hand() {
    invalidate(box_arc_band(g.cx(), g.cy(), g.L(162), g.L(194), a_ - 7, a_ + 7));
    invalidate(box_arc_band(g.cx(), g.cy(), g.L(301), g.L(336), a_ - 2, a_ + 2));
  }
  int at_ = 0;
  float a_ = -135;
};

class HunterTach : public Face {
 public:
  void paint(Canvas888 &c, const Geo &g) override {
    const float cx = g.cx(), cy = g.cy();
    housing(c, g, kNevada);
    for (int i = 0; i < Telegraph::kN; i++) Telegraph::order(c, g, i, false);
    arc_band(c, cx, cy, g.L(304), g.L(312), Telegraph::angle(5.0f / 6.0f), Telegraph::angle(1), kRed, false);
    for (int i = 0; i <= 30; i++) {
      const bool big = i % 5 == 0;
      tick(c, cx, cy, Telegraph::angle((float)i / 30.0f), g.L(big ? 304 : 318), g.L(332), g.L(big ? 6 : 3), i >= 25 ? kRed : kWhite);
    }
    txt(c, g, &elc_np_32, "RPM", 400, 482, kDim);
    disc(c, cx, g.Y(622), g.L(100), kPanelLo);
    disc(c, cx, g.Y(622), g.L(95), kWell);
  }
  void build(lv_obj_t *root, const Geo &g) override {
    orders_ = add<Telegraph>(root);
    orders_->g = g;
    card_ = add<CompassCard>(root);
    dress(*card_);
    card_->cx = g.cx();
    card_->cy = g.Y(622);
    card_->k = g.s;
    card_->r_out = g.L(94);
    card_->r_text = g.L(66);
    mark_ = add<Mark>(root);
    mark_->g = g;
    rpm_ = lbl(root, g, &elc_np_128d, kWhite, 400, 432, 340);
    order_ = lbl(root, g, &elc_np_26, kBrass, 400, 318, 280);
    point_ = lbl(root, g, &elc_np_44, kWhite, 400, 630, 90);
    deg_ = lbl(root, g, &elc_np_26, kDim, 400, 658, 60);
  }
  void update(const GaugeData &d, float dt) override {
    static const char *const kOrders[6] = {"ALL STOP", "AHEAD 1/3", "AHEAD 2/3", "AHEAD STANDARD", "AHEAD FULL", "AHEAD FLANK"};
    const float v = rpm_s_.step(d.fresh ? d.rpm : 0, dt, 10.0f);
    orders_->set(v);
    set_text(order_, kOrders[LV_CLAMP(0, (int)(v / 1000.0f), 5)]);
    const bool over = v >= 5000.0f;
    set_color(order_, !over ? kBrass : flash_.step(over, dt) ? kRed : kPanelHi);
    char b[16];
    snprintf(b, sizeof(b), "%d", d.fresh ? LV_CLAMP(0, (int)d.rpm, 9999) : 0);
    set_text(rpm_, b);
    set_color(rpm_, v >= 5000.0f ? kRed : kWhite);
    if (d.heading_valid) {
      card_->set(d.heading_deg, true);
      snprintf(b, sizeof(b), "%03d", (int)(d.heading_deg + 0.5f) % 360);
    } else {
      card_->set(0, false);
      b[0] = 0;
    }
    set_text(deg_, b);
    set_text(point_, d.heading_valid ? cardinal(d.heading_deg) : kDash);
  }

 private:
  struct Mark : public Shape {
    Geo g;
    void draw(LvSurface &s) override {
      const float p[3][2] = {{g.X(391), g.Y(522)}, {g.X(409), g.Y(522)}, {g.X(400), g.Y(546)}};
      poly(s, p, 3, kBrass);
    }
  };
  Telegraph *orders_ = nullptr;
  CompassCard *card_ = nullptr;
  Mark *mark_ = nullptr;
  lv_obj_t *rpm_ = nullptr, *order_ = nullptr, *point_ = nullptr, *deg_ = nullptr;
  Smooth rpm_s_;
  Flash flash_;
};

// ---------------------------------------------------------------- right display

/** One tank's hull-opening light: a green bar is shut (good), an open red circle is trouble. */
class HullLight : public Shape {
 public:
  Geo g;
  float x = 0;
  /** 0 dark (no data), 1 shut, 2 open. */
  void set(int v) {
    if (v == v_) return;
    v_ = v;
    invalidate(Box{g.X(x - 34), g.Y(543), g.X(x + 34), g.Y(599)});
  }
  void draw(LvSurface &s) override {
    if (v_ == 2) ring(s, g.X(x), g.Y(571), g.L(13.5f), g.L(22.5f), kRed);
    else round_rect(s, g.X(x - 25), g.Y(566), g.L(50), g.L(10), 0.0f, v_ ? kGreen : kDark);
  }

 private:
  int v_ = 0;
};

class HunterRight : public Face {
 public:
  static constexpr float kTop = 262, kBot = 512;
  static float col(int i) { return 205.0f + 130.0f * (float)i; }
  void paint(Canvas888 &c, const Geo &g) override {
    static const char *const kNames[4] = {"FUEL", "TEMP", "OIL", "AMPS"};
    housing(c, g, kJeffersonCity);
    silver_dolphins(c, g, 400, 130);
    for (int i = 0; i < 4; i++) {
      const float x = col(i), span = kBot - kTop;
      txt(c, g, &elc_np_26, kNames[i], x, 200, kDim);
      box(c, g, x - 34, kTop - 4, 68, span + 8, kPanelLo, 6);
      box(c, g, x - 29, kTop, 58, span, kWell);
      // The danger zone down the right edge: low fuel, hot, low oil.
      if (i == 0) box(c, g, x + 21, kBot - span * 0.12f, 8, span * 0.12f, kRed);
      if (i == 1) box(c, g, x + 21, kTop, 8, span * (1.0f - 130.0f / 160.0f), kRed);
      if (i == 2) box(c, g, x + 21, kBot - span * 8.0f / 60.0f, 8, span * 8.0f / 60.0f, kRed);
      for (int k = 1; k < 10; k++) box(c, g, x + 9, kBot - span * (float)k / 10.0f - 1, k == 5 ? 10 : 6, 2, kDim);
      box(c, g, x - 40, 538, 80, 66, kPanelLo, 6);
      box(c, g, x - 37, 541, 74, 60, tone(0x000000), 4);
    }
  }
  void build(lv_obj_t *root, const Geo &g) override {
    g_ = g;
    for (int i = 0; i < 4; i++) {
      fill_[i] = rect(root, g.X(col(i) - 29), g.Y(kBot), g.L(36), 1, kWhite);
      val_[i] = lbl(root, g, &elc_np_44, kWhite, col(i), 246, 124);
      light_[i] = add<HullLight>(root);
      light_[i]->g = g;
      light_[i]->x = col(i);
    }
    rect(root, g.X(col(3) - 29), g.Y((kTop + kBot) * 0.5f - 2), g.L(58), g.L(4), kBrass);  // no charge, no drain
    plate_ = rect(root, g.X(235), g.Y(626), g.L(330), g.L(50), kDark, g.L(5));
    say_ = label(root, &elc_np_32, kGreen, g.X(400), g.Y(652), g.L(324), Align::Center);
  }
  void update(const GaugeData &d, float dt) override {
    const bool f = d.fresh;
    const bool low_fuel = f && d.fuel_pct < 12, hot = f && d.coolant_f > 230;
    const bool low_oil = f && d.rpm > 400 && d.oil_psi < 8, gen = f && d.charging == 0;
    const bool bad[4] = {low_fuel, hot, low_oil, gen}, any = low_oil || hot || gen || low_fuel;
    const bool lit = flash_.step(any, dt);
    const float u[4] = {
        s_[0].step(f ? d.fuel_pct / 100.0f : 0, dt, 2.0f),
        s_[1].step(f ? (d.coolant_f - 100.0f) / 160.0f : 0, dt, 2.0f),
        s_[2].step(f ? d.oil_psi / 60.0f : 0, dt, 4.0f),
        s_[3].step(f ? (d.amp + 100.0f) / 200.0f : 0.5f, dt, 4.0f),
    };
    for (int i = 0; i < 4; i++) {
      const float at = clampf(u[i], 0, 1), from = i == 3 ? 0.5f : 0.0f;
      const int y0 = (int)lroundf(g_.Y(kBot - (kBot - kTop) * fmaxf(at, from))), y1 = (int)lroundf(g_.Y(kBot - (kBot - kTop) * fminf(at, from)));
      if (lv_obj_get_style_y(fill_[i], 0) != y0 || lv_obj_get_style_height(fill_[i], 0) != y1 - y0) {
        lv_obj_set_pos(fill_[i], (lv_coord_t)lroundf(g_.X(col(i) - 29)), (lv_coord_t)y0);
        lv_obj_set_height(fill_[i], (lv_coord_t)(y1 - y0));
      }
      set_bg(fill_[i], !bad[i] ? kWhite : lit ? kRed : kPanelHi);
      set_color(val_[i], bad[i] ? kRed : kWhite);
      light_[i]->set(!f ? 0 : (bad[i] ? 2 : 1));
      char b[16];
      if (!f) snprintf(b, sizeof(b), "%s", kDash);
      else if (i == 0) snprintf(b, sizeof(b), "%d%%", (int)d.fuel_pct);
      else if (i == 1) snprintf(b, sizeof(b), "%d\xC2\xB0", (int)d.coolant_f);
      else if (i == 2) snprintf(b, sizeof(b), "%d", (int)(d.oil_psi + 0.5f));
      else snprintf(b, sizeof(b), "%+d", (int)d.amp);
      set_text(val_[i], b);
    }
    set_text(say_, !f ? "" : low_oil ? "LOW OIL PRESSURE" : hot ? "OVERHEATING" : gen ? "NOT CHARGING" : low_fuel ? "LOW FUEL"
                   : d.charging < 0 ? "KEY OFF" : "STRAIGHT BOARD");
    set_color(say_, any ? kOnRed : (d.charging < 0 ? kDim : kGreen));
    set_bg(plate_, !any ? kDark : lit ? kRed : kPanelHi);
  }

 private:
  Geo g_;
  lv_obj_t *fill_[4] = {}, *val_[4] = {}, *plate_ = nullptr, *say_ = nullptr;
  HullLight *light_[4] = {};
  Smooth s_[4];
  Flash flash_;
};

// ---------------------------------------------------------------- clock

/** The hour hand of the 24-hour dial and the eight ship's bells. */
class Watch : public Shape {
 public:
  Geo g;
  void set(float hour_deg, int bells) {
    if (fabsf(hour_deg - a_) > 0.05f) {
      invalidate(hand());
      a_ = hour_deg;
      invalidate(hand());
    }
    if (bells != bells_) {
      bells_ = bells;
      invalidate(Box{g.X(230), g.Y(462), g.X(570), g.Y(500)});
    }
  }
  void draw(LvSurface &s) override {
    pointer(s, g.cx(), g.cy(), a_, g.L(206), g.L(246), 5, kBrass);
    for (int i = 0; i < 8; i++) {  // struck in pairs, so shown in pairs
      const float x = 400.0f + ((float)i - 3.5f) * 34.0f + ((float)(i / 2) - 1.5f) * 14.0f, y = 478;
      const Rgb c = i < bells_ ? kBrass : kBrassOff;
      disc(s, g.X(x), g.Y(y - 4), g.L(8.5f), c);
      const float p[4][2] = {{g.X(x - 8.3f), g.Y(y - 3)}, {g.X(x + 8.3f), g.Y(y - 3)}, {g.X(x + 13), g.Y(y + 11)}, {g.X(x - 13), g.Y(y + 11)}};
      poly(s, p, 4, c);
      round_rect(s, g.X(x - 4), g.Y(y + 13), g.L(8), g.L(5), g.L(2), c);
    }
  }

 private:
  Box hand() const { return box_arc_band(g.cx(), g.cy(), g.L(206), g.L(246), a_ - 6, a_ + 6); }
  float a_ = 0;
  int bells_ = 0;
};

class HunterClock : public Face {
 public:
  bool uses_sensors() const override { return false; }
  static void lay(const Geo &g, Blocks &b) {
    for (int i = 0; i < 60; i++) {
      const bool big = i % 5 == 0;
      const float a = 6.0f * (float)i, w = big ? 0.7f : 0.45f;
      b.add_arc(g.cx(), g.cy(), g.L(big ? 306 : 316), g.L(332), a - w, a + w, kBrass);
    }
  }
  /** Bells struck by this minute: one every half hour of the watch. The dog watches (16 to 20) are two hours each, and the
   *  second one counts 1, 2, 3 and then 8. */
  static int bells(int minute_of_day) {
    const int half = minute_of_day / 30;
    if (half >= 37 && half < 40) return half - 36;
    if (half == 36) return 4;
    return half % 8 ? half % 8 : 8;
  }
  static const char *watch(int hour) {
    return hour < 4 ? "MID WATCH" : hour < 8 ? "MORNING WATCH" : hour < 12 ? "FORENOON WATCH" : hour < 16 ? "AFTERNOON WATCH"
         : hour < 18 ? "FIRST DOG WATCH" : hour < 20 ? "SECOND DOG WATCH" : "EVENING WATCH";
  }
  void paint(Canvas888 &c, const Geo &g) override {
    housing(c, g, kNevada);
    Blocks b;
    lay(g, b);
    Blocks::ghosts(c, b, [](int) { return kBrassOff; });
    for (int h = 1; h <= 24; h++) {
      char n[8];
      snprintf(n, sizeof(n), "%02d", h);
      text(c, h % 2 ? &elc_np_26 : &elc_np_32, n, polar_x(g.cx(), g.L(274), (float)h * 15), polar_y(g.cy(), g.L(274), (float)h * 15),
           Align::Center, h % 2 ? kDim : kWhite);
    }
  }
  void build(lv_obj_t *root, const Geo &g) override {
    sec_ = add<Blocks>(root);
    lay(g, *sec_);
    watch_ = add<Watch>(root);
    watch_->g = g;
    date_ = lbl(root, g, &elc_np_32, kDim, 400, 300, 300);
    time_ = lbl(root, g, &elc_np_150d, kWhite, 400, 430, 400);
    name_ = lbl(root, g, &elc_np_26, kDim, 400, 536, 320);
  }
  void update(const GaugeData &d, float) override {
    char b[32];
    sec_->set(first_bits((int)d.second + 1));
    const int m = d.hour * 60 + d.minute;
    watch_->set((float)m * 0.25f, d.time_valid ? bells(m) : 0);
    snprintf(b, sizeof(b), "%02d%02d", d.hour, d.minute);
    set_text(time_, b);
    if (d.time_valid) date_caps(b, sizeof(b), d);
    else snprintf(b, sizeof(b), "NO TIME SOURCE");
    set_text(date_, b);
    set_color(date_, d.time_valid ? kDim : kRed);
    upper(b, sizeof(b), d.place_text ? d.place_text : "");
    set_text(name_, d.time_valid ? watch(d.hour) : b);
  }

 private:
  Blocks *sec_ = nullptr;
  Watch *watch_ = nullptr;
  lv_obj_t *date_ = nullptr, *time_ = nullptr, *name_ = nullptr;
};

// ---------------------------------------------------------------- media

class HunterMedia : public Face {
 public:
  bool uses_sensors() const override { return false; }
  void paint(Canvas888 &c, const Geo &g) override {
    const Rgb sea = tone(0x04100a);
    housing(c, g, kNevada, sea);
    // Sonar waterfall: noise with three contacts drifting through it, newest at the top.
    const Rgb kLevel[4] = {tone(0x0a2a18), tone(0x12482a), tone(0x2b8a50), tone(0xa4ffc6)};
    constexpr int kW = 8, kH = 7, kY0 = 128, kRows = (400 - kY0) / kH;
    for (int j = 0; j < kRows; j++) {
      const float y = (float)(kY0 + j * kH), t = (float)j / kRows, off = 400.0f - y;
      const float half = sqrtf(326.0f * 326.0f - off * off);
      const float at[3] = {452.0f + 26.0f * sinf(t * 3.1f), 250.0f + 60.0f * t, 610.0f - 28.0f * t * t};
      static const float kLoud[3] = {1.0f, 0.5f, 0.42f};
      for (int i = (int)(-half / kW) + 1; i < (int)(half / kW); i++) {
        const uint32_t seed = (uint32_t)(j * 4099 + i + 2048);
        float v = powf(hash01(seed), 2.2f) * 0.42f;
        for (int k = 0; k < 3; k++) {
          const float d = fabsf(404.0f + (float)(i * kW) - at[k]) / kW;
          if (d < 1.6f) v = fmaxf(v, kLoud[k] * (1.0f - 0.45f * d) * (0.72f + 0.28f * hash01(seed * 31u + 7u)));
        }
        const int lv = v < 0.10f ? -1 : v < 0.22f ? 0 : v < 0.36f ? 1 : v < 0.62f ? 2 : 3;
        if (lv < 0) continue;
        const int x0 = (int)lroundf(g.X((float)(400 + i * kW))), x1 = (int)lroundf(g.X((float)(400 + (i + 1) * kW)));
        const int y0 = (int)lroundf(g.Y(y)), y1 = (int)lroundf(g.Y(y + kH));
        fill(c, Box{(float)x0, (float)y0, (float)x1, (float)y1}, [&](float, float, Rgb &o) {
          o = kLevel[lv];
          return 1.0f;
        });
      }
    }
    static const char *const kBearing[3] = {"270", "000", "090"};
    for (int i = 0; i < 3; i++) {
      const float x = 278.0f + 122.0f * (float)i;
      txt(c, g, &elc_np_26, kBearing[i], x, 118, kGreen);
      box(c, g, x - 1.5f, 122, 3, 8, kGreen);
    }
    arc_chord(c, g, 404);
    box(c, g, 180, 572, 440, 22, tone(0x12482a));
  }
  void build(lv_obj_t *root, const Geo &g) override {
    g_ = g;
    art_.build(root, g.X(400), g.Y(266), g.L(252), g.L(4), kGreen, g.L(3), s_red, hex(0x0a0101), hex(0xff6a50));
    bar_ = rect(root, g.X(180), g.Y(572), g.L(440), g.L(22), kGreen);
    for (int i = 1; i < 10; i++) rect(root, g.X(180.0f + 44.0f * (float)i - 1.5f), g.Y(572), g.L(3), g.L(22), tone(0x04100a));
    title_ = lbl(root, g, &elc_np_56, kWhite, 400, 484, 590);
    artist_ = lbl(root, g, &elc_np_32, kDim, 400, 540, 560);
    time_ = lbl(root, g, &elc_np_32, kGreen, 400, 646, 400);
  }
  void update(const GaugeData &d, float) override {
    art_.update(d.media_connected ? d.art_px : nullptr, d.art_w, d.art_h, d.art_stride, d.art_id);
    char b[96], e[12], u[12];
    upper(b, sizeof(b), media_title(d));
    set_text(title_, b);
    upper(b, sizeof(b), media_artist(d));
    set_text(artist_, b);
    const bool t = d.media_connected && d.media_duration > 0;
    const lv_coord_t w = (lv_coord_t)lroundf(g_.L(440) * clampf(t ? d.media_elapsed / d.media_duration : radio_signal(d), 0, 1));
    show(bar_, w > 0);
    if (w > 0 && lv_obj_get_style_width(bar_, 0) != w) lv_obj_set_width(bar_, w);
    b[0] = 0;
    if (t) {
      fmt_mmss(e, sizeof(e), d.media_elapsed);
      fmt_mmss(u, sizeof(u), d.media_duration);
      snprintf(b, sizeof(b), "%s / %s", e, u);
    } else if (d.media_connected && d.media_detail) {
      upper(b, sizeof(b), d.media_detail);
    }
    set_text(time_, b);
  }

 private:
  /** A line across the glass. */
  static void arc_chord(Canvas888 &c, const Geo &g, float y) { box(c, g, 60, y, 680, 4, kGreen); }
  Geo g_;
  ArtDisc art_;
  lv_obj_t *bar_ = nullptr, *title_ = nullptr, *artist_ = nullptr, *time_ = nullptr;
};

// ---------------------------------------------------------------- fuel economy

constexpr float kSea = 452;  // the horizon
inline float mpg_x(float mpg) { return 170.0f + 460.0f * clampf(mpg, 0, 40) / 40.0f; }

/** The contact on the horizon, at the average economy, with its brass mark. */
class Ship : public Shape {
 public:
  Geo g;
  void set(float x) {
    if (fabsf(x - x_) < 0.3f) return;
    invalidate(area());
    x_ = x;
    invalidate(area());
  }
  void draw(LvSurface &s) override {
    const Rgb hull = tone(0x08161a);
    auto r = [&](float x0, float y0, float x1, float y1) { round_rect(s, g.X(x_ + x0), g.Y(kSea + y0), g.L(x1 - x0), g.L(y1 - y0), 0.0f, hull); };
    const float p[4][2] = {{g.X(x_ - 58), g.Y(kSea - 14)}, {g.X(x_ + 56), g.Y(kSea - 14)}, {g.X(x_ + 48), g.Y(kSea + 1)}, {g.X(x_ - 50), g.Y(kSea + 1)}};
    poly(s, p, 4, hull);
    r(-44, -34, -18, -13);
    r(-38, -48, -30, -33);
    r(10, -40, 14, -13);
    r(34, -34, 38, -13);
    r(-12, -19, 50, -13);
    const float m[3][2] = {{g.X(x_), g.Y(kSea - 56)}, {g.X(x_ - 12), g.Y(kSea - 76)}, {g.X(x_ + 12), g.Y(kSea - 76)}};
    poly(s, m, 3, kBrass);
  }

 private:
  Box area() const { return Box{g.X(x_ - 60), g.Y(kSea - 78), g.X(x_ + 60), g.Y(kSea + 3)}; }
  float x_ = 170;
};

class HunterEcon : public Face {
 public:
  void paint(Canvas888 &c, const Geo &g) override {
    housing(c, g, kNevada, tone(0x000000));
    // The view: dusk bands down to the horizon, then the sea.
    const struct { float y; Rgb c; } kSky[] = {{60, tone(0x16323c)}, {190, tone(0x1d404a)}, {280, tone(0x285059)}, {350, tone(0x3b666a)}, {406, tone(0x5d847e)}, {kSea, tone(0x0c2229)}};
    fill_annulus(c, box_circle(g.cx(), g.cy(), g.L(334)), g.cx(), g.cy(), 0, g.L(334), [&](float x, float y, Rgb &o) {
      const float v = (y - g.y0) / g.s;
      for (const auto &b : kSky) {
        if (v >= b.y) o = b.c;
      }
      return cover(sd_circle(x, y, g.cx(), g.cy(), g.L(334)));
    });
    for (int k = 0; k < 64; k++) {  // swell, longer as it comes closer
      const float y = kSea + 6.0f + powf((float)k / 64.0f, 1.6f) * 240.0f, w = 14.0f + (y - kSea) * 0.28f;
      const float half = sqrtf(fmaxf(330.0f * 330.0f - (y - 396.0f) * (y - 396.0f), 0));
      const float x = 400.0f - half + hash01((uint32_t)k * 97u + 5u) * (2.0f * half - w);
      box(c, g, x, y, w, 2.0f + (y - kSea) * 0.014f, tone(0x1c3d45));
    }
    box(c, g, 100, kSea - 1.5f, 600, 3, kWhite);
    for (int m = 0; m <= 40; m += 2) {
      const bool big = m % 10 == 0;
      const float w = big ? 4 : 2;
      box(c, g, mpg_x((float)m) - w * 0.5f, kSea, w, big ? 20 : 10, kWhite);
      if (big) {
        char b[8];
        snprintf(b, sizeof(b), "%d", m);
        txt(c, g, &elc_np_26, b, mpg_x((float)m), kSea + 50, kWhite);
      }
    }
    box(c, g, 398.5f, 72, 3, 78, kWhite);  // the stadimeter scale
    for (int i = 0; i < 5; i++) box(c, g, i & 1 ? 392 : 384, 83.0f + 16.0f * (float)i, i & 1 ? 16 : 32, 2, kWhite);
    txt(c, g, &elc_np_26, "AVERAGE MPG", 400, 336, kWhite);
    static const char *const kNames[3] = {"NOW", "RANGE, MI", "GALLONS"};
    for (int i = 0; i < 3; i++) txt(c, g, &elc_np_26, kNames[i], 248.0f + 152.0f * (float)i, 628, tone(0xb5c8c4));
  }
  void build(lv_obj_t *root, const Geo &g) override {
    ship_ = add<Ship>(root);
    ship_->g = g;
    avg_ = lbl(root, g, &elc_np_128d, kWhite, 400, 290, 420);
    for (int i = 0; i < 3; i++) val_[i] = lbl(root, g, &elc_np_56, kWhite, 248.0f + 152.0f * (float)i, 590, 150);
  }
  void update(const GaugeData &d, float dt) override {
    const bool ok = d.fresh && d.econ_valid;
    ship_->set(mpg_x(avg_s_.step(ok ? d.mpg_avg : 0, dt, 3.0f)));
    char b[16];
    snprintf(b, sizeof(b), "%s", kDash);
    if (ok) snprintf(b, sizeof(b), "%.1f", (double)d.mpg_avg);
    set_text(avg_, b);
    snprintf(b, sizeof(b), "%s", kDash);
    if (ok) snprintf(b, sizeof(b), "%d", (int)(d.mpg_inst + 0.5f));
    set_text(val_[0], b);
    if (ok) snprintf(b, sizeof(b), "%d", (int)(d.dte_mi + 0.5f));
    set_text(val_[1], b);
    snprintf(b, sizeof(b), "%s", kDash);
    if (d.fresh) snprintf(b, sizeof(b), "%.1f", (double)(d.fuel_pct / 100.0f * d.tank_gal));
    set_text(val_[2], b);
  }

 private:
  Ship *ship_ = nullptr;
  lv_obj_t *avg_ = nullptr, *val_[3] = {};
  Smooth avg_s_;
};

}  // namespace

Face *make_hunter(GaugeFace f, bool red) {
  rig(red);
  switch (f) {
    case GaugeFace::Speedo:
      return new HunterSpeedo();
    case GaugeFace::Tach:
      return new HunterTach();
    case GaugeFace::Clock:
      return new HunterClock();
    case GaugeFace::Econ:
      return new HunterEcon();
    case GaugeFace::Media:
      return new HunterMedia();
    case GaugeFace::Right:
    default:
      return new HunterRight();
  }
}

}  // namespace gauge
