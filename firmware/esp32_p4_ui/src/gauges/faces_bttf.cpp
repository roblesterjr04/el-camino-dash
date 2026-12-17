// BTTF theme: a time machine's dashboard. Brushed stainless steel with riveted-in black windows, upright LED figures in red,
// green and amber, embossed label tape, and a flux capacitor that pulses (white-blue at 88 miles per hour). It charges
// with engine speed, slowly, and floods with white light towards the redline.
// The painter runs per pixel: always build it optimised, even in -Os firmware builds.
#pragma GCC optimize("O3", "fast-math")

#include "face.h"
#include "leds.h"

namespace gauge {

namespace {

const Rgb kInk = hex(0x15181a), kWindow = hex(0x070606);
const Rgb kRedTape = hex(0xb01f1b), kBlackTape = hex(0x17191c);
constexpr float k88 = 88.0f;

/** A window let into the panel, with its bezel. */
void window(Canvas888 &c, const Geo &g, float x, float y, float w, float h) {
  round_rect(c, g.X(x - 3), g.Y(y - 3), g.L(w + 6), g.L(h + 6), g.L(6), hex(0x4b5257));
  round_rect(c, g.X(x - 3), g.Y(y), g.L(w + 6), g.L(h + 3), g.L(6), hex(0xd5dadd));
  round_rect(c, g.X(x - 1), g.Y(y - 1), g.L(w + 2), g.L(h + 2), g.L(5), hex(0x22262a));
  round_rect(c, g.X(x), g.Y(y), g.L(w), g.L(h), g.L(4), kWindow);
}
/** Window around figures placed in pixels, `pad` units wider all round. */
void window(Canvas888 &c, const Geo &g, const Figures &f, float pad = 9) {
  const float x = (f.x - g.x0) / g.s, y = (f.y - g.y0) / g.s;
  window(c, g, x - pad, y - pad, ((float)f.n * (f.w + f.gap) - f.gap) / g.s + 2 * pad, f.h / g.s + 2 * pad);
  f.ghosts(c);
}
/** Embossed tape centred on cx, its top at y. w = 0: as long as its text. */
void tape(Canvas888 &c, const Geo &g, float cx, float y, const char *s, Rgb col = kRedTape, float h = 28, float w = 0) {
  const lv_font_t *f = &elc_b_22;
  if (s && w == 0) w = text_width(f, s) / g.s + 18;
  round_rect(c, g.X(cx - w * 0.5f), g.Y(y + 1.5f), g.L(w), g.L(h), g.L(2), Rgb{0, 0, 0}, 0.45f);
  round_rect(c, g.X(cx - w * 0.5f), g.Y(y), g.L(w), g.L(h), g.L(2), col);
  round_rect(c, g.X(cx - w * 0.5f), g.Y(y), g.L(w), g.L(2), 0, hex(0xffffff), 0.25f);
  if (s) text(c, f, s, g.X(cx), g.Y(y + h * 0.5f), Align::Center, hex(0xffffff));
}
void on_steel(Canvas888 &c, const Geo &g, const lv_font_t *f, const char *s, float x, float y, Rgb col = kInk) {
  text(c, f, s, g.X(x), g.Y(y), Align::Center, col);
}
/** Two dots of a clock at x (units) beside figures of height h from y. */
void dots(Canvas888 &c, const Geo &g, float x, float y, float h, Rgb col) {
  for (float k : {0.3f, 0.7f}) disc(c, g.X(x), g.Y(y + h * k), g.L(4.5f), col);
}
lv_obj_t *line(lv_obj_t *root, const Geo &g, const lv_font_t *f, Rgb col, float x, float y, float w) {
  return label(root, f, col, g.X(x), g.Y(y), g.L(w), Align::Center);
}

/** A ring of LEDs in a black channel. */
template <class F>
void lay_ring(const Geo &g, Blocks &b, int n, float a0, float sweep, F &&color) {
  for (int i = 0; i < n; i++) {
    const float a = a0 + sweep * ((float)i + 0.5f) / (float)n, hw = sweep / (float)n * 0.3f;
    b.add_arc(g.cx(), g.cy(), g.L(350), g.L(374), a - hw, a + hw, color(((float)i + 0.5f) / (float)n).on);
  }
}
template <class F>
void paint_ring(Canvas888 &c, const Geo &g, int n, float a0, float sweep, F &&color) {
  arc_band(c, g.cx(), g.cy(), g.L(343), g.L(381), a0 - 2.5f, a0 + sweep + 2.5f, hex(0x22262a), false);
  arc_band(c, g.cx(), g.cy(), g.L(346), g.L(378), a0 - 2, a0 + sweep + 2, kWindow, false);
  Blocks b;
  lay_ring(g, b, n, a0, sweep, color);
  Blocks::ghosts(c, b, [&](int i) { return mix(color(((float)i + 0.5f) / (float)n).on, kWindow, 0.84f); });
}
void numeral(Canvas888 &c, const Geo &g, const lv_font_t *f, int n, float r, float a, Rgb col = kInk) {
  char b[8];
  snprintf(b, sizeof(b), "%d", n);
  text(c, f, b, polar_x(g.cx(), g.L(r), a), polar_y(g.cy(), g.L(r), a), Align::Center, col);
}

// ---------------------------------------------------------------- speedometer

class BttfSpeedo : public Face {
 public:
  static constexpr int kN = 60;
  static Led zone(float t) { return t >= k88 / 120.0f ? kLedRed : (t >= 0.5f ? kLedAmber : kLedGreen); }
  struct Set {
    Figures speed, trip, head, odo;
  };
  static void lay(const Geo &g, Set &s) {
    s.speed.mid(g, 400, 206, 3, 88, 158, 20, 24, kLedRed);
    s.trip.mid(g, 222, 476, 4, 26, 46, 6, 9, kLedAmber);
    s.head.letters = true;
    s.head.mid(g, 578, 476, 2, 34, 46, 6, 12, kLedGreen);
    s.odo.mid(g, 400, 638, 6, 26, 46, 6, 10, kLedAmber);
  }
  void paint(Canvas888 &c, const Geo &g) override {
    stainless(c, g.s);
    paint_ring(c, g, kN, -120, 240, zone);
    for (int i = 0; i <= 6; i++) numeral(c, g, &elc_bs_26, i * 20, 318, -120.0f + 40.0f * (float)i);
    tape(c, g, polar_x(400, 316, -120 + 2 * k88), polar_y(400, 316, -120 + 2 * k88) - 14, "88");
    Set s;
    lay(g, s);
    window(c, g, s.speed, 18);
    window(c, g, s.trip);
    window(c, g, s.head);
    window(c, g, s.odo);
    tape(c, g, 400, 392, "MILES PER HOUR");
    tape(c, g, 222, 540, "TRIP", kBlackTape);
    tape(c, g, 578, 540, "HEADING", kBlackTape);
    tape(c, g, 400, 702, "ODOMETER", kBlackTape);
    flux_box(c, g.X(400), g.Y(515), g.L(78));
  }
  void build(lv_obj_t *root, const Geo &g) override {
    ring_ = add<Blocks>(root);
    lay_ring(g, *ring_, kN, -120, 240, zone);
    ring_->alarm = hex(0xdff1ff);
    Set s;
    lay(g, s);
    (speed_ = add<Figures>(root))->like(s.speed);
    (trip_ = add<Figures>(root))->like(s.trip);
    (head_ = add<Figures>(root))->like(s.head);
    (odo_ = add<Figures>(root))->like(s.odo);
    flux_ = add<Flux>(root);
    flux_->place(g, 400, 515, 78);
    note_bg_ = rect(root, g.X(220), g.Y(629), g.L(360), g.L(64), kWindow, g.L(4));
    lv_obj_set_style_border_color(note_bg_, to_lv(hex(0x22262a)), 0);
    lv_obj_set_style_border_width(note_bg_, 2, 0);
    note_ = line(root, g, &elc_bc_34, kLedAmber.on, 400, 661, 350);
    show(note_bg_, false);
  }
  void update(const GaugeData &d, float dt) override {
    const float v = mph_.step(d.fresh ? d.mph : 0, dt, 8.0f);
    const int shown = d.fresh ? LV_CLAMP(0, (int)(d.mph + 0.5f), 999) : 0;
    const bool hot = shown >= (int)k88;
    const uint64_t lit = first_bits((int)(v / 120.0f * kN + 0.5f));
    ring_->set(lit, hot ? lit : 0);
    char b[16];
    snprintf(b, sizeof(b), "%d", shown);
    speed_->set(b);
    snprintf(b, sizeof(b), d.odo_valid ? "%.1f" : "----", (double)fmodf(fmaxf(d.trip_mi, 0), 1000.0f));
    trip_->set(b);
    head_->set(d.heading_valid ? cardinal(d.heading_deg) : "--");
    const bool note = d.banner && d.banner[0];
    show(note_bg_, note);
    set_text(note_, note ? d.banner : "");
    b[0] = 0;
    if (!note) snprintf(b, sizeof(b), d.odo_valid ? "%.1f" : "------", (double)fmodf(d.odo_mi, 100000.0f));
    odo_->set(b);
    flux_->hot = hot;
    flux_->run(dt);
  }

 private:
  Blocks *ring_ = nullptr;
  Figures *speed_ = nullptr, *trip_ = nullptr, *head_ = nullptr, *odo_ = nullptr;
  Flux *flux_ = nullptr;
  lv_obj_t *note_ = nullptr, *note_bg_ = nullptr;
  Smooth mph_;
};

// ---------------------------------------------------------------- tachometer

class BttfTach : public Face {
 public:
  static constexpr int kN = 60;
  static Led zone(float t) { return t >= 5 / 6.0f ? kLedRed : (t >= 4 / 6.0f ? kLedAmber : kLedGreen); }
  static void lay(const Geo &g, Figures &rpm, Figures &head) {
    rpm.mid(g, 400, 498, 4, 46, 80, 10, 14, kLedGreen);
    head.letters = true;
    head.mid(g, 400, 652, 2, 34, 46, 6, 12, kLedAmber);
  }
  void paint(Canvas888 &c, const Geo &g) override {
    stainless(c, g.s);
    paint_ring(c, g, kN, -120, 240, zone);
    for (int i = 0; i <= 6; i++) numeral(c, g, &elc_bs_34, i, 318, -120.0f + 40.0f * (float)i, i >= 5 ? hex(0xa01713) : kInk);
    flux_box(c, g.X(400), g.Y(294), g.L(140));
    Figures r, h;
    lay(g, r, h);
    window(c, g, r, 12);
    window(c, g, h);
    tape(c, g, 400, 602, "RPM");
    tape(c, g, 400, 716, "HEADING", kBlackTape);
  }
  void build(lv_obj_t *root, const Geo &g) override {
    ring_ = add<Blocks>(root);
    lay_ring(g, *ring_, kN, -120, 240, zone);
    Figures r, h;
    lay(g, r, h);
    (rpm_ = add<Figures>(root))->like(r);
    (head_ = add<Figures>(root))->like(h);
    flux_ = add<Flux>(root);
    flux_->place(g, 400, 294, 140);
    flux_->halo = 1.28f;  // short of the RPM window
  }
  void update(const GaugeData &d, float dt) override {
    const float v = rpm_s_.step(d.fresh ? d.rpm : 0, dt, 10.0f);
    ring_->set(first_bits((int)(v / 6000.0f * kN + 0.5f)));
    char b[8];
    snprintf(b, sizeof(b), "%d", d.fresh ? LV_CLAMP(0, (int)d.rpm, 9999) : 0);
    rpm_->set(b);
    rpm_->set_color((v > 5000.0f ? kLedRed : kLedGreen).on);
    head_->set(d.heading_valid ? cardinal(d.heading_deg) : "--");
    flux_->hot = d.fresh && d.mph >= k88 - 0.5f;
    flux_->run(dt);
  }

 private:
  Blocks *ring_ = nullptr;
  Figures *rpm_ = nullptr, *head_ = nullptr;
  Flux *flux_ = nullptr;
  Smooth rpm_s_;
};

// ---------------------------------------------------------------- clock

/** One row of the time circuits: month, day, year, morning or afternoon, hour and minute. */
struct Circuit {
  float y, w, h, t, gap, room;  // top, figure, space between figures and between windows
  Led led;
  Figures f[5];
  float lamp_x = 0, colon_x = 0, at[5], wide[5];
  static constexpr float kPadding = 8;
  void lay(const Geo &g) {
    static constexpr int kCells[5] = {3, 2, 4, 2, 2};
    float total = 38 + 5 * room;
    for (int i = 0; i < 5; i++) total += wide[i] = (float)kCells[i] * (w + gap) - gap + 2 * kPadding;
    float x = 400 - total * 0.5f;
    for (int i = 0; i < 5; i++) {
      if (i == 3) {
        lamp_x = x;
        x += 38 + room;
      }
      at[i] = x;
      f[i].letters = i == 0;
      f[i].at(g, x + kPadding, y + kPadding, kCells[i], w, h, t, gap, led);
      x += wide[i] + room;
      if (i == 3) colon_x = x - room * 0.5f;
    }
  }
  float lamp_y(int i) const { return y + kPadding + h * 0.5f + (float)(i * 2 - 1) * 17; }
  void paint(Canvas888 &c, const Geo &g, const char *name, bool heads) {
    static const char *const kHeads[5] = {"MONTH", "DAY", "YEAR", "HOUR", "MIN"};
    for (int i = 0; i < 5; i++) {
      window(c, g, f[i], kPadding);
      if (heads) tape(c, g, at[i] + wide[i] * 0.5f, y - 29, kHeads[i], kRedTape, 23);
    }
    for (int i = 0; i < 2; i++) {
      on_steel(c, g, &elc_sm_16, i ? "PM" : "AM", lamp_x + 10, lamp_y(i));
      disc(c, g.X(lamp_x + 31), g.Y(lamp_y(i)), g.L(6), hex(0x22262a));
      disc(c, g.X(lamp_x + 31), g.Y(lamp_y(i)), g.L(4.5f), led.off);
    }
    dots(c, g, colon_x, y + kPadding, h, led.on);
    tape(c, g, 400, y + h + 2 * kPadding + 7, name, kBlackTape, 26);
  }
  /** A row that stays as it is. */
  void fixed(Canvas888 &c, const Geo &g, const char *const (&s)[5], bool pm) {
    for (int i = 0; i < 5; i++) f[i].fixed(c, s[i]);
    disc(c, g.X(lamp_x + 31), g.Y(lamp_y(pm)), g.L(4.5f), led.on);
  }
};

class BttfClock : public Face {
 public:
  bool uses_sensors() const override { return false; }
  static Circuit now_row() { return Circuit{346, 34, 72, 8, 8, 12, kLedGreen}; }
  static void lay_sec(const Geo &g, Figures &s) { s.mid(g, 400, 654, 2, 30, 46, 6, 10, kLedGreen); }
  void paint(Canvas888 &c, const Geo &g) override {
    stainless(c, g.s);
    flux_box(c, g.X(400), g.Y(112), g.L(52));
    Circuit to{220, 26, 50, 6, 8, 16, kLedRed}, now = now_row(), from{512, 26, 50, 6, 8, 16, kLedAmber};
    to.lay(g);
    now.lay(g);
    from.lay(g);
    to.paint(c, g, "DESTINATION TIME", true);
    now.paint(c, g, "PRESENT TIME", false);
    from.paint(c, g, "LAST TIME DEPARTED", true);
    to.fixed(c, g, {"NOV", "05", "1955", "06", "00"}, false);
    from.fixed(c, g, {"OCT", "26", "1985", "01", "20"}, false);
    Figures s;
    lay_sec(g, s);
    window(c, g, s);
    tape(c, g, 400, 716, "SECONDS");
  }
  void build(lv_obj_t *root, const Geo &g) override {
    Circuit now = now_row();
    now.lay(g);
    for (int i = 0; i < 5; i++) (f_[i] = add<Figures>(root))->like(now.f[i]);
    Figures s;
    lay_sec(g, s);
    (sec_ = add<Figures>(root))->like(s);
    for (int i = 0; i < 2; i++) {
      lamp_[i] = rect(root, g.X(now.lamp_x + 26.5f), g.Y(now.lamp_y(i) - 4.5f), g.L(9), g.L(9), kLedGreen.on, g.L(4.5f));
    }
    flux_ = add<Flux>(root);
    flux_->place(g, 400, 112, 52);
  }
  void update(const GaugeData &d, float dt) override {
    char b[32] = "", day[4] = "--";
    date_caps(b, sizeof(b), d);  // "WED DEC 16"
    const bool date = d.time_valid && strlen(b) >= 9;
    if (date) snprintf(day, sizeof(day), "%02d", atoi(b + 8));
    b[7] = 0;
    f_[0]->set(date ? b + 4 : "---");
    f_[1]->set(day);
    snprintf(b, sizeof(b), date && d.year > 0 ? "%04d" : "----", d.year);
    f_[2]->set(b);
    snprintf(b, sizeof(b), "%02d", hour12(d.hour));
    f_[3]->set(b);
    snprintf(b, sizeof(b), "%02d", d.minute);
    f_[4]->set(b);
    snprintf(b, sizeof(b), "%02d", (int)d.second);
    sec_->set(b);
    show(lamp_[0], d.hour < 12);
    show(lamp_[1], d.hour >= 12);
    flux_->run(dt);
  }

 private:
  Figures *f_[5] = {}, *sec_ = nullptr;
  lv_obj_t *lamp_[2] = {};
  Flux *flux_ = nullptr;
};

// ---------------------------------------------------------------- fuel economy

class BttfEcon : public Face {
 public:
  static constexpr int kN = 40;
  static Led zone(float t) { return t < 0.3f ? kLedAmber : kLedGreen; }
  struct Set {
    Figures tag[2], val[2], range, gal;
  };
  static void lay(const Geo &g, Set &s) {
    for (int i = 0; i < 2; i++) {  // a word and a number, in two windows
      const float y = i ? 400 : 234;
      s.tag[i].letters = true;
      s.tag[i].mid(g, 287, y, 3, 50, 86, 11, 14, i ? kLedGreen : kLedRed);
      s.val[i].mid(g, 513, y, 3, 50, 86, 11, 14, i ? kLedGreen : kLedRed);
    }
    s.range.mid(g, 291, 566, 3, 34, 60, 8, 10, kLedAmber);
    s.gal.mid(g, 509, 566, 3, 34, 60, 8, 10, kLedAmber);
  }
  void paint(Canvas888 &c, const Geo &g) override {
    stainless(c, g.s);
    paint_ring(c, g, kN, -80, 160, zone);
    for (int i = 0; i < 5; i++) numeral(c, g, &elc_bs_26, i * 10, 320, -80.0f + 40.0f * (float)i);
    tape(c, g, 400, 142, "MILES PER GALLON");
    Set s;
    lay(g, s);
    for (int i = 0; i < 2; i++) {
      window(c, g, s.tag[i], 12);
      window(c, g, s.val[i], 12);
      s.tag[i].fixed(c, i ? "NOW" : "AVG");
      tape(c, g, 400, i ? 505 : 339, i ? "THIS MOMENT" : "AVERAGE", kBlackTape, 26);
    }
    window(c, g, s.range, 10);
    window(c, g, s.gal, 10);
    tape(c, g, 291, 644, "MILES LEFT", kBlackTape, 26);
    tape(c, g, 509, 644, "GALLONS", kBlackTape, 26);
    cross_screw(c, g.X(400), g.Y(716), g.s, 20);
  }
  void build(lv_obj_t *root, const Geo &g) override {
    ring_ = add<Blocks>(root);
    lay_ring(g, *ring_, kN, -80, 160, zone);
    Set s;
    lay(g, s);
    (avg_ = add<Figures>(root))->like(s.val[0]);
    (now_ = add<Figures>(root))->like(s.val[1]);
    (range_ = add<Figures>(root))->like(s.range);
    (gal_ = add<Figures>(root))->like(s.gal);
  }
  void update(const GaugeData &d, float dt) override {
    const bool ok = d.fresh && d.econ_valid;
    ring_->set(first_bits((int)(clampf(avg_s_.step(ok ? d.mpg_avg : 0, dt, 3.0f) / 40.0f, 0, 1) * kN + 0.5f)));
    char b[16] = "---";
    if (ok) snprintf(b, sizeof(b), "%.1f", (double)clampf(d.mpg_avg, 0, 99.9f));
    avg_->set(b);
    strcpy(b, "---");
    if (ok) snprintf(b, sizeof(b), "%d", LV_CLAMP(0, (int)(d.mpg_inst + 0.5f), 99));
    now_->set(b);
    strcpy(b, "---");
    if (ok) snprintf(b, sizeof(b), "%d", LV_CLAMP(0, (int)(d.dte_mi + 0.5f), 999));
    range_->set(b);
    strcpy(b, "---");
    if (d.fresh) snprintf(b, sizeof(b), "%.1f", (double)clampf(d.fuel_pct / 100.0f * d.tank_gal, 0, 99.9f));
    gal_->set(b);
  }

 private:
  Blocks *ring_ = nullptr;
  Figures *avg_ = nullptr, *now_ = nullptr, *range_ = nullptr, *gal_ = nullptr;
  Smooth avg_s_;
};

// ---------------------------------------------------------------- media

// The amplifier of the opening scene: a giant speaker with the album cover for a dust cap, its knob, meter and lamp.

constexpr float kSpkX = 400, kSpkY = 276, kConeR = 180, kCapR = 96;
/** The knob's end is the middle of the real one: the speaker blows at a volume one can sit in front of. */
constexpr int kAmpMax = 8, kAmpRearm = 5;

/** The speaker's cone: rings of paper that swell with `scale`. The cap in its middle belongs to the dial. */
class Cone : public Shape {
 public:
  void place(const Geo &g) {
    cx_ = g.X(kSpkX);
    cy_ = g.Y(kSpkY);
    k_ = g.s;
    for (int i = 0; i < kN; i++) {  // each step the average of a pixel's width, so the rings stay smooth
      Rgb a{0, 0, 0};
      for (int j = -4; j <= 4; j++) {
        const Rgb c = at(((float)i + 0.5f) * kConeR / (float)kN + (float)j * 0.14f);
        a = Rgb{a.r + c.r / 9, a.g + c.g / 9, a.b + c.b / 9};
      }
      tab_[i] = a;
    }
  }
  void set(float scale) {
    if (fabsf(scale - scale_) < 0.004f) return;
    const float r = kConeR * k_ * fmaxf(scale, scale_) + 1;
    scale_ = scale;
    invalidate(box_circle(cx_, cy_, r));
  }
  void draw(LvSurface &s) override {
    const float r = kConeR * k_ * scale_, cap = kCapR * k_, q = (float)kN / r;
    fill_annulus(s, box_circle(cx_, cy_, r + 1), cx_, cy_, cap, r, [&](float x, float y, Rgb &o) {
      const float d = vlen(x - cx_, y - cy_);
      const int i = (int)(d * q);
      o = tab_[i < kN ? i : kN - 1];
      return cover(d - r) * cover(cap - d);
    });
  }

 private:
  static constexpr int kN = 512;
  /** The paper's colour at r units from the middle. */
  static Rgb at(float r) {
    const float t = r / kConeR;
    Rgb c = t < 0.62f ? mix(hex(0x0c0d0f), hex(0x2c2f33), clampf((t - 0.4f) / 0.22f, 0, 1))
                      : (t < 0.93f ? mix(hex(0x2c2f33), hex(0x565b60), (t - 0.62f) / 0.31f)
                                   : mix(hex(0x565b60), hex(0x2a2d31), clampf((t - 0.93f) / 0.07f, 0, 1)));
    for (float f = 110; f <= 166; f += 14) {
      if (fabsf(r - f) < 1.5f) c = mix(c, Rgb{0, 0, 0}, 0.5f);
      else if (fabsf(r - f + 2.5f) < 1.0f) c = mix(c, hex(0xffffff), 0.13f);
    }
    return c;
  }
  float cx_ = 0, cy_ = 0, k_ = 1, scale_ = 1;
  Rgb tab_[kN];
};

/** The needle of the overdrive meter: its pivot is below the window, so only what the window shows is drawn. */
class MeterNeedle : public Shape {
 public:
  float cx = 0, cy = 0, k = 1;
  void set(float a) {
    if (fabsf(a - a_) < 0.3f) return;
    const Box b = box(a_);
    a_ = a;
    invalidate(box_union(b, box(a_)));
  }
  void draw(LvSurface &s) override {
    const Box b = box(a_);
    seg(s, a_ < 0 ? b.x1 - m() : b.x0 + m(), b.y1 - m(), a_ < 0 ? b.x0 + m() : b.x1 - m(), b.y0 + m(), 3.5f * k, hex(0x111111));
  }

 private:
  float m() const { return 3 * k; }
  Box box(float a) const {
    const float r0 = 19.0f * k / cosf(rad(a)), r1 = 80 * k;
    return box_seg(polar_x(cx, r0, a), polar_y(cy, r0, a), polar_x(cx, r1, a), polar_y(cy, r1, a), m());
  }
  float a_ = -46;
};

/** The overload lamp's light, 0..1. */
class Jewel : public Shape {
 public:
  float cx = 0, cy = 0, k = 1;
  void set(float v) {
    if (fabsf(v - v_) < 0.04f && (v > 0) == (v_ > 0)) return;
    v_ = v;
    invalidate(box_circle(cx, cy, 45 * k));
  }
  void draw(LvSurface &s) override {
    if (v_ <= 0) return;
    disc(s, cx, cy, 44 * k, kLedRed.on, 0.22f * v_);
    disc(s, cx, cy, 24 * k, kLedRed.on, v_);
    disc(s, cx, cy, 14 * k, hex(0xff8a78), v_);
    disc(s, cx - 8 * k, cy - 9 * k, 5 * k, hex(0xffffff), 0.45f * v_);
  }

 private:
  float v_ = 0;
};

/** The shock rings of the blast, over everything. The face repaints the screen while they run. */
class Shock : public Shape {
 public:
  float cx = 0, cy = 0, k = 1, t = -1;
  void draw(LvSurface &s) override {
    if (t < 0) return;
    for (int i = 0; i < 3; i++) {
      const float q = (t - 0.14f * (float)i) / 0.8f;
      if (q < 0 || q > 1) continue;
      const float e = 1 - (1 - q) * (1 - q), r = lerpf(110, 480, e) * k, w = (float)(16 - 4 * i) * k;
      ring(s, cx, cy, r - w * 0.5f, r + w * 0.5f, hex(0xfff6d8), 0.8f * (1 - q));
    }
  }
};

class BttfMedia : public Face {
 public:
  bool uses_sensors() const override { return false; }
  static constexpr int kN = 60, kTicks = 16;
  static constexpr float kKnobX = 104, kLampX = 696, kKnobY = 452;
  static constexpr float kMeterX = 317, kMeterY = 658, kMeterW = 166, kMeterH = 84;
  static constexpr float knob_psi(float f) { return -140.0f + 280.0f * f; }
  static void lay(const Geo &g, Blocks &b) {
    for (int i = 0; i < kN; i++) {
      const float a = 360.0f * ((float)i + 0.5f) / (float)kN;
      b.add_arc(g.X(kSpkX), g.Y(kSpkY), g.L(239), g.L(251), a - 1.8f, a + 1.8f, kLedRed.on);
    }
  }
  static void lay_ticks(const Geo &g, Blocks &b) {
    for (int i = 0; i < kTicks; i++) {
      const float a = knob_psi((float)i / (float)(kTicks - 1));
      b.add_arc(g.X(kKnobX), g.Y(kKnobY), g.L(47), g.L(55), a - 1.8f, a + 1.8f, hex(0xf1f3f4));
    }
  }
  /** Elapsed and length, each minutes and seconds. */
  static void lay(const Geo &g, Figures *t) {
    for (int i = 0; i < 4; i++) {
      const float cx = i < 2 ? 240 : 560;
      t[i].mid(g, cx + (i & 1 ? 37.0f : -37.0f), 658, 2, 19, 34, 4.5f, 6, i < 2 ? kLedGreen : kLedAmber);
    }
  }
  void paint(Canvas888 &c, const Geo &g) override {
    stainless(c, g.s);
    const float x = g.X(kSpkX), y = g.Y(kSpkY);
    disc(c, x, g.Y(kSpkY + 4), g.L(262), hex(0x3a4045));
    disc(c, x, y, g.L(261), hex(0xd5dadd));
    disc(c, x, y, g.L(257), kWindow);
    Blocks b;
    lay(g, b);
    Blocks::ghosts(c, b, [](int) { return kLedRed.off; });
    disc(c, x, y, g.L(233), hex(0x8f969c));
    disc(c, x, y, g.L(230), hex(0x33383c));
    for (int i = 0; i < 8; i++) {
      const float a = 22.5f + 45.0f * (float)i, sx = polar_x(x, g.L(219), a), sy = polar_y(y, g.L(219), a);
      disc(c, sx, sy, g.L(7.5f), hex(0x0b0c0d));
      disc(c, sx, sy, g.L(6), hex(0xb9bfc4));
      disc(c, sx, sy, g.L(2.6f), hex(0x2a2e32));
    }
    // The rubber surround, then the cap the cover sits in. The cone between them is alive.
    disc_shaded(c, x, y, g.L(207), [&](float px, float py) {
      const float t = vlen(px - x, py - y) / g.L(207);
      return t < 0.9f ? mix(hex(0x08090a), hex(0x3b3f44), clampf((t - 0.8f) * 10, 0, 1)) : mix(hex(0x3b3f44), hex(0x08090a), clampf((t - 0.9f) * 10, 0, 1));
    });
    disc(c, x, y, g.L(kCapR), hex(0x0a0b0c));
    disc(c, x, y, g.L(93), hex(0xc9ced2));
    disc(c, x, y, g.L(89), kWindow);
    flux_box(c, x, y, g.L(84), false);
    // Volume knob
    const float kx = g.X(kKnobX), ky = g.Y(kKnobY);
    Blocks ticks;
    lay_ticks(g, ticks);
    Blocks::ghosts(c, ticks, [](int) { return hex(0x3c4247); });
    disc(c, kx, g.Y(kKnobY + 3), g.L(40), hex(0x2a2e32));
    disc(c, kx, ky, g.L(40), hex(0x111315));
    for (int i = 0; i < 18; i++) tick(c, kx, ky, 20.0f * (float)i, g.L(34), g.L(40), g.L(3), hex(0x2c3034));
    disc(c, kx, ky, g.L(29), hex(0xb9bfc4));
    disc(c, kx, ky, g.L(27), hex(0x8f969c));
    tape(c, g, kKnobX, 514, "VOLUME", kRedTape, 26);
    // Overload lamp
    const float lx = g.X(kLampX);
    disc(c, lx, g.Y(kKnobY + 3), g.L(32), hex(0x3c4247));
    disc(c, lx, ky, g.L(32), hex(0xd5dadd));
    disc(c, lx, ky, g.L(27), hex(0x22262a));
    disc(c, lx, ky, g.L(24), hex(0x4a0d0a));
    disc(c, lx - g.L(8), ky - g.L(9), g.L(5), hex(0xffffff), 0.45f);
    tape(c, g, kLampX, 514, "OVERLOAD", kRedTape, 26);
    window(c, g, 165, 556, 470, 82);
    Figures t[4];
    lay(g, t);
    for (const Figures &f : t) window(c, g, f, 7);
    // Meter
    window(c, g, kMeterX, kMeterY, kMeterW, kMeterH);
    round_rect(c, g.X(kMeterX), g.Y(kMeterY), g.L(kMeterW), g.L(kMeterH), g.L(4), hex(0xf3e3b4));
    const float mx = g.X(kMeterX + kMeterW / 2), my = g.Y(kMeterY + kMeterH + 16);
    for (int i = 0; i <= 10; i++)
      tick(c, mx, my, -46.0f + 9.2f * (float)i, g.L(i % 5 ? 70 : 64), g.L(80), g.L(3), hex(i > 7 ? 0xc62218 : 0x221c12));
    arc_band(c, mx, my, g.L(81), g.L(87), 18, 48, hex(0xc62218), false);
    text(c, &elc_b_22, "OVERDRIVE", mx, g.Y(kMeterY + kMeterH - 20), Align::Center, hex(0x221c12));
  }
  void build(lv_obj_t *root, const Geo &g) override {
    root_ = root;
    cone_ = add<Cone>(root);
    cone_->place(g);
    flux_ = add<Flux>(root);  // runs in the cap while there is no cover
    flux_->place(g, kSpkX, kSpkY, 84);
    flux_->boxed = false;
    flux_->halo = 1.06f;  // the light stays in the cap
    art_.build(root, g.X(kSpkX), g.Y(kSpkY), g.L(176), g.L(88), kWindow, 0);
    bar_ = add<Blocks>(root);
    lay(g, *bar_);
    ticks_ = add<Blocks>(root);
    lay_ticks(g, *ticks_);
    knob_ = add<Needle>(root);
    knob_->style = NeedleStyle::Line;
    knob_->cx = g.X(kKnobX);
    knob_->cy = g.Y(kKnobY);
    knob_->tail = -g.L(8);
    knob_->len = g.L(35);
    knob_->w_base = knob_->w_tip = g.L(5);
    knob_->color = kLedRed.on;
    knob_->psi = knob_psi(0);
    lamp_ = add<Jewel>(root);
    lamp_->cx = g.X(kLampX);
    lamp_->cy = g.Y(kKnobY);
    lamp_->k = g.s;
    meter_ = add<MeterNeedle>(root);
    meter_->cx = g.X(kMeterX + kMeterW / 2);
    meter_->cy = g.Y(kMeterY + kMeterH + 16);
    meter_->k = g.s;
    Figures t[4];
    lay(g, t);
    for (int i = 0; i < 4; i++) {
      (t_[i] = add<Figures>(root))->like(t[i]);
      dots_[i] = rect(root, g.X((i < 2 ? 240.0f : 560.0f) - 3), g.Y(658 + 34 * (i & 1 ? 0.7f : 0.3f) - 3), g.L(6), g.L(6),
                      (i < 2 ? kLedGreen : kLedAmber).on, g.L(3));
    }
    title_ = line(root, g, &elc_bc_46, kLedGreen.on, 400, 581, 450);
    artist_ = line(root, g, &elc_b_28, kLedAmber.on, 400, 619, 450);
    under_ = line(root, g, &elc_b_22, kInk, 400, 763, 280);
    shock_ = add<Shock>(root);
    shock_->cx = g.X(kSpkX);
    shock_->cy = g.Y(kSpkY);
    shock_->k = g.s;
    flash_ = rect(root, g.X(0), g.Y(0), g.L(800), g.L(800), hex(0xfff6e0));
    show(flash_, false);
  }
  void update(const GaugeData &d, float dt) override {
    art_.update(d.media_connected ? d.art_px : nullptr, d.art_w, d.art_h, d.art_stride, d.art_id);
    if (art_.visible() == shown_) {
      shown_ = !shown_;
      show(flux_->obj, shown_);
    }
    if (shown_) flux_->run(dt);
    set_text(title_, media_title(d));
    set_text(artist_, media_artist(d));
    const bool t = d.media_connected && d.media_duration > 0;
    bar_->set(first_bits((int)(clampf(t ? d.media_elapsed / d.media_duration : radio_signal(d), 0, 1) * kN + 0.5f)));
    char b[8];
    for (int i = 0; i < 4; i++) {
      const int s = (int)fmaxf(0, i < 2 ? d.media_elapsed : d.media_duration);
      b[0] = 0;
      if (t) snprintf(b, sizeof(b), i & 1 ? "%02d" : "%d", i & 1 ? s % 60 : LV_MIN(s / 60, 99));
      t_[i]->set(b);
      show(dots_[i], t);
    }
    set_text(under_, !t && d.media_connected && d.media_detail ? d.media_detail : "");
    play(d, dt);
  }

 private:
  static constexpr float kBlast = 1.15f;  // seconds the whole screen moves; the lamp and the meter stay up for longer
  /** The knob, and all that moves with the sound. */
  void play(const GaugeData &d, float dt) {
    const float vol = clampf((float)d.media_volume / (float)kAmpMax, 0, 1);
    knob_->set(knob_psi(knob_v_.step(vol, dt, 14)));
    ticks_->set(first_bits(d.media_volume > 0 ? 1 + (int)(vol * (float)(kTicks - 1) + 0.01f) : 0));
    // Turned up to the knob's end: it blows, once. Only a turn seen here counts, and it has to come well down again first.
    if (d.media_volume >= 0) {
      if (d.media_volume <= kAmpRearm) armed_ = true;
      if (d.media_volume >= kAmpMax) {
        if (armed_) blast_ = 0;
        armed_ = false;
      }
    }
    const float low = (float)d.media_level[0] / 10, top = (float)LV_MAX(d.media_level[0], LV_MAX(d.media_level[1], d.media_level[2])) / 10;
    const float bass = bass_.step(low, dt, low > bass_.v ? 40 : 14);
    float loud = loud_.step(top * lerpf(0.35f, 1, vol), dt, top > loud_.v ? 18 : 5);
    float lit = clampf((loud - 0.82f) * 8, 0, 1), scale = 1 + 0.07f * bass * lerpf(0.5f, 1, vol);
    if (blast_ >= 0) {
      blast_ += dt;
      scale += 0.14f * expf(-5 * blast_) * cosf(blast_ * 24);
      if (blast_ < 1.6f) {
        loud = loud_.v = 1.04f + 0.02f * sinf(blast_ * 70) * expf(-2 * blast_);
        lit = 1;
      }
      quake();
      if (blast_ > 2) blast_ = -1;
    }
    cone_->set(fminf(scale, 1.14f));
    meter_->set(-46 + 92 * fminf(loud, 1.06f));
    lamp_->set(lit);
  }
  void quake() {
    const bool on = blast_ < kBlast;
    if (!on && !quaking_) return;
    quaking_ = on;
    const float a = on ? 11 * expf(-4.5f * blast_) : 0;
    lv_obj_set_pos(root_, (lv_coord_t)lroundf(a * sinf(blast_ * 71)), (lv_coord_t)lroundf(a * cosf(blast_ * 57)));
    shock_->t = on ? blast_ : -1;
    const float f = 0.4f * (1 - blast_ / 0.45f);
    if (f > 0) lv_obj_set_style_bg_opa(flash_, (lv_opa_t)(f * 255), 0);
    show(flash_, f > 0);
    lv_obj_invalidate(root_);
  }
  lv_obj_t *root_ = nullptr, *flash_ = nullptr;
  Cone *cone_ = nullptr;
  Blocks *bar_ = nullptr, *ticks_ = nullptr;
  Needle *knob_ = nullptr;
  Jewel *lamp_ = nullptr;
  MeterNeedle *meter_ = nullptr;
  Shock *shock_ = nullptr;
  Figures *t_[4] = {};
  Flux *flux_ = nullptr;
  bool shown_ = true;  // the flux tubes
  lv_obj_t *dots_[4] = {};
  ArtDisc art_;
  lv_obj_t *title_ = nullptr, *artist_ = nullptr, *under_ = nullptr;
  Smooth knob_v_, bass_, loud_;
  float blast_ = -1;  // seconds since it blew, < 0 = not
  bool armed_ = false, quaking_ = false;
};

// ---------------------------------------------------------------- right display

class BttfRight : public Face {
 public:
  static constexpr float kW = 236, kH = 176, kR = 112;
  static float mid_x(int i) { return i & 1 ? 538 : 262; }
  static float mid_y(int i) { return i < 2 ? 264 : 500; }
  static float foot(int i) { return mid_y(i) + kH * 0.5f - 34; }  // where the needle turns
  static float psi(float u) { return -52.0f + 104.0f * clampf(u, 0, 1); }
  void paint(Canvas888 &c, const Geo &g) override {
    static const char *const kNames[4] = {"MR. FUSION", "TEMP", "OIL", "AMP"};  // the fuel goes in the Mr. Fusion
    static const char *const kEnds[4][2] = {{"E", "F"}, {"100", "260"}, {"0", "60"}, {"-", "+"}};
    static constexpr float kRed[4][2] = {{0, 0.12f}, {0.8125f, 1}, {0, 0.133f}, {0, 0.35f}};
    const Rgb ink = hex(0x1a1c1e);
    stainless(c, g.s);
    for (int i = 0; i < 4; i++) {
      const float cx = mid_x(i), x = cx - kW * 0.5f, y = mid_y(i) - kH * 0.5f, py = foot(i);
      round_rect(c, g.X(x - 4), g.Y(y - 2), g.L(kW + 8), g.L(kH + 10), g.L(12), Rgb{0, 0, 0}, 0.4f);
      round_rect(c, g.X(x - 2), g.Y(y - 2), g.L(kW + 4), g.L(kH + 4), g.L(12), hex(0x3b4146));
      round_rect(c, g.X(x), g.Y(y), g.L(kW), g.L(kH), g.L(10), hex(0x141618));
      round_rect(c, g.X(x + 10), g.Y(y + 10), g.L(kW - 20), g.L(kH - 58), g.L(5), hex(0xf3ead0));
      arc_band(c, g.X(cx), g.Y(py), g.L(kR - 1.5f), g.L(kR + 1.5f), -52, 52, ink, false);
      arc_band(c, g.X(cx), g.Y(py), g.L(kR + 1), g.L(kR + 13), psi(kRed[i][0]), psi(kRed[i][1]), hex(0xd22a20), false);
      for (int j = 0; j <= 10; j++) {
        const bool big = j % 5 == 0;
        tick(c, g.X(cx), g.Y(py), psi((float)j / 10), g.L(kR - (big ? 14 : 8)), g.L(kR), g.L(big ? 3.5f : 2), ink);
      }
      for (int e = 0; e < 2; e++) {
        text(c, e + i == 3 || i == 3 ? &elc_b_22 : &elc_sm_16, kEnds[i][e], polar_x(g.X(cx), g.L(kR - 30), psi((float)e)),
             polar_y(g.Y(py), g.L(kR - 30), psi((float)e)), Align::Center, ink);
      }
      round_rect(c, g.X(x + 10), g.Y(y + kH - 46), g.L(kW - 20), g.L(38), g.L(3), kWindow);
      tape(c, g, cx, y + kH + 12, kNames[i], kRedTape, 27);
    }
    window(c, g, 216, 86, 368, 60);
    static const char *const kLamps[3] = {"GEN", "OIL", "HOT"};
    for (int i = 0; i < 3; i++) {
      const float x = 310 + 90 * (float)i;
      disc(c, g.X(x), g.Y(668), g.L(15), hex(0x3b4146));
      disc(c, g.X(x), g.Y(668), g.L(12), hex(0x3a0d0a));
      on_steel(c, g, &elc_b_22, kLamps[i], x, 702);
    }
  }
  void build(lv_obj_t *root, const Geo &g) override {
    for (int i = 0; i < 4; i++) {
      Needle *n = n_[i] = add<Needle>(root);
      n->cx = g.X(mid_x(i));
      n->cy = g.Y(foot(i));
      n->style = NeedleStyle::Pointer;
      n->r_start = g.L(30);
      n->len = g.L(kR + 2);
      n->w_base = g.L(7);
      n->w_tip = g.L(3);
      n->color = hex(0xb01712);
      n->psi = psi(0);
      v_[i] = line(root, g, &elc_bc_34, kLedAmber.on, mid_x(i), mid_y(i) + kH * 0.5f - 27, 200);
    }
    for (int i = 0; i < 3; i++) lamp_[i] = rect(root, g.X(298 + 90 * (float)i), g.Y(656), g.L(24), g.L(24), kLedRed.on, g.L(12));
    say_ = line(root, g, &elc_bc_34, kLedGreen.on, 400, 116, 360);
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
    static const char *const kFmt[4] = {"%d%%", "%d\xC2\xB0", "%d", "%+d"};
    for (int i = 0; i < 4; i++) {
      n_[i]->set(psi(u[i]));
      char b[16] = "--";
      if (f) snprintf(b, sizeof(b), kFmt[i], LV_CLAMP(-999, val[i], 999));
      set_text(v_[i], b);
      set_color(v_[i], (bad[i] ? kLedRed : kLedAmber).on);
    }
    show(lamp_[0], gen);
    show(lamp_[1], low_oil);
    show(lamp_[2], hot);
    const bool any = low_oil || hot || gen || low_fuel;
    set_text(say_, !f ? "" : low_oil ? "LOW OIL PRESSURE" : hot ? "OVERHEATING" : gen ? "NOT CHARGING" : low_fuel ? "LOW FUEL"
                   : d.charging < 0 ? "KEY OFF" : "ALL SYSTEMS OK");
    set_color(say_, (any ? kLedRed : kLedGreen).on);
  }

 private:
  Needle *n_[4] = {};
  lv_obj_t *v_[4] = {}, *lamp_[3] = {}, *say_ = nullptr;
  Smooth s_[4];
};

}  // namespace

Face *make_bttf(GaugeFace f) {
  switch (f) {
    case GaugeFace::Speedo:
      return new BttfSpeedo();
    case GaugeFace::Tach:
      return new BttfTach();
    case GaugeFace::Clock:
      return new BttfClock();
    case GaugeFace::Econ:
      return new BttfEcon();
    case GaugeFace::Media:
      return new BttfMedia();
    case GaugeFace::Right:
    default:
      return new BttfRight();
  }
}

}  // namespace gauge
