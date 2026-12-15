// 80s theme: an eighties digital dash. Slanted seven-segment numerals over their unlit ghosts, bar graphs, vacuum
// fluorescent blue-green with amber and red zones.
// The painter runs per pixel: always build it optimised, even in -Os firmware builds.
#pragma GCC optimize("O3", "fast-math")

#include <stdio.h>
#include <string.h>

#include <initializer_list>

#include "face.h"

namespace gauge {

namespace {

const Rgb kBg = hex(0x04090a);
const Rgb kOn = hex(0x63f2dc), kGhost = hex(0x0c2422);
const Rgb kAmber = hex(0xffb638), kAmberOff = hex(0x2a1e0a);
const Rgb kRed = hex(0xff4b3a), kRedOff = hex(0x3a1210);
const Rgb kLabel = hex(0x8fc9c0), kFaint = hex(0x6fa39b);
const char *const kDash = "\xE2\x80\x94";

void bg(Canvas888 &c) {
  fill(c, Box{0, 0, (float)c.w, (float)c.h}, [&](float, float, Rgb &o) {
    o = kBg;
    return 1.0f;
  });
}

/** Text on the dial with its baseline at y (design units). */
void txt(Canvas888 &c, const Geo &g, const lv_font_t *f, const char *s, float x, float y, Rgb col) {
  text(c, f, s, g.X(x), on_base(f, g.Y(y)), Align::Center, col);
}
lv_obj_t *lbl(lv_obj_t *root, const Geo &g, const lv_font_t *f, Rgb col, float x, float y, float w) {
  return label(root, f, col, g.X(x), on_base(f, g.Y(y)), g.L(w), Align::Center);
}

// ---------------------------------------------------------------- seven-segment numerals

/** Lit segments, bit 0 = a (top) clockwise to f, bit 6 = g (middle). */
uint8_t segments(char ch) {
  static const uint8_t kDigits[10] = {0x3F, 0x06, 0x5B, 0x4F, 0x66, 0x6D, 0x7D, 0x07, 0x7F, 0x6F};
  if (ch >= '0' && ch <= '9') return kDigits[ch - '0'];
  return ch == '-' ? 0x40 : 0;
}

/** A row of right-aligned numerals. All sizes in pixels; the ghosts are painted on the dial by ghosts(). */
class Digits : public Shape {
 public:
  static constexpr int kMax = 8;
  static constexpr float kSlant = 0.12f;
  float x = 0, y = 0, w = 10, h = 20, t = 3, gap = 4;  // first cell's left edge, cell size, stroke, space between cells
  int n = 1;
  Rgb color = kOn;

  /** n cells centred on cx, top at y (design units). */
  void place(const Geo &g, float cx, float y_, int n_, float w_, float h_, float t_, float gap_) {
    n = n_;
    w = g.L(w_);
    h = g.L(h_);
    t = g.L(t_);
    gap = g.L(gap_);
    x = g.X(cx) - ((float)n * w + (float)(n - 1) * gap) * 0.5f - h * kSlant * 0.5f;
    y = g.Y(y_);
  }
  /** Digits, '-', spaces and at most one '.' (a point after the digit before it). */
  void set(const char *s) {
    char cell[kMax];
    int point = -1, k = n;
    memset(cell, ' ', sizeof(cell));
    for (int i = (int)strlen(s) - 1; i >= 0 && k >= 0; i--) {
      if (s[i] == '.') point = k - 1;
      else if (k > 0) cell[--k] = s[i];
    }
    for (int i = 0; i < n; i++) {
      if (cell[i] != cell_[i] || (point == i) != (point_ == i)) invalidate(cell_box(i));
    }
    memcpy(cell_, cell, sizeof(cell_));
    point_ = point;
  }
  void set_color(Rgb c) {
    if (c.r == color.r && c.g == color.g && c.b == color.b) return;
    color = c;
    invalidate(box_union(cell_box(0), cell_box(n - 1)));
  }
  void ghosts(Canvas888 &c) const {
    for (int i = 0; i < n; i++) paint(c, i, 0x7F, kGhost);
  }
  void draw(LvSurface &s) override {
    for (int i = 0; i < n; i++) {
      const Box b = cell_box(i);
      if (b.x1 < (float)s.clip_x0 || b.y1 < (float)s.clip_y0 || b.x0 > (float)s.clip_x1 || b.y0 > (float)s.clip_y1) continue;
      paint(s, i, segments(cell_[i]), color);
      if (i == point_) {
        const float q = t, px = x + (float)(i + 1) * (w + gap) - gap * 0.5f - q * 0.5f + q * 0.5f * kSlant;
        round_rect(s, px, y + h - q, q, q, 0.0f, color);
      }
    }
  }

 private:
  Box cell_box(int i) const {
    const float x0 = x + (float)i * (w + gap);
    return Box{x0 - 1, y - 1, x0 + w + gap + h * kSlant + 1, y + h + 1};
  }
  template <class S>
  void paint(S &s, int i, uint8_t bits, Rgb c) const {
    const float x0 = x + (float)i * (w + gap), g = t * 0.12f, half = (h - t) * 0.5f;
    for (int k = 0; k < 7; k++) {
      if (!(bits >> k & 1)) continue;
      const bool flat = k == 0 || k == 3 || k == 6;
      // Middle of the segment in the upright cell, and half its length to the pointed ends.
      const float mx = flat ? x0 + w * 0.5f : ((k == 1 || k == 2) ? x0 + w - t * 0.5f : x0 + t * 0.5f);
      const float my = y + t * 0.5f + (k == 0 ? 0 : k == 6 ? half : k == 3 ? 2 * half : (k == 1 || k == 5) ? half * 0.5f : half * 1.5f);
      const float hl = (flat ? w * 0.5f : half * 0.5f) - g, hw = t * 0.5f;
      const float bx = flat ? hl : hw, by = flat ? hw : hl;
      const float lean0 = (y + h - (my + by)) * kSlant, lean1 = (y + h - (my - by)) * kSlant;
      fill(s, Box{mx - bx + lean0 - 1, my - by - 1, mx + bx + lean1 + 1, my + by + 1}, [&](float px, float py, Rgb &o) {
        const float dx = fabsf(px - (y + h - py) * kSlant - mx), dy = fabsf(py - my);
        const float along = flat ? dx : dy, across = flat ? dy : dx;
        o = c;
        return cover(fmaxf(across - hw, (along + across - hl) * 0.7071f));
      });
    }
  }
  char cell_[kMax] = {' ', ' ', ' ', ' ', ' ', ' ', ' ', ' '};
  int point_ = -1;
};

/** The two dots of a clock between numerals of height h. */
void colon(Canvas888 &c, const Geo &g, float x, float y, float h, float q, Rgb col) {
  for (float k : {0.3f, 0.7f}) {
    round_rect(c, g.X(x + h * (1.0f - k) * Digits::kSlant - h * 0.06f - q * 0.5f), g.Y(y + h * k - q * 0.5f), g.L(q), g.L(q), 0.0f, col);
  }
}

/** A small lettered window that lights up: ghost on the dial, lit plate and dark letters on top. */
class Chip {
 public:
  static void paint(Canvas888 &c, const Geo &g, float cx, float y, float w, float h) {
    round_rect(c, g.X(cx - w * 0.5f), g.Y(y), g.L(w), g.L(h), g.L(4), kGhost);
  }
  void build(lv_obj_t *root, const Geo &g, const lv_font_t *f, const char *s, float cx, float y, float w, float h) {
    plate_ = rect(root, g.X(cx - w * 0.5f), g.Y(y), g.L(w), g.L(h), kOn, g.L(4));
    text_ = label(root, f, kFaint, g.X(cx), g.Y(y + h * 0.5f), g.L(w), Align::Center);
    lv_label_set_text(text_, s);
    show(plate_, false);
  }
  void set(bool on, Rgb c = kOn) {
    set_bg(plate_, on ? c : kGhost);
    show(plate_, on || own_ghost);
    set_color(text_, on ? kBg : kFaint);
  }
  void hide(bool hidden) {
    if (hidden) show(plate_, false);
    show(text_, !hidden);
  }
  bool own_ghost = false;  // no window on the dial (the chip can be hidden)

 private:
  lv_obj_t *plate_ = nullptr, *text_ = nullptr;
};

// ---------------------------------------------------------------- speedometer

class EightiesSpeedo : public Face {
 public:
  static constexpr int kN = 48;
  static float length(float u) { return 26.0f + 64.0f * powf(u, 1.2f); }
  static bool fast(int i) { return ((float)i + 0.5f) / kN * 120.0f >= 75.0f; }
  static void lay(const Geo &g, Blocks &b) {
    for (int i = 0; i < kN; i++) {
      const float a = -120.0f + 5.0f * ((float)i + 0.5f);
      b.add_arc(g.cx(), g.cy(), g.L(378.0f - length((float)i / (kN - 1))), g.L(378), a - 1.7f, a + 1.7f, fast(i) ? kAmber : kOn);
    }
  }
  static void lay(const Geo &g, Digits &speed, Digits &odo) {
    speed.place(g, 400, 304, 3, 104, 200, 26, 24);
    odo.place(g, 400, 640, 7, 27, 48, 6.5f, 11);
  }
  void paint(Canvas888 &c, const Geo &g) override {
    bg(c);
    Blocks b;
    lay(g, b);
    Blocks::ghosts(c, b, [](int i) { return fast(i) ? kAmberOff : kGhost; });
    Digits s, o;
    lay(g, s, o);
    s.ghosts(c);
    for (int i = 0; i <= 6; i++) {
      char n[8];
      snprintf(n, sizeof(n), "%d", i * 20);
      const float r = 378.0f - length((float)i / 6.0f) - 34.0f, a = -120.0f + 40.0f * (float)i;
      text(c, &elc_mi_20, n, polar_x(g.cx(), g.L(r), a), polar_y(g.cy(), g.L(r), a), Align::Center, kLabel);
    }
    txt(c, g, &elc_mi_30, "MPH", 400, 562, kOn);
  }
  void build(lv_obj_t *root, const Geo &g) override {
    bars_ = add<Blocks>(root);
    lay(g, *bars_);
    speed_ = add<Digits>(root);
    odo_ = add<Digits>(root);
    lay(g, *speed_, *odo_);
    odo_->color = kLabel;
    cap_ = lbl(root, g, &elc_mi_20, kLabel, 400, 724, 300);
    note_ = lbl(root, g, &elc_mi_24, kAmber, 400, 674, 400);
    head_ = lbl(root, g, &elc_mi_30, kLabel, 400, 246, 120);
  }
  void update(const GaugeData &d, float dt) override {
    const float v = mph_.step(d.fresh ? d.mph : 0, dt, 8.0f);
    bars_->set(first_bits((int)(v / 120.0f * kN + 0.5f)));
    char b[16];
    snprintf(b, sizeof(b), "%d", d.fresh ? LV_CLAMP(0, (int)(d.mph + 0.5f), 999) : 0);
    speed_->set(b);
    const bool note = d.banner && d.banner[0];
    set_text(note_, note ? d.banner : "");
    b[0] = 0;
    if (!note) snprintf(b, sizeof(b), d.odo_valid ? "%.1f" : "------", (double)d.odo_mi);
    odo_->set(b);
    set_text(cap_, note ? "MESSAGE" : "ODOMETER");
    set_text(head_, d.heading_valid ? cardinal(d.heading_deg) : "");
  }

 private:
  Blocks *bars_ = nullptr;
  Digits *speed_ = nullptr, *odo_ = nullptr;
  lv_obj_t *cap_ = nullptr, *note_ = nullptr, *head_ = nullptr;
  Smooth mph_;
};

// ---------------------------------------------------------------- tachometer

class EightiesTach : public Face {
 public:
  static constexpr int kN = 30;
  static int zone(int i) { return i < 20 ? 0 : (i < 25 ? 1 : 2); }  // 200 rpm a bar: amber over 4000, red over 5000
  static void lay(const Geo &g, Blocks &b) {
    static const Rgb kC[3] = {kOn, kAmber, kRed};
    for (int i = 0; i < kN; i++) {
      const float x = 112.0f + 19.4f * (float)i;
      const float curve = 330.0f - 170.0f * powf(sinf((float)i / (kN - 1) * kPi * 0.5f), 1.6f);
      const float off = fmaxf(fabsf(x - 400.0f), fabsf(x + 13.0f - 400.0f));  // keep the top inside the round glass
      const float top = fmaxf(curve, 400.0f - sqrtf(378.0f * 378.0f - off * off));
      b.add_rect(g.X(x), g.Y(top), g.L(13), g.L(370.0f - top), kC[zone(i)]);
    }
  }
  static float chip_x(int i) { return 400.0f + ((float)i - 3.5f) * 60.0f; }
  void paint(Canvas888 &c, const Geo &g) override {
    static const Rgb kOff[3] = {kGhost, kAmberOff, kRedOff};
    bg(c);
    Blocks b;
    lay(g, b);
    Blocks::ghosts(c, b, [](int i) { return kOff[zone(i)]; });
    round_rect(c, g.X(112), g.Y(378), g.L(576), g.L(3), 0, kLabel);
    for (int i = 0; i <= 6; i++) {
      const char n[2] = {(char)('0' + i), 0};
      txt(c, g, &elc_mi_20, n, clampf(112.0f + 96.0f * (float)i, 120, 680), 410, i >= 5 ? kRed : kLabel);
    }
    Digits r;
    r.place(g, 400, 446, 4, 78, 134, 19, 19);
    r.ghosts(c);
    txt(c, g, &elc_mi_24, "RPM", 400, 620, kOn);
    for (int i = 0; i < 8; i++) Chip::paint(c, g, chip_x(i), 648, 54, 42);
    txt(c, g, &elc_mi_20, "HEADING", 400, 728, kLabel);
  }
  void build(lv_obj_t *root, const Geo &g) override {
    static const char *const kNames[8] = {"S", "SW", "W", "NW", "N", "NE", "E", "SE"};
    bars_ = add<Blocks>(root);
    lay(g, *bars_);
    rpm_ = add<Digits>(root);
    rpm_->place(g, 400, 446, 4, 78, 134, 19, 19);
    for (int i = 0; i < 8; i++) chip_[i].build(root, g, &elc_mi_16, kNames[i], chip_x(i), 648, 54, 42);
  }
  void update(const GaugeData &d, float dt) override {
    const float v = rpm_s_.step(d.fresh ? d.rpm : 0, dt, 10.0f);
    bars_->set(first_bits((int)(v / 200.0f + 0.25f)));
    char b[8];
    snprintf(b, sizeof(b), "%d", d.fresh ? LV_CLAMP(0, (int)d.rpm, 9999) : 0);
    rpm_->set(b);
    rpm_->set_color(v > 5000.0f ? kRed : kOn);
    const int at = d.heading_valid ? ((int)floorf(d.heading_deg / 45.0f + 0.5f) + 4) & 7 : -1;  // the row starts at S
    for (int i = 0; i < 8; i++) chip_[i].set(i == at);
  }

 private:
  Blocks *bars_ = nullptr;
  Digits *rpm_ = nullptr;
  Chip chip_[8];
  Smooth rpm_s_;
};

// ---------------------------------------------------------------- clock

class EightiesClock : public Face {
 public:
  bool uses_sensors() const override { return false; }
  static void lay(const Geo &g, Blocks &b) {
    for (int i = 0; i < 60; i++) {
      const float a = 6.0f * ((float)i + 0.5f);
      b.add_arc(g.cx(), g.cy(), g.L(350), g.L(378), a - 1.9f, a + 1.9f, kOn);
    }
  }
  static void lay(const Geo &g, Digits &h, Digits &m, Digits &s) {
    h.place(g, 266, 304, 2, 100, 190, 25, 24);
    m.place(g, 562, 304, 2, 100, 190, 25, 24);
    s.place(g, 510, 544, 2, 40, 62, 9, 13);
  }
  void paint(Canvas888 &c, const Geo &g) override {
    bg(c);
    Blocks b;
    lay(g, b);
    Blocks::ghosts(c, b, [](int) { return kGhost; });
    Digits h, m, s;
    lay(g, h, m, s);
    h.ghosts(c);
    m.ghosts(c);
    s.ghosts(c);
    colon(c, g, 414, 304, 190, 26, kOn);
    Chip::paint(c, g, 262, 548, 92, 50);
    Chip::paint(c, g, 370, 548, 92, 50);
    txt(c, g, &elc_mi_20, "SEC", 510, 640, kLabel);
  }
  void build(lv_obj_t *root, const Geo &g) override {
    sec_ = add<Blocks>(root);
    lay(g, *sec_);
    h_ = add<Digits>(root);
    m_ = add<Digits>(root);
    s_ = add<Digits>(root);
    lay(g, *h_, *m_, *s_);
    am_.build(root, g, &elc_mi_24, "AM", 262, 548, 92, 50);
    pm_.build(root, g, &elc_mi_24, "PM", 370, 548, 92, 50);
    date_ = lbl(root, g, &elc_mi_30, kLabel, 400, 236, 460);
    place_ = lbl(root, g, &elc_mi_20, kFaint, 400, 696, 340);
  }
  void update(const GaugeData &d, float) override {
    char b[32];
    sec_->set(first_bits((int)d.second + 1));
    snprintf(b, sizeof(b), "%d", hour12(d.hour));
    h_->set(b);
    snprintf(b, sizeof(b), "%02d", d.minute);
    m_->set(b);
    snprintf(b, sizeof(b), "%02d", (int)d.second);
    s_->set(b);
    am_.set(d.hour < 12);
    pm_.set(d.hour >= 12);
    date_caps(b, sizeof(b), d);
    set_text(date_, d.time_valid ? b : "NO TIME SOURCE");
    set_color(date_, d.time_valid ? kLabel : kRed);
    set_text(place_, d.place_text ? d.place_text : "");
  }

 private:
  Blocks *sec_ = nullptr;
  Digits *h_ = nullptr, *m_ = nullptr, *s_ = nullptr;
  Chip am_, pm_;
  lv_obj_t *date_ = nullptr, *place_ = nullptr;
};

// ---------------------------------------------------------------- fuel economy

class EightiesEcon : public Face {
 public:
  static constexpr int kN = 40, kNow = 20;
  static void lay(const Geo &g, Blocks &avg, Blocks &now) {
    for (int i = 0; i < kN; i++) {
      const float a = -100.0f + 5.0f * ((float)i + 0.5f);
      avg.add_arc(g.cx(), g.cy(), g.L(312), g.L(378), a - 1.65f, a + 1.65f, kOn);
    }
    for (int i = 0; i < kNow; i++) now.add_rect(g.X(181.0f + 22.0f * (float)i), g.Y(472), g.L(17), g.L(30), kAmber);
  }
  static void lay(const Geo &g, Digits &avg, Digits &range, Digits &gal) {
    avg.place(g, 400, 246, 3, 88, 150, 21, 26);
    range.place(g, 290, 574, 3, 38, 66, 9, 13);
    gal.place(g, 510, 574, 3, 38, 66, 9, 15);
  }
  void paint(Canvas888 &c, const Geo &g) override {
    bg(c);
    Blocks a, n;
    lay(g, a, n);
    Blocks::ghosts(c, a, [](int) { return kGhost; });
    Blocks::ghosts(c, n, [](int) { return kAmberOff; });
    Digits avg, range, gal;
    lay(g, avg, range, gal);
    avg.ghosts(c);
    range.ghosts(c);
    gal.ghosts(c);
    for (int i = 0; i < 5; i++) {
      char b[4];
      snprintf(b, sizeof(b), "%d", i * 10);
      const float p = -100.0f + 50.0f * (float)i;
      text(c, &elc_mi_20, b, polar_x(g.cx(), g.L(276), p), polar_y(g.cy(), g.L(276), p), Align::Center, kLabel);
    }
    txt(c, g, &elc_mi_24, "AVERAGE MPG", 400, 436, kOn);
    txt(c, g, &elc_mi_20, "MILES LEFT", 290, 676, kLabel);
    txt(c, g, &elc_mi_20, "GALLONS", 510, 676, kLabel);
  }
  void build(lv_obj_t *root, const Geo &g) override {
    dial_ = add<Blocks>(root);
    now_ = add<Blocks>(root);
    lay(g, *dial_, *now_);
    avg_ = add<Digits>(root);
    range_ = add<Digits>(root);
    gal_ = add<Digits>(root);
    lay(g, *avg_, *range_, *gal_);
    inst_ = lbl(root, g, &elc_mi_20, kAmber, 400, 538, 300);
  }
  void update(const GaugeData &d, float dt) override {
    const bool ok = d.fresh && d.econ_valid;
    dial_->set(first_bits((int)(clampf(avg_s_.step(ok ? d.mpg_avg : 0, dt, 3.0f) / 40.0f, 0, 1) * kN + 0.5f)));
    now_->set(first_bits((int)(clampf(inst_s_.step(ok ? d.mpg_inst : 0, dt, 5.0f) / 40.0f, 0, 1) * kNow + 0.5f)));
    char b[24] = "---";
    if (ok) snprintf(b, sizeof(b), "%.1f", (double)clampf(d.mpg_avg, 0, 99.9f));
    avg_->set(b);
    strcpy(b, "---");
    if (ok) snprintf(b, sizeof(b), "%d", LV_CLAMP(0, (int)(d.dte_mi + 0.5f), 999));
    range_->set(b);
    strcpy(b, "---");
    if (d.fresh) snprintf(b, sizeof(b), "%.1f", (double)clampf(d.fuel_pct / 100.0f * d.tank_gal, 0, 99.9f));
    gal_->set(b);
    if (ok) snprintf(b, sizeof(b), "INSTANT %d", LV_CLAMP(0, (int)(d.mpg_inst + 0.5f), 99));
    else snprintf(b, sizeof(b), "INSTANT %s", kDash);
    set_text(inst_, b);
  }

 private:
  Blocks *dial_ = nullptr, *now_ = nullptr;
  Digits *avg_ = nullptr, *range_ = nullptr, *gal_ = nullptr;
  lv_obj_t *inst_ = nullptr;
  Smooth avg_s_, inst_s_;
};

// ---------------------------------------------------------------- media

class EightiesMedia : public Face {
 public:
  bool uses_sensors() const override { return false; }
  static constexpr int kN = 40;
  static void lay(const Geo &g, Blocks &b) {
    for (int i = 0; i < kN; i++) b.add_rect(g.X(102.0f + 15.0f * (float)i), g.Y(398), g.L(10), g.L(70), kOn);
  }
  /** Elapsed and length, each minutes and seconds. */
  static void lay(const Geo &g, Digits *t) {
    t[0].place(g, 194, 520, 2, 48, 96, 12, 15);
    t[1].place(g, 334, 520, 2, 48, 96, 12, 15);
    t[2].place(g, 478, 552, 2, 34, 64, 8, 11);
    t[3].place(g, 578, 552, 2, 34, 64, 8, 11);
  }
  void paint(Canvas888 &c, const Geo &g) override {
    bg(c);
    Blocks b;
    lay(g, b);
    Blocks::ghosts(c, b, [](int) { return kGhost; });
    round_rect(c, g.X(102), g.Y(478), g.L(595), g.L(3), 0, kLabel);
    Digits t[4];
    lay(g, t);
    for (const Digits &d : t) d.ghosts(c);
  }
  void build(lv_obj_t *root, const Geo &g) override {
    g_ = g;
    blocks_ = add<Blocks>(root);
    lay(g, *blocks_);
    Digits tmp[4];
    lay(g, tmp);
    for (int i = 0; i < 4; i++) {
      t_[i] = add<Digits>(root);
      lv_obj_t *const o = t_[i]->obj;
      *t_[i] = tmp[i];
      t_[i]->obj = o;
      if (i > 1) t_[i]->color = kLabel;
    }
    for (int i = 0; i < 4; i++) {  // the colons go out with the time
      const bool big = i < 2;
      const float h = big ? 96 : 64, q = big ? 12 : 8, k = i & 1 ? 0.7f : 0.3f;
      dots_[i] = rect(root, g.X((big ? 264.0f : 528.0f) + h * (0.5f - k) * Digits::kSlant - q * 0.5f),
                      g.Y((big ? 520.0f : 552.0f) + h * k - q * 0.5f), g.L(q), g.L(q), big ? kOn : kLabel);
    }
    static const char *const kSrc[2] = {"BLUETOOTH", "RADIO"};
    for (Chip &s : src_) s.own_ghost = true;
    for (int i = 0; i < 2; i++) src_[i].build(root, g, &elc_mi_24, kSrc[i], i ? 512 : 298, 112, i ? 160 : 240, 48);
    art_.build(root, g.X(400), g.Y(166), g.L(200), g.L(4), kLabel, g.L(2));
    title_ = lbl(root, g, &elc_mi_48, kOn, 400, 272, 590);
    artist_ = lbl(root, g, &elc_mi_30, kLabel, 400, 344, 600);
    under_ = lbl(root, g, &elc_mi_20, kLabel, 400, 664, 480);
  }
  void update(const GaugeData &d, float) override {
    if (art_.update(d.media_connected ? d.art_px : nullptr, d.art_w, d.art_h, d.art_stride, d.art_id)) {
      const bool a = art_.visible();
      move_label(title_, on_base(&elc_mi_48, g_.Y(a ? 320 : 272)));
      move_label(artist_, on_base(&elc_mi_30, g_.Y(a ? 367 : 344)));
      for (Chip &s : src_) s.hide(a);
    }
    if (!art_.visible()) {
      src_[0].set(d.media_connected && !d.media_radio);
      src_[1].set(d.media_connected && d.media_radio);
    }
    set_text(title_, media_title(d));
    set_text(artist_, media_artist(d));
    const bool t = d.media_connected && d.media_duration > 0;
    blocks_->set(first_bits((int)(clampf(t ? d.media_elapsed / d.media_duration : radio_signal(d), 0, 1) * kN + 0.5f)));
    char b[8];
    for (int i = 0; i < 4; i++) {
      const int s = (int)fmaxf(0, i < 2 ? d.media_elapsed : d.media_duration);
      b[0] = 0;
      if (t) snprintf(b, sizeof(b), i & 1 ? "%02d" : "%d", i & 1 ? s % 60 : LV_MIN(s / 60, 99));
      t_[i]->set(b);
      show(dots_[i], t);
    }
    set_text(under_, t ? "ELAPSED  /  LENGTH" : (d.media_connected && d.media_detail ? d.media_detail : ""));
  }

 private:
  Geo g_;
  Blocks *blocks_ = nullptr;
  Digits *t_[4] = {};
  lv_obj_t *dots_[4] = {};
  Chip src_[2];
  ArtDisc art_;
  lv_obj_t *title_ = nullptr, *artist_ = nullptr, *under_ = nullptr;
};

// ---------------------------------------------------------------- right display

class EightiesRight : public Face {
 public:
  static constexpr int kRows = 14;
  static float col_x(int i) { return 175.0f + 150.0f * (float)i; }
  /** Danger blocks: low fuel, hot, low oil, discharging. */
  static bool danger(int col, int row) { return col == 1 ? row >= 11 : row < (col == 3 ? 3 : 2); }
  static void lay(const Geo &g, Blocks &b) {
    for (int i = 0; i < 4; i++) {
      for (int j = 0; j < kRows; j++) {
        b.add_rect(g.X(col_x(i) - 37.0f), g.Y(494.0f - 24.0f * (float)j), g.L(74), g.L(18), kOn);
      }
    }
  }
  static void lay(const Geo &g, Digits *v) {
    for (int i = 0; i < 4; i++) v[i].place(g, col_x(i), 536, 3, 30, 56, 7.5f, 11);
  }
  void paint(Canvas888 &c, const Geo &g) override {
    static const char *const kNames[4] = {"FUEL", "TEMP", "OIL", "AMP"};
    bg(c);
    Blocks b;
    lay(g, b);
    Blocks::ghosts(c, b, [](int i) { return danger(i / kRows, i % kRows) ? kRedOff : kGhost; });
    Digits v[4];
    lay(g, v);
    for (int i = 0; i < 4; i++) {
      v[i].ghosts(c);
      txt(c, g, &elc_mi_20, kNames[i], col_x(i), 626, kOn);
    }
    for (float s : {-1.0f, 1.0f}) round_rect(c, g.X(col_x(3) + 47.0f * s - 4.0f), g.Y(347), g.L(8), g.L(6), 0, kLabel);  // 0 A
    for (int i = 0; i < 3; i++) Chip::paint(c, g, 290.0f + 110.0f * (float)i, 86, 96, 46);
  }
  void build(lv_obj_t *root, const Geo &g) override {
    static const char *const kNames[3] = {"GEN", "OIL", "HOT"};
    bars_ = add<Blocks>(root);
    lay(g, *bars_);
    Digits tmp[4];
    lay(g, tmp);
    for (int i = 0; i < 4; i++) {
      v_[i] = add<Digits>(root);
      lv_obj_t *const o = v_[i]->obj;
      *v_[i] = tmp[i];
      v_[i]->obj = o;
    }
    for (int i = 0; i < 3; i++) lamp_[i].build(root, g, &elc_mi_20, kNames[i], 290.0f + 110.0f * (float)i, 86, 96, 46);
    say_ = lbl(root, g, &elc_mi_20, kLabel, 400, 696, 400);
  }
  void update(const GaugeData &d, float dt) override {
    const bool f = d.fresh;
    const bool low_fuel = f && d.fuel_pct < 12, hot = f && d.coolant_f > 230;
    const bool low_oil = f && d.rpm > 400 && d.oil_psi < 8, gen = f && d.charging == 0;
    const float u[4] = {
        s_[0].step(f ? d.fuel_pct / 100.0f : 0, dt, 2.0f),
        s_[1].step(f ? (d.coolant_f - 100.0f) / 160.0f : 0, dt, 2.0f),
        s_[2].step(f ? d.oil_psi / 60.0f : 0, dt, 4.0f),
        s_[3].step(f ? (d.amp + 100.0f) / 200.0f : 0.5f, dt, 4.0f),
    };
    const bool bad[4] = {low_fuel, hot, low_oil, gen};
    uint64_t lit = 0, alarm = 0;
    for (int i = 0; i < 4; i++) {
      for (int j = 0; j < kRows; j++) {
        const float m = ((float)j + 0.5f) / kRows;
        // Charge fills from the middle, up or down; the others from the bottom.
        const bool on = i == 3 ? (m > 0.5f ? m < u[i] + 0.02f : m > u[i] - 0.02f) : m < u[i];
        const uint64_t bit = 1ull << (i * kRows + j);
        if (on) lit |= bit;
        if (bad[i] || (i == 1 && danger(1, j))) alarm |= bit;
      }
    }
    bars_->set(lit, alarm);
    const int val[4] = {(int)d.fuel_pct, (int)d.coolant_f, (int)(d.oil_psi + 0.5f), (int)d.amp};
    for (int i = 0; i < 4; i++) {
      char b[16] = "--";
      if (f) snprintf(b, sizeof(b), "%d", LV_CLAMP(-99, val[i], 999));
      v_[i]->set(b);
      v_[i]->set_color(bad[i] ? kRed : kOn);
    }
    lamp_[0].set(gen, kRed);
    lamp_[1].set(low_oil, kRed);
    lamp_[2].set(hot, kRed);
    const bool any = low_oil || hot || gen || low_fuel;
    set_text(say_, !f ? "" : low_oil ? "LOW OIL PRESSURE" : hot ? "OVERHEATING" : gen ? "NOT CHARGING" : low_fuel ? "LOW FUEL"
                   : d.charging < 0 ? "KEY OFF" : "ALL SYSTEMS OK");
    set_color(say_, any ? kRed : kLabel);
  }

 private:
  Blocks *bars_ = nullptr;
  Digits *v_[4] = {};
  Chip lamp_[3];
  lv_obj_t *say_ = nullptr;
  Smooth s_[4];
};

}  // namespace

Face *make_eighties(GaugeFace f) {
  switch (f) {
    case GaugeFace::Speedo:
      return new EightiesSpeedo();
    case GaugeFace::Tach:
      return new EightiesTach();
    case GaugeFace::Clock:
      return new EightiesClock();
    case GaugeFace::Econ:
      return new EightiesEcon();
    case GaugeFace::Media:
      return new EightiesMedia();
    case GaugeFace::Right:
    default:
      return new EightiesRight();
  }
}

}  // namespace gauge
