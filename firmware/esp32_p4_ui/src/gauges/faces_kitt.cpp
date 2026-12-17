// KITT theme: a talking car's console. Black glass, three rows of lamps in green, amber and red, red figures, lit push
// buttons, the red scanner running to and fro and, on the media screen, the voice box.
// The painter runs per pixel: always build it optimised, even in -Os firmware builds.
#pragma GCC optimize("O3", "fast-math")

#include "face.h"
#include "leds.h"

namespace gauge {

namespace {

const Rgb kText = hex(0xf6eeec), kDim = hex(0xb09c98);
constexpr float kLean = kSegSlant;
constexpr float kRows[3][2] = {{352, 378}, {330, 346}, {314, 324}};

void txt(Canvas888 &c, const Geo &g, const lv_font_t *f, const char *s, float x, float y, Rgb col, Align a = Align::Center) {
  text(c, f, s, g.X(x), g.Y(y), a, col);
}
lv_obj_t *lbl(lv_obj_t *root, const Geo &g, const lv_font_t *f, Rgb col, float x, float y, float w, Align a = Align::Center) {
  return label(root, f, col, g.X(x), g.Y(y), g.L(w), a);
}
/** Leaning figures centred on cx. */
void lean(const Geo &g, Figures &f, float cx, float y, int n, float w, float h, float t, float gap, Led c) {
  f.slant = kLean;
  f.mid(g, cx, y, n, w, h, t, gap, c);
}
/** Place of one dot (k = 0.3 or 0.7) of a leaning clock. */
Box dot_at(float x, float y, float h, float q, float k) {
  const float x0 = x + h * (0.5f - k) * kLean - q * 0.5f, y0 = y + h * k - q * 0.5f;
  return Box{x0, y0, x0 + q, y0 + q};
}

/** The three arcs of lamps: they light together. */
template <class F>
void lay_tier(const Geo &g, Blocks &b, int row, int n, float a0, float sweep, F &&zone) {
  for (int i = 0; i < n; i++) {
    const float t = ((float)i + 0.5f) / (float)n, a = a0 + sweep * t, hw = sweep / (float)n * 0.33f;
    b.add_arc(g.cx(), g.cy(), g.L(kRows[row][0]), g.L(kRows[row][1]), a - hw, a + hw, zone(t).on);
  }
}
template <class F>
void paint_tiers(Canvas888 &c, const Geo &g, int n, float a0, float sweep, F &&zone) {
  for (int r = 0; r < 3; r++) {
    Blocks b;
    lay_tier(g, b, r, n, a0, sweep, zone);
    Blocks::ghosts(c, b, [&](int i) { return zone(((float)i + 0.5f) / (float)n).off; });
  }
}
void numeral(Canvas888 &c, const Geo &g, int n, float a) {
  char b[8];
  snprintf(b, sizeof(b), "%d", n);
  text(c, &elc_mi_20, b, polar_x(g.cx(), g.L(284), a), polar_y(g.cy(), g.L(284), a), Align::Center, kDim);
}
/** A straight row of lamps. */
template <class F>
void lay_bar(const Geo &g, Blocks &b, float x, float y, int n, float w, float h, float gap, F &&zone) {
  for (int i = 0; i < n; i++) b.add_rect(g.X(x + (float)i * (w + gap)), g.Y(y), g.L(w), g.L(h), zone(((float)i + 0.5f) / (float)n).on);
}

// ---------------------------------------------------------------- speedometer

class KittSpeedo : public Face {
 public:
  static constexpr int kN = 48;
  static Led zone(float t) { return t >= 85 / 120.0f ? kKittRed : (t >= 55 / 120.0f ? kKittAmber : kKittGreen); }
  static void lay(const Geo &g, Figures &speed, Figures &odo) {
    lean(g, speed, 400, 266, 3, 92, 172, 23, 22, kKittRed);
    lean(g, odo, 400, 592, 7, 26, 46, 6.5f, 11, kKittAmber);
  }
  void paint(Canvas888 &c, const Geo &g) override {
    black_glass(c, g.s);
    paint_tiers(c, g, kN, -120, 240, zone);
    for (int i = 0; i <= 6; i++) numeral(c, g, i * 20, -120.0f + 40.0f * (float)i);
    Scanner::housing(c, g, 400, 214, 300, 18);
    Figures s, o;
    lay(g, s, o);
    s.ghosts(c);
    txt(c, g, &elc_mi_24, "MPH", 400, 472, kKittRed.on);
  }
  void build(lv_obj_t *root, const Geo &g) override {
    for (int r = 0; r < 3; r++) lay_tier(g, *(tier_[r] = add<Blocks>(root)), r, kN, -120, 240, zone);
    Figures s, o;
    lay(g, s, o);
    (speed_ = add<Figures>(root))->like(s);
    (off_ = add<Figures>(root))->like(o);  // the unlit segments make room for a message too
    off_->led.on = o.led.off;
    off_->set("8888888");
    (odo_ = add<Figures>(root))->like(o);
    (scan_ = add<Scanner>(root))->place(g, 400, 214, 300, 18, 18);
    static const char *const kMode[3] = {"CITY", "CRUISE", "PURSUIT"};
    static const Rgb kC[3] = {kKittGreen.on, kKittAmber.on, kKittRed.on};
    for (int i = 0; i < 3; i++) (mode_[i] = add<Pad>(root))->place(g, 184.0f + 146.0f * (float)i, 508, 140, 46, kC[i], &elc_mi_16, kMode[i]);
    (head_ = add<Pad>(root))->place(g, 350, 688, 100, 46, kKittAmber.on, &elc_mi_24, "");
    cap_ = lbl(root, g, &elc_mi_16, kDim, 400, 666, 300);
    note_ = lbl(root, g, &elc_mi_24, kKittAmber.on, 400, 616, 480);
  }
  void update(const GaugeData &d, float dt) override {
    const float v = mph_.step(d.fresh ? d.mph : 0, dt, 8.0f);
    for (Blocks *t : tier_) t->set(first_bits((int)(v / 120.0f * kN + 0.5f)));
    char b[16];
    const int shown = d.fresh ? LV_CLAMP(0, (int)(d.mph + 0.5f), 999) : 0;
    snprintf(b, sizeof(b), "%d", shown);
    speed_->set(b);
    const int mode = !d.fresh ? -1 : (shown >= 75 ? 2 : (shown >= 45 ? 1 : 0));
    for (int i = 0; i < 3; i++) mode_[i]->set(i == mode);
    const bool note = d.banner && d.banner[0];
    set_text(note_, note ? d.banner : "");
    show(odo_->obj, !note);
    show(off_->obj, !note);
    b[0] = 0;
    if (!note) snprintf(b, sizeof(b), d.odo_valid ? "%.1f" : "------", (double)d.odo_mi);
    odo_->set(b);
    set_text(cap_, note ? "MESSAGE" : "ODOMETER");
    head_->say(d.heading_valid ? cardinal(d.heading_deg) : "--", kKittAmber.on);
    head_->set(d.heading_valid);
    scan_->run(dt);
  }

 private:
  Blocks *tier_[3] = {};
  Figures *speed_ = nullptr, *odo_ = nullptr, *off_ = nullptr;
  Scanner *scan_ = nullptr;
  Pad *mode_[3] = {}, *head_ = nullptr;
  lv_obj_t *cap_ = nullptr, *note_ = nullptr;
  Smooth mph_;
};

// ---------------------------------------------------------------- tachometer

/** Stacks of lamps that rise to the right; a stack lights as a whole. */
class Stacks : public Shape {
 public:
  static constexpr int kN = 30;
  Geo g;
  int lit = 0;
  static Led zone(int i) { return i >= 25 ? kKittRed : (i >= 20 ? kKittAmber : kKittGreen); }  // 200 rpm each
  static float x(int i) { return 112.0f + 19.4f * (float)i; }
  template <class S>
  static void one(S &s, const Geo &g, int i, bool on) {
    const int rows = LV_MIN((int)(3.5f + 10 * powf(sinf((float)i / (kN - 1) * kPi * 0.5f), 1.5f)), 13);
    const float off = fmaxf(fabsf(x(i) - 400), fabsf(x(i) + 14 - 400));
    const Led c = zone(i);
    for (int j = 0; j < rows; j++) {
      const float y = 338.0f - 16.0f * (float)j;
      if (vlen(off, 400 - y) > 374) break;  // inside the round glass
      round_rect(s, g.X(x(i)), g.Y(y), g.L(14), g.L(11), g.L(1), on ? c.on : c.off);
    }
  }
  void set(int n) {
    n = LV_CLAMP(0, n, kN);
    if (n == lit) return;
    const int a = LV_MIN(n, lit), b = LV_MAX(n, lit) - 1;
    lit = n;
    invalidate(Box{g.X(x(a)), g.Y(140), g.X(x(b) + 14), g.Y(350)});
  }
  void draw(LvSurface &s) override {
    for (int i = 0; i < lit; i++) {
      if (g.X(x(i) + 15) >= (float)s.clip_x0 && g.X(x(i) - 1) <= (float)s.clip_x1) one(s, g, i, true);
    }
  }
};

class KittTach : public Face {
 public:
  static void lay(const Geo &g, Figures &r) { lean(g, r, 400, 412, 4, 72, 126, 17, 19, kKittRed); }
  void paint(Canvas888 &c, const Geo &g) override {
    black_glass(c, g.s);
    for (int i = 0; i < Stacks::kN; i++) Stacks::one(c, g, i, false);
    round_rect(c, g.X(112), g.Y(358), g.L(576), g.L(3), 0, kDim);
    for (int i = 0; i <= 6; i++) {
      const char n[2] = {(char)('0' + i), 0};
      txt(c, g, &elc_mi_20, n, clampf(112.0f + 96.0f * (float)i, 120, 680), 382, i >= 5 ? kKittRed.on : kDim);
    }
    Figures r;
    lay(g, r);
    r.ghosts(c);
    txt(c, g, &elc_mi_20, "RPM", 400, 566, kKittRed.on);
    Scanner::housing(c, g, 400, 598, 380, 20);
    txt(c, g, &elc_mi_16, "HEADING", 400, 722, kDim);
  }
  void build(lv_obj_t *root, const Geo &g) override {
    stacks_ = add<Stacks>(root);
    stacks_->g = g;
    Figures r;
    lay(g, r);
    (rpm_ = add<Figures>(root))->like(r);
    (scan_ = add<Scanner>(root))->place(g, 400, 598, 380, 20, 20);
    (head_ = add<Pad>(root))->place(g, 290, 644, 100, 52, kKittAmber.on, &elc_mi_24, "--");
    (deg_ = add<Pad>(root))->place(g, 410, 644, 100, 52, kKittAmber.on, &elc_sm_28, "--");
  }
  void update(const GaugeData &d, float dt) override {
    const float v = rpm_s_.step(d.fresh ? d.rpm : 0, dt, 10.0f);
    stacks_->set((int)(v / 200.0f + 0.25f));
    char b[8];
    snprintf(b, sizeof(b), "%d", d.fresh ? LV_CLAMP(0, (int)d.rpm, 9999) : 0);
    rpm_->set(b);
    head_->say(d.heading_valid ? cardinal(d.heading_deg) : "--", kKittAmber.on);
    head_->set(d.heading_valid);
    strcpy(b, "--");
    if (d.heading_valid) snprintf(b, sizeof(b), "%d\xC2\xB0", (int)(d.heading_deg + 0.5f) % 360);
    deg_->say(b, kKittAmber.on);
    scan_->run(dt);
  }

 private:
  Stacks *stacks_ = nullptr;
  Figures *rpm_ = nullptr;
  Scanner *scan_ = nullptr;
  Pad *head_ = nullptr, *deg_ = nullptr;
  Smooth rpm_s_;
};

// ---------------------------------------------------------------- clock

class KittClock : public Face {
 public:
  bool uses_sensors() const override { return false; }
  static void lay(const Geo &g, Blocks &b) {
    for (int i = 0; i < 60; i++) {
      const float a = 6.0f * ((float)i + 0.5f);
      b.add_arc(g.cx(), g.cy(), g.L(350), g.L(378), a - 1.9f, a + 1.9f, kKittRed.on);
    }
  }
  static void lay(const Geo &g, Figures &h, Figures &m, Figures &s) {
    lean(g, h, 266, 292, 2, 100, 184, 25, 24, kKittRed);
    lean(g, m, 562, 292, 2, 100, 184, 25, 24, kKittRed);
    lean(g, s, 520, 518, 2, 40, 62, 9, 13, kKittAmber);
  }
  void paint(Canvas888 &c, const Geo &g) override {
    black_glass(c, g.s);
    Blocks b;
    lay(g, b);
    Blocks::ghosts(c, b, [](int) { return kKittRed.off; });
    Scanner::housing(c, g, 400, 236, 380, 20);
    Figures h, m, s;
    lay(g, h, m, s);
    h.ghosts(c);
    m.ghosts(c);
    s.ghosts(c);
    for (float k : {0.3f, 0.7f}) {
      const Box q = dot_at(414, 292, 184, 25, k);
      round_rect(c, g.X(q.x0), g.Y(q.y0), g.L(25), g.L(25), 0, kKittRed.on);
    }
    txt(c, g, &elc_mi_16, "SEC", 520, 606, kDim);
  }
  void build(lv_obj_t *root, const Geo &g) override {
    ring_ = add<Blocks>(root);
    lay(g, *ring_);
    Figures h, m, s;
    lay(g, h, m, s);
    (h_ = add<Figures>(root))->like(h);
    (m_ = add<Figures>(root))->like(m);
    (s_ = add<Figures>(root))->like(s);
    (scan_ = add<Scanner>(root))->place(g, 400, 236, 380, 20, 20);
    (am_ = add<Pad>(root))->place(g, 206, 524, 98, 54, kKittGreen.on, &elc_mi_24, "AM");
    (pm_ = add<Pad>(root))->place(g, 316, 524, 98, 54, kKittGreen.on, &elc_mi_24, "PM");
    date_ = lbl(root, g, &elc_mi_30, kText, 400, 176, 440);
    place_ = lbl(root, g, &elc_mi_20, kDim, 400, 676, 340);
  }
  void update(const GaugeData &d, float dt) override {
    char b[32];
    ring_->set(first_bits((int)d.second + 1));
    snprintf(b, sizeof(b), "%d", hour12(d.hour));
    h_->set(b);
    snprintf(b, sizeof(b), "%02d", d.minute);
    m_->set(b);
    snprintf(b, sizeof(b), "%02d", (int)d.second);
    s_->set(b);
    am_->set(d.hour < 12);
    pm_->set(d.hour >= 12);
    date_caps(b, sizeof(b), d);
    set_text(date_, d.time_valid ? b : "NO TIME SOURCE");
    set_color(date_, d.time_valid ? kText : kKittRed.on);
    set_text(place_, d.place_text ? d.place_text : "");
    scan_->run(dt);
  }

 private:
  Blocks *ring_ = nullptr;
  Figures *h_ = nullptr, *m_ = nullptr, *s_ = nullptr;
  Scanner *scan_ = nullptr;
  Pad *am_ = nullptr, *pm_ = nullptr;
  lv_obj_t *date_ = nullptr, *place_ = nullptr;
};

// ---------------------------------------------------------------- fuel economy

class KittEcon : public Face {
 public:
  static constexpr int kN = 40, kNow = 30;
  static Led zone(float t) { return t < 0.25f ? kKittRed : (t < 0.4f ? kKittAmber : kKittGreen); }
  static void lay(const Geo &g, Figures &avg, Figures &range, Figures &gal) {
    lean(g, avg, 400, 218, 3, 84, 146, 20, 25, kKittRed);
    lean(g, range, 290, 540, 3, 40, 70, 10, 14, kKittAmber);
    lean(g, gal, 510, 540, 3, 40, 70, 10, 16, kKittAmber);
  }
  void paint(Canvas888 &c, const Geo &g) override {
    black_glass(c, g.s);
    paint_tiers(c, g, kN, -90, 180, zone);
    for (int i = 0; i < 5; i++) numeral(c, g, i * 10, -90.0f + 45.0f * (float)i);
    Blocks b;
    lay_bar(g, b, 160, 468, kNow, 12, 30, 4, zone);
    Blocks::ghosts(c, b, [](int i) { return zone(((float)i + 0.5f) / kNow).off; });
    Figures f[3];
    lay(g, f[0], f[1], f[2]);
    for (const Figures &q : f) q.ghosts(c);
    txt(c, g, &elc_mi_20, "AVERAGE MPG", 400, 394, kKittRed.on);
    txt(c, g, &elc_mi_20, "INSTANT", 160, 446, kDim, Align::Left);
    txt(c, g, &elc_mi_16, "MILES LEFT", 290, 642, kDim);
    txt(c, g, &elc_mi_16, "GALLONS", 510, 642, kDim);
    Scanner::housing(c, g, 400, 684, 240, 14);
  }
  void build(lv_obj_t *root, const Geo &g) override {
    for (int r = 0; r < 3; r++) lay_tier(g, *(tier_[r] = add<Blocks>(root)), r, kN, -90, 180, zone);
    now_ = add<Blocks>(root);
    lay_bar(g, *now_, 160, 468, kNow, 12, 30, 4, zone);
    Figures f[3];
    lay(g, f[0], f[1], f[2]);
    (avg_ = add<Figures>(root))->like(f[0]);
    (range_ = add<Figures>(root))->like(f[1]);
    (gal_ = add<Figures>(root))->like(f[2]);
    (scan_ = add<Scanner>(root))->place(g, 400, 684, 240, 14, 12);
    inst_ = lbl(root, g, &elc_mi_24, kKittAmber.on, 580, 446, 120, Align::Right);
  }
  void update(const GaugeData &d, float dt) override {
    const bool ok = d.fresh && d.econ_valid;
    const int n = (int)(clampf(avg_s_.step(ok ? d.mpg_avg : 0, dt, 3.0f) / 40.0f, 0, 1) * kN + 0.5f);
    for (Blocks *t : tier_) t->set(first_bits(n));
    now_->set(first_bits((int)(clampf(inst_s_.step(ok ? d.mpg_inst : 0, dt, 5.0f) / 40.0f, 0, 1) * kNow + 0.5f)));
    char b[16] = "---";
    if (ok) snprintf(b, sizeof(b), "%.1f", (double)clampf(d.mpg_avg, 0, 99.9f));
    avg_->set(b);
    strcpy(b, "---");
    if (ok) snprintf(b, sizeof(b), "%d", LV_CLAMP(0, (int)(d.dte_mi + 0.5f), 999));
    range_->set(b);
    strcpy(b, "---");
    if (d.fresh) snprintf(b, sizeof(b), "%.1f", (double)clampf(d.fuel_pct / 100.0f * d.tank_gal, 0, 99.9f));
    gal_->set(b);
    strcpy(b, "--");
    if (ok) snprintf(b, sizeof(b), "%d", LV_CLAMP(0, (int)(d.mpg_inst + 0.5f), 99));
    set_text(inst_, b);
    scan_->run(dt);
  }

 private:
  Blocks *tier_[3] = {}, *now_ = nullptr;
  Figures *avg_ = nullptr, *range_ = nullptr, *gal_ = nullptr;
  Scanner *scan_ = nullptr;
  lv_obj_t *inst_ = nullptr;
  Smooth avg_s_, inst_s_;
};

// ---------------------------------------------------------------- media

class Voice : public Shape {
 public:
  VoiceBox v;
  /** level: the audio card's loudness of the moment, 0..10 each. In silence only the middle line is lit. */
  void run(float dt, const uint8_t level[3]) {
    now_.step(level, dt);
    if (!beat_.step(dt)) return;
    for (int i = 0; i < 3; i++) {
      const int n = now_.bar(i, v.rows / 2);
      if (n == lv_[i]) continue;
      lv_[i] = n;
      invalidate(v.box());
    }
  }
  void draw(LvSurface &s) override { v.bars(s, lv_); }

 private:
  Beat beat_;
  VoiceLevels now_;
  int lv_[3] = {0, 0, 0};
};

class KittMedia : public Face {
 public:
  bool uses_sensors() const override { return false; }
  static constexpr int kN = 40;
  static Led red(float) { return kKittRed; }
  static VoiceBox voice(const Geo &g) {
    VoiceBox v;
    v.cx = g.X(400);
    v.cy = g.Y(484);
    v.k = g.s;
    return v;
  }
  static void lay(const Geo &g, Figures *t) {
    for (int i = 0; i < 4; i++) lean(g, t[i], (i < 2 ? 168.0f : 632.0f) + (i & 1 ? 50 : -48), 448, 2, 30, 58, 7.5f, 10, i < 2 ? kKittAmber : kKittRed);
  }
  void paint(Canvas888 &c, const Geo &g) override {
    black_glass(c, g.s);
    round_rect(c, g.X(302), g.Y(68), g.L(196), g.L(196), g.L(8), hex(0x45302d));
    round_rect(c, g.X(305), g.Y(71), g.L(190), g.L(190), g.L(5), hex(0x0c0808));
    voice(g).frame(c);
    Figures t[4];
    lay(g, t);
    for (const Figures &f : t) f.ghosts(c);
    Blocks b;
    lay_bar(g, b, 160, 610, kN, 8, 22, 4, red);
    Blocks::ghosts(c, b, [](int) { return kKittRed.off; });
    txt(c, g, &elc_mi_16, "ELAPSED", 168, 536, kDim);
    txt(c, g, &elc_mi_16, "LENGTH", 632, 536, kDim);
  }
  void build(lv_obj_t *root, const Geo &g) override {
    voice_ = add<Voice>(root);
    voice_->v = voice(g);
    bar_ = add<Blocks>(root);
    lay_bar(g, *bar_, 160, 610, kN, 8, 22, 4, red);
    Figures t[4];
    lay(g, t);
    for (int i = 0; i < 4; i++) {
      (t_[i] = add<Figures>(root))->like(t[i]);
      const Box q = dot_at(i < 2 ? 169 : 633, 448, 58, 7.5f, i & 1 ? 0.7f : 0.3f);
      dots_[i] = rect(root, g.X(q.x0), g.Y(q.y0), g.L(7.5f), g.L(7.5f), (i < 2 ? kKittAmber : kKittRed).on);
    }
    static const char *const kSrc[2] = {"PHONE", "RADIO"};  // in the cover's place while there is none
    for (int i = 0; i < 2; i++) (src_[i] = add<Pad>(root))->place(g, 325, 106.0f + 66.0f * (float)i, 150, 54, kKittAmber.on, &elc_mi_20, kSrc[i]);
    art_.build(root, g.X(400), g.Y(166), g.L(190), g.L(5), Rgb{0, 0, 0}, 0);
    title_ = lbl(root, g, &elc_sa_46, kText, 400, 298, 590);
    artist_ = lbl(root, g, &elc_sm_28, kKittAmber.on, 400, 346, 620);
    under_ = lbl(root, g, &elc_mi_20, kDim, 400, 668, 460);
  }
  void update(const GaugeData &d, float dt) override {
    art_.update(d.media_connected ? d.art_px : nullptr, d.art_w, d.art_h, d.art_stride, d.art_id);
    for (int i = 0; i < 2; i++) {
      src_[i]->hide(art_.visible());
      src_[i]->set(d.media_connected && d.media_radio == (i == 1));
    }
    set_text(title_, media_title(d));
    set_text(artist_, media_artist(d));
    const bool t = d.media_connected && d.media_duration > 0;
    voice_->run(dt, d.media_level);
    bar_->set(first_bits((int)(clampf(t ? d.media_elapsed / d.media_duration : radio_signal(d), 0, 1) * kN + 0.5f)));
    char b[8];
    for (int i = 0; i < 4; i++) {
      const int s = (int)fmaxf(0, i < 2 ? d.media_elapsed : d.media_duration);
      b[0] = 0;
      if (t) snprintf(b, sizeof(b), i & 1 ? "%02d" : "%d", i & 1 ? s % 60 : LV_MIN(s / 60, 99));
      t_[i]->set(b);
      show(dots_[i], t);
    }
    set_text(under_, !d.media_connected ? "" : (!t && d.media_detail && d.media_detail[0] ? d.media_detail : (d.media_radio ? "RADIO" : "BLUETOOTH")));
  }

 private:
  Voice *voice_ = nullptr;
  Blocks *bar_ = nullptr;
  Figures *t_[4] = {};
  Pad *src_[2] = {};
  lv_obj_t *dots_[4] = {};
  ArtDisc art_;
  lv_obj_t *title_ = nullptr, *artist_ = nullptr, *under_ = nullptr;
};

// ---------------------------------------------------------------- right display

class KittRight : public Face {
 public:
  static constexpr int kN = 26;
  static float row_y(int i) { return 184.0f + 106.0f * (float)i; }
  static Led zone(int row, float t) {
    switch (row) {
      case 0: return t < 0.12f ? kKittRed : (t < 0.25f ? kKittAmber : kKittGreen);
      case 1: return t > 0.8125f ? kKittRed : (t > 0.7f ? kKittAmber : kKittGreen);
      case 2: return t < 0.14f ? kKittRed : (t < 0.25f ? kKittAmber : kKittGreen);
      default: return t < 0.35f ? kKittRed : kKittGreen;
    }
  }
  static void lay(const Geo &g, Blocks &b, int i) {
    lay_bar(g, b, 130, row_y(i) + 36, kN, 11, 36, 4, [i](float t) { return zone(i, t); });
  }
  static void lay(const Geo &g, Figures *v) {
    for (int i = 0; i < 4; i++) lean(g, v[i], 594, row_y(i) + 4, 3, 36, 66, 9, 13, kKittAmber);
  }
  void paint(Canvas888 &c, const Geo &g) override {
    static const char *const kNames[4] = {"FUEL", "TEMP", "OIL", "AMP"};
    black_glass(c, g.s);
    Figures v[4];
    lay(g, v);
    for (int i = 0; i < 4; i++) {
      Blocks b;
      lay(g, b, i);
      Blocks::ghosts(c, b, [i](int j) { return zone(i, ((float)j + 0.5f) / kN).off; });
      v[i].ghosts(c);
      txt(c, g, &elc_mi_20, kNames[i], 130, row_y(i) + 14, kText, Align::Left);
    }
    round_rect(c, g.X(130 + 13 * 15 - 3.5f), g.Y(row_y(3) + 28), g.L(3), g.L(6), 0, kDim);  // 0 A
  }
  void build(lv_obj_t *root, const Geo &g) override {
    static const char *const kNames[3] = {"GEN", "OIL", "HOT"};
    Figures v[4];
    lay(g, v);
    for (int i = 0; i < 4; i++) {
      bar_[i] = add<Blocks>(root);
      lay(g, *bar_[i], i);
      bar_[i]->alarm = kKittRed.on;
      (v_[i] = add<Figures>(root))->like(v[i]);
    }
    for (int i = 0; i < 3; i++) (lamp_[i] = add<Pad>(root))->place(g, 229.0f + 116.0f * (float)i, 92, 110, 52, kKittRed.on, &elc_mi_20, kNames[i]);
    (say_ = add<Pad>(root))->place(g, 220, 628, 360, 58, kKittGreen.on, &elc_mi_20, "");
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
    const int val[4] = {(int)d.fuel_pct, (int)d.coolant_f, (int)(d.oil_psi + 0.5f), (int)d.amp};
    for (int i = 0; i < 4; i++) {
      uint64_t lit = 0;
      for (int j = 0; j < kN; j++) {
        const float m = ((float)j + 0.5f) / kN;  // charge runs from the middle, either way
        if (i == 3 ? (m > 0.5f ? m < u[i] + 0.01f : m > u[i] - 0.01f) : m < u[i]) lit |= 1ull << j;
      }
      bar_[i]->set(lit, bad[i] ? lit : 0);
      char b[16] = "--";
      if (f) snprintf(b, sizeof(b), "%d", LV_CLAMP(-99, val[i], 999));
      v_[i]->set(b);
      v_[i]->set_color((bad[i] ? kKittRed : kKittAmber).on);
    }
    lamp_[0]->set(gen);
    lamp_[1]->set(low_oil);
    lamp_[2]->set(hot);
    const bool any = low_oil || hot || gen || low_fuel;
    say_->say(!f ? "" : low_oil ? "LOW OIL PRESSURE" : hot ? "OVERHEATING" : gen ? "NOT CHARGING" : low_fuel ? "LOW FUEL"
                 : d.charging < 0 ? "KEY OFF" : "ALL SYSTEMS OK", (any ? kKittRed : kKittGreen).on);
    say_->set(f && (any || d.charging >= 0));
  }

 private:
  Blocks *bar_[4] = {};
  Figures *v_[4] = {};
  Pad *lamp_[3] = {}, *say_ = nullptr;
  Smooth s_[4];
};

}  // namespace

Face *make_kitt(GaugeFace f) {
  switch (f) {
    case GaugeFace::Speedo:
      return new KittSpeedo();
    case GaugeFace::Tach:
      return new KittTach();
    case GaugeFace::Clock:
      return new KittClock();
    case GaugeFace::Econ:
      return new KittEcon();
    case GaugeFace::Media:
      return new KittMedia();
    case GaugeFace::Right:
    default:
      return new KittRight();
  }
}

}  // namespace gauge
