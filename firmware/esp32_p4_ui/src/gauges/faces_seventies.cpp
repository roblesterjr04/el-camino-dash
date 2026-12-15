// 70s theme: the instruments of a 1970s German sports car. Matte black dials in thin black bezels, large white figures,
// heavy white ticks, thick orange needles running under big black caps, drum counters, and a car radio's tuning scale.
// The painter runs per pixel: always build it optimised, even in -Os firmware builds.
#pragma GCC optimize("O3", "fast-math")

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "face.h"
#include "night.h"

namespace gauge {

namespace {

const Rgb kFace = hex(0x101111), kCase = hex(0x050505), kCap = hex(0x191a1a), kRim = hex(0x343636), kWell = hex(0x060606);
const Rgb kWhite = hex(0xf7f6f0), kDim = hex(0x9a9b98), kOff = hex(0x4a4c4b);
const Rgb kOrange = hex(0xff5a1e), kRed = hex(0xe3231a);
// The moving parts' colours in the light there is, set by light_up() before a face is made (one face exists at a time).
// paint() always uses daylight colours: the finished dial is relit as a whole.
bool s_night = false;
Rgb pDim;  // small print on the dial: painted stronger at night, when there is less light on it
Rgb lWhite, lDim, lOff, lOrange, lCap, lRim;

void light_up(bool night) {
  s_night = night;
  pDim = night ? mul(kWhite, 0.9f) : kDim;
  const auto l = [&](Rgb c, float r) { return night ? lit(kBulbGlow, c, r) : c; };
  lWhite = l(kWhite, 330);  // readouts: as bright as the figures out at the rim, whatever their place
  lDim = l(kDim, 330);
  lOff = l(kOff, 330);
  lOrange = l(kOrange, 350);
  lCap = l(kCap, 60);
  lRim = l(kRim, 340);
}

class SeventiesFace : public Face {
 public:
  const Glow *glow() const override { return s_night ? &kBulbGlow : nullptr; }
};

const char *const kDash = "\xE2\x80\x94";

void txt(Canvas888 &c, const Geo &g, const lv_font_t *f, const char *s, float x, float y, Rgb col) {
  text(c, f, s, g.X(x), on_base(f, g.Y(y)), Align::Center, col);
}
lv_obj_t *lbl(lv_obj_t *root, const Geo &g, const lv_font_t *f, Rgb col, float x, float y, float w) {
  return label(root, f, col, g.X(x), on_base(f, g.Y(y)), g.L(w), Align::Center);
}

/** A figure on the dial, the middle of its capitals at (r, psi). `cap` is the figures' height in design units. */
void figure(Canvas888 &c, const Geo &g, const lv_font_t *f, const char *s, float r, float psi, float cap) {
  txt(c, g, f, s, polar_x(400, r, psi), polar_y(400, r, psi) + cap * 0.5f, kWhite);
}

/** The bezel, rolled over toward the glass, and the dial. */
void housing(Canvas888 &c, const Geo &g) {
  const float cx = g.cx(), cy = g.cy();
  fill(c, Box{0, 0, (float)c.w, (float)c.h}, [&](float, float, Rgb &o) {
    o = kCase;
    return 1.0f;
  });
  ring_shaded(c, cx, cy, g.L(362), g.L(400), [&](float x, float y) {
    const float t = clampf((vlen(x - cx, y - cy) / g.s - 362.0f) / 38.0f, 0, 1);
    const float up = 0.5f - 0.5f * (y - cy) / g.L(400);  // a little more light on the top edge
    return mix(hex(0x0b0b0b), mix(hex(0x2c2e2e), hex(0x4a4d4d), up), smooth(0.0f, 0.45f, t) * (1.0f - smooth(0.45f, 0.95f, t)));
  });
  disc(c, cx, cy, g.L(364), kFace);
}

/** The black cover over a needle's pivot. Drawn above the needle. A lit one is a warning lamp. */
class Cap : public Shape {
 public:
  float cx = 0, cy = 0, r = 70, k = 1;
  void place(const Geo &g, float x, float y, float radius) {
    k = g.s;
    cx = g.X(x);
    cy = g.Y(y);
    r = g.L(radius);
  }
  void light(bool on) {
    if (on == lit_) return;
    lit_ = on;
    invalidate(box_circle(cx, cy, r));
  }
  void draw(LvSurface &s) override {
    fill_annulus(s, box_circle(cx + 3 * k, cy + 7 * k, r + 5 * k), cx + 3 * k, cy + 7 * k, r - 10 * k, r + 5 * k, [&](float x, float y, Rgb &o) {
      o = Rgb{0, 0, 0};
      return 0.55f * (1.0f - smooth(-2.0f, 5.0f * k, sd_circle(x, y, cx + 3 * k, cy + 7 * k, r)));
    });
    disc(s, cx, cy, r, lCap);
    ring(s, cx, cy, r - 3 * k, r, lRim);
    if (lit_) disc(s, cx, cy, r - 9 * k, kRed);
  }

 private:
  bool lit_ = false;
};

void paint_needle(Needle *n, const Geo &g, float len, float base, float tip) {
  n->cx = g.cx();
  n->cy = g.cy();
  n->len = g.L(len);
  n->w_base = g.L(base);
  n->w_tip = g.L(tip);
  n->color = lOrange;
}

void dress(Drums &d, const Geo &g) {
  d.frame_c = hex(0x2c2d2d);
  d.back = hex(0x040404);
  d.ink = lWhite;
  d.last_ink = kFace;
  d.gap = 2;
  d.rim = 5;
  d.font = &elc_bs_44;
  d.figures(31);  // the font does not scale with the screen
  (void)g;
}

// ---------------------------------------------------------------- speedometer

class SeventiesSpeedo : public SeventiesFace {
 public:
  static float angle(float mph) { return -130.0f + 260.0f * clampf(mph, 0, 150) / 150.0f; }
  void paint(Canvas888 &c, const Geo &g) override {
    housing(c, g);
    for (int v = 0; v <= 150; v += 5) {
      const bool big = v % 10 == 0;
      tick(c, g.cx(), g.cy(), angle((float)v), g.L(big ? 306 : 326), g.L(354), g.L(big ? 11 : 5), kWhite);
    }
    for (int v = 0; v <= 140; v += 20) {
      char b[8];
      snprintf(b, sizeof(b), "%d", v);
      figure(c, g, &elc_bs_54, b, 258, angle((float)v), 38);
    }
    txt(c, g, &elc_bs_34, "mph", 400, 288, pDim);
  }
  void build(lv_obj_t *root, const Geo &g) override {
    odo_ = add<Drums>(root);
    dress(*odo_, g);
    odo_->place(g, 400, 518, 34, 48);
    odo_->last_white = true;
    point_ = lbl(root, g, &elc_bs_44, lWhite, 400, 628, 120);
    plate_ = rect(root, g.X(246), g.Y(514), g.L(308), g.L(56), kRed, g.L(5));
    note_ = label(root, &elc_bs_26, kWhite, g.X(400), g.Y(542), g.L(300), Align::Center);
    needle_ = add<Needle>(root);
    paint_needle(needle_, g, 324, 18, 9);
    needle_->psi = angle(0);
    add<Cap>(root)->place(g, 400, 400, 70);
  }
  void update(const GaugeData &d, float dt) override {
    needle_->set(angle(mph_.step(d.fresh ? d.mph : 0, dt, 8.0f)));
    set_text(point_, d.heading_valid ? cardinal(d.heading_deg) : kDash);
    set_color(point_, d.heading_valid ? lWhite : lOff);
    const bool note = d.banner && d.banner[0];
    show(plate_, note);
    set_text(note_, note ? d.banner : "");
    char b[16] = "";
    if (!note) {
      if (d.odo_valid) snprintf(b, sizeof(b), "%06ld", (long)(d.odo_mi * 10.0f + 0.5f) % 10000000L);
      else snprintf(b, sizeof(b), "------");
    }
    odo_->set(b);
  }

 private:
  Needle *needle_ = nullptr;
  Drums *odo_ = nullptr;
  lv_obj_t *point_ = nullptr, *plate_ = nullptr, *note_ = nullptr;
  Smooth mph_;
};

// ---------------------------------------------------------------- tachometer

class SeventiesTach : public SeventiesFace {
 public:
  static float angle(float rpm) { return -130.0f + 260.0f * clampf(rpm, 0, 6000) / 6000.0f; }
  void paint(Canvas888 &c, const Geo &g) override {
    housing(c, g);
    arc_band(c, g.cx(), g.cy(), g.L(328), g.L(354), angle(5000), angle(6000), kRed, false);
    for (int v = 0; v <= 6000; v += 200) {
      const bool big = v % 1000 == 0;
      tick(c, g.cx(), g.cy(), angle((float)v), g.L(big ? 298 : 328), g.L(354), g.L(big ? 13 : 5), kWhite);
    }
    for (int v = 0; v <= 6; v++) {
      const char b[2] = {(char)('0' + v), 0};
      figure(c, g, &elc_bs_76d, b, 242, angle((float)v * 1000), 53);
    }
    txt(c, g, &elc_bs_34, "RPM", 400, 282, pDim);
    txt(c, g, &elc_bs_26, "x 1000", 400, 314, pDim);
    disc(c, g.cx(), g.Y(596), g.L(98), hex(0x2c2d2d));
    disc(c, g.cx(), g.Y(596), g.L(95), kWell);
  }
  void build(lv_obj_t *root, const Geo &g) override {
    card_ = add<CompassCard>(root);
    card_->cx = g.cx();
    card_->cy = g.Y(596);
    card_->k = g.s;
    card_->r_out = g.L(92);
    card_->r_text = g.L(62);
    card_->ink = lWhite;
    card_->north = lOrange;
    card_->dead = lOff;
    card_->font = &elc_bs_26;
    point_ = label(root, &elc_bs_34, lWhite, g.X(400), g.Y(596), g.L(72), Align::Center);
    Mark *m = add<Mark>(root);
    m->g = g;
    needle_ = add<Needle>(root);
    paint_needle(needle_, g, 324, 18, 9);
    needle_->psi = angle(0);
    add<Cap>(root)->place(g, 400, 400, 70);
  }
  void update(const GaugeData &d, float dt) override {
    needle_->set(angle(rpm_.step(d.fresh ? d.rpm : 0, dt, 10.0f)));
    if (d.heading_valid) card_->set(d.heading_deg, true);
    else card_->set(0, false);
    set_text(point_, d.heading_valid ? cardinal(d.heading_deg) : "");
  }

 private:
  struct Mark : public Shape {
    Geo g;
    void draw(LvSurface &s) override {
      const float p[3][2] = {{g.X(387), g.Y(492)}, {g.X(413), g.Y(492)}, {g.X(400), g.Y(516)}};
      poly(s, p, 3, lOrange);
    }
  };
  Needle *needle_ = nullptr;
  CompassCard *card_ = nullptr;
  lv_obj_t *point_ = nullptr;
  Smooth rpm_;
};

// ---------------------------------------------------------------- right display

/** One instrument with a gauge in each quarter; the cover hides the pivots and is the warning lamp. */
class SeventiesRight : public SeventiesFace {
 public:
  struct Quarter {
    float mid;
    const char *name, *low, *half, *high;
    float red0, red1;  // the danger zone as fractions of the scale; equal = none
  };
  static const Quarter &quarter(int i) {
    static const Quarter q[4] = {
        {-45, "FUEL", "0", "1/2", "1", 0, 0.12f},
        {45, "TEMP", "100", "180", "260", 130.0f / 160.0f, 1},
        {225, "OIL", "0", "30", "60", 0, 8.0f / 60.0f},
        {135, "AMPS", "-60", "0", "+60", 0, 0},
    };
    return q[i];
  }
  /** Every scale reads left to right, so the lower two run against the clock. */
  static float angle(int i, float u) {
    const float m = quarter(i).mid, a = -34.0f + 68.0f * clampf(u, 0, 1);
    return i >= 2 ? m - a : m + a;
  }
  void paint(Canvas888 &c, const Geo &g) override {
    housing(c, g);
    for (int i = 0; i < 4; i++) {
      const Quarter &q = quarter(i);
      if (q.red1 > q.red0) {
        const float a = angle(i, q.red0), b = angle(i, q.red1);
        arc_band(c, g.cx(), g.cy(), g.L(328), g.L(354), fminf(a, b), fmaxf(a, b), kRed, false);
      }
      for (int k = 0; k <= 8; k++) {
        const bool big = k % 4 == 0;
        tick(c, g.cx(), g.cy(), angle(i, (float)k / 8.0f), g.L(big ? 306 : 328), g.L(354), g.L(big ? 11 : 5), kWhite);
      }
      const char *const n[3] = {q.low, q.half, q.high};
      for (int k = 0; k < 3; k++) figure(c, g, &elc_bs_34, n[k], 266, angle(i, (float)k / 2.0f), 24);
    }
  }
  void build(lv_obj_t *root, const Geo &g) override {
    for (int i = 0; i < 4; i++) {
      const float m = quarter(i).mid;
      name_[i] = label(root, &elc_bs_34, lDim, g.X(polar_x(400, 160, m)), g.Y(polar_y(400, 160, m)), g.L(130), Align::Center);
      set_text(name_[i], quarter(i).name);
      needle_[i] = add<Needle>(root);
      paint_needle(needle_[i], g, 324, 16, 9);
      needle_[i]->style = NeedleStyle::Pointer;
      needle_[i]->r_start = g.L(228);
      needle_[i]->psi = angle(i, 0);
    }
    cap_ = add<Cap>(root);
    cap_->place(g, 400, 400, 98);
    say_[0] = lbl(root, g, &elc_bs_34, kWhite, 400, 392, 170);
    say_[1] = lbl(root, g, &elc_bs_34, kWhite, 400, 430, 170);
  }
  void update(const GaugeData &d, float dt) override {
    const bool f = d.fresh;
    const bool low_fuel = f && d.fuel_pct < 12, hot = f && d.coolant_f > 230;
    const bool low_oil = f && d.rpm > 400 && d.oil_psi < 8, gen = f && d.charging == 0;
    const bool bad[4] = {low_fuel, hot, low_oil, gen};
    const float u[4] = {
        s_[0].step(f ? d.fuel_pct / 100.0f : 0, dt, 2.0f),
        s_[1].step(f ? (d.coolant_f - 100.0f) / 160.0f : 0, dt, 2.0f),
        s_[2].step(f ? d.oil_psi / 60.0f : 0, dt, 4.0f),
        s_[3].step(f ? (d.amp + 60.0f) / 120.0f : 0.5f, dt, 4.0f),
    };
    for (int i = 0; i < 4; i++) {
      needle_[i]->set(angle(i, u[i]));
      set_color(name_[i], bad[i] ? kRed : lDim);
    }
    cap_->light(low_oil || hot || gen || low_fuel);
    set_text(say_[0], low_oil ? "LOW" : hot ? "TOO" : gen ? "NO" : low_fuel ? "LOW" : "");
    set_text(say_[1], low_oil ? "OIL" : hot ? "HOT" : gen ? "CHARGE" : low_fuel ? "FUEL" : "");
  }

 private:
  Needle *needle_[4] = {};
  Cap *cap_ = nullptr;
  lv_obj_t *name_[4] = {}, *say_[2] = {};
  Smooth s_[4];
};

// ---------------------------------------------------------------- clock

class SeventiesClock : public SeventiesFace {
 public:
  bool uses_sensors() const override { return false; }
  void paint(Canvas888 &c, const Geo &g) override {
    housing(c, g);
    for (int i = 0; i < 60; i++) {
      const bool big = i % 5 == 0;
      tick(c, g.cx(), g.cy(), 6.0f * (float)i, g.L(big ? (i % 15 ? 290 : 306) : 330), g.L(354), g.L(big ? 13 : 5), kWhite);
    }
    figure(c, g, &elc_bs_76d, "12", 254, 0, 53);
    figure(c, g, &elc_bs_76d, "3", 258, 90, 53);
    figure(c, g, &elc_bs_76d, "6", 254, 180, 53);
    figure(c, g, &elc_bs_76d, "9", 258, 270, 53);
  }
  void build(lv_obj_t *root, const Geo &g) override {
    half_ = lbl(root, g, &elc_bs_34, lDim, 400, 276, 120);
    date_ = lbl(root, g, &elc_bs_34, lDim, 400, 548, 330);
    hour_ = hand(root, g, 196, 24, 16);
    minute_ = hand(root, g, 300, 18, 10);
    second_ = add<Needle>(root);
    paint_needle(second_, g, 336, 6, 6);
    second_->style = NeedleStyle::Line;
    second_->tail = g.L(70);
    add<Cap>(root)->place(g, 400, 400, 32);
  }
  void update(const GaugeData &d, float) override {
    const float m = (float)d.minute + d.second / 60.0f;
    hour_->set(30.0f * ((float)(d.hour % 12) + m / 60.0f));
    minute_->set(6.0f * m);
    second_->set(6.0f * d.second);
    set_text(half_, d.time_valid ? (d.hour < 12 ? "AM" : "PM") : "");
    char b[32];
    if (d.time_valid) date_caps(b, sizeof(b), d);
    else snprintf(b, sizeof(b), "%s", d.place_text && d.place_text[0] ? d.place_text : "No time yet");
    set_text(date_, b);
    set_color(date_, d.time_valid ? lDim : lOrange);
  }

 private:
  Needle *hand(lv_obj_t *root, const Geo &g, float len, float base, float tip) {
    Needle *n = add<Needle>(root);
    paint_needle(n, g, len, base, tip);
    n->color = lWhite;
    n->style = NeedleStyle::Hand;
    n->tail = g.L(40);
    return n;
  }
  Needle *hour_ = nullptr, *minute_ = nullptr, *second_ = nullptr;
  lv_obj_t *half_ = nullptr, *date_ = nullptr;
};

// ---------------------------------------------------------------- media

/** A car radio: the speaker's grille (the album art covers it) over a tuning scale. The orange pointer shows how far the
 *  track has played; on FM it stands at the station, else at the signal strength. */
class SeventiesMedia : public SeventiesFace {
 public:
  static constexpr float kX0 = 150, kX1 = 650, kY0 = 506, kY1 = 592;
  bool uses_sensors() const override { return false; }
  void paint(Canvas888 &c, const Geo &g) override {
    housing(c, g);
    for (int j = -6; j <= 6; j++) {  // holes in a hexagonal pattern
      for (int i = -8; i <= 8; i++) {
        const float x = ((float)i + (j & 1 ? 0.5f : 0.0f)) * 21.0f, y = (float)j * 18.2f;
        if (x * x + y * y > 124.0f * 124.0f) continue;
        disc(c, g.X(400 + x), g.Y(224 + y + 1.2f), g.L(6.4f), hex(0x2b2d2d));
        disc(c, g.X(400 + x), g.Y(224 + y), g.L(6.2f), hex(0x020202));
      }
    }
    round_rect(c, g.X(kX0 - 22), g.Y(kY0 - 6), g.L(kX1 - kX0 + 44), g.L(kY1 - kY0 + 12), g.L(12), hex(0x6d7070));
    round_rect(c, g.X(kX0 - 19), g.Y(kY0 - 3), g.L(kX1 - kX0 + 38), g.L(kY1 - kY0 + 6), g.L(10), kWell);
    for (int i = 0; i <= 50; i++) {
      const float x = kX0 + (kX1 - kX0) * (float)i / 50.0f, h = i % 10 == 0 ? 30 : i % 5 == 0 ? 22 : 13;
      const float w = i % 10 == 0 ? 5 : 3;
      round_rect(c, g.X(x - w * 0.5f), g.Y(kY0 + 4), g.L(w), g.L(h), 0, kWhite);
    }
  }
  void build(lv_obj_t *root, const Geo &g) override {
    g_ = g;
    title_ = lbl(root, g, &elc_bs_54, lWhite, 400, 418, 610);
    artist_ = lbl(root, g, &elc_bs_34, lDim, 400, 472, 640);
    for (int i = 0; i < 6; i++) mark_[i] = lbl(root, g, &elc_bs_26, lDim, kX0 + 100.0f * (float)i, 578, 76);
    hand_ = rect(root, g.X(kX0 - 3), g.Y(kY0), g.L(7), g.L(kY1 - kY0), lOrange);
    time_ = lbl(root, g, &elc_bs_34, lDim, 400, 648, 440);
    art_.build(root, g.X(400), g.Y(224), g.L(256), g.L(6), hex(0x6d7070), g.L(2));
  }
  void update(const GaugeData &d, float) override {
    art_.update(d.media_connected ? d.art_px : nullptr, d.art_w, d.art_h, d.art_stride, d.art_id);
    set_text(title_, media_title(d));
    set_text(artist_, media_artist(d));
    const bool track = d.media_connected && d.media_duration > 0;
    const float mhz = d.media_radio && d.media_title && strstr(d.media_title, "FM") ? (float)atof(d.media_title) : 0;
    const bool fm = mhz >= 87 && mhz <= 108.5f;
    static const char *const kFm[6] = {"88", "92", "96", "100", "104", "108"};
    for (int i = 0; i < 6; i++) set_text(mark_[i], fm ? kFm[i] : "");
    const float at = fm ? (mhz - 88.0f) / 20.0f : track ? d.media_elapsed / d.media_duration : radio_signal(d);
    const lv_coord_t x = (lv_coord_t)lroundf(g_.X(kX0 - 3 + (kX1 - kX0) * clampf(at, 0, 1)));
    show(hand_, d.media_connected);
    if (lv_obj_get_style_x(hand_, 0) != x) lv_obj_set_x(hand_, x);
    char b[96] = "", e[12], u[12];
    if (track) {
      fmt_mmss(e, sizeof(e), d.media_elapsed);
      fmt_mmss(u, sizeof(u), d.media_duration);
      snprintf(b, sizeof(b), "%s / %s", e, u);
    } else if (d.media_connected && d.media_detail) {
      snprintf(b, sizeof(b), "%s", d.media_detail);
    }
    set_text(time_, b);
  }

 private:
  Geo g_;
  ArtDisc art_;
  lv_obj_t *title_ = nullptr, *artist_ = nullptr, *time_ = nullptr, *hand_ = nullptr, *mark_[6] = {};
};

// ---------------------------------------------------------------- fuel economy

class SeventiesEcon : public SeventiesFace {
 public:
  static float angle(float mpg) { return -130.0f + 260.0f * clampf(mpg, 0, 40) / 40.0f; }
  void paint(Canvas888 &c, const Geo &g) override {
    housing(c, g);
    for (int v = 0; v <= 40; v++) {
      const bool big = v % 10 == 0, mid = v % 5 == 0;
      tick(c, g.cx(), g.cy(), angle((float)v), g.L(big ? 298 : mid ? 316 : 332), g.L(354), g.L(big ? 13 : mid ? 8 : 5), kWhite);
    }
    for (int v = 0; v <= 40; v += 10) {
      char b[8];
      snprintf(b, sizeof(b), "%d", v);
      figure(c, g, &elc_bs_76d, b, v == 0 || v == 40 ? 246 : 238, angle((float)v), 53);
    }
    txt(c, g, &elc_bs_26, "AVERAGE MPG", 400, 296, pDim);
    static const char *const kNames[3] = {"NOW", "MILES", "GAL"};
    for (int i = 0; i < 3; i++) txt(c, g, &elc_bs_26, kNames[i], 292.0f + 108.0f * (float)i, 668, pDim);
  }
  void build(lv_obj_t *root, const Geo &g) override {
    avg_ = add<Drums>(root);
    dress(*avg_, g);
    avg_->place(g, 400, 498, 40, 52);
    avg_->last_white = true;
    for (int i = 0; i < 3; i++) val_[i] = lbl(root, g, &elc_bs_44, lWhite, 292.0f + 108.0f * (float)i, 631, 106);
    needle_ = add<Needle>(root);
    paint_needle(needle_, g, 324, 18, 9);
    needle_->psi = angle(0);
    add<Cap>(root)->place(g, 400, 400, 70);
  }
  void update(const GaugeData &d, float dt) override {
    const bool ok = d.fresh && d.econ_valid;
    needle_->set(angle(avg_s_.step(ok ? d.mpg_avg : 0, dt, 3.0f)));
    char b[16];
    if (ok) snprintf(b, sizeof(b), "%03d", LV_CLAMP(0, (int)(d.mpg_avg * 10.0f + 0.5f), 999));  // the white wheel is tenths
    else snprintf(b, sizeof(b), "---");
    avg_->set(b);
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
  Needle *needle_ = nullptr;
  Drums *avg_ = nullptr;
  lv_obj_t *val_[3] = {};
  Smooth avg_s_;
};

}  // namespace

Face *make_seventies(GaugeFace f, bool night) {
  light_up(night);
  switch (f) {
    case GaugeFace::Speedo:
      return new SeventiesSpeedo();
    case GaugeFace::Tach:
      return new SeventiesTach();
    case GaugeFace::Clock:
      return new SeventiesClock();
    case GaugeFace::Econ:
      return new SeventiesEcon();
    case GaugeFace::Media:
      return new SeventiesMedia();
    case GaugeFace::Right:
    default:
      return new SeventiesRight();
  }
}

}  // namespace gauge
