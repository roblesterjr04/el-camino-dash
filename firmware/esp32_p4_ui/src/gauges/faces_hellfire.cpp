// Hellfire theme: a 1990s shooter's status bar in speckled steel. Chunky red numerals, rings of lava blocks, keycard
// warning lamps, and a driver who takes the damage when the engine does. All original pixel art, drawn in code on the
// 160×160 cell canvas of pixel.h; every coordinate in this file is in cells.
// The painter runs per pixel: always build it optimised, even in -Os firmware builds.
#pragma GCC optimize("O3", "fast-math")

#include <stdio.h>
#include <string.h>

#include <initializer_list>

#include "face.h"
#include "pixel.h"

namespace gauge {

namespace {

constexpr float kMid = 79.5f;  // centre of the face
constexpr uint32_t kPit = 0x120e0b, kRim = 0x231f1a, kLow = 0x1d1915, kEdge = 0x7a7060;
constexpr uint32_t kBone = 0xe9dfc8, kDimBone = 0xc9bda3, kGold = 0xf2c230, kHotGold = 0xffd84a;
constexpr uint32_t kGroove = 0x0c0908, kColdBlock = 0x33231a, kRedBlock = 0x6b1410;

constexpr PixelRamp kRed = {0xff8a5c, 0xe0261a, 0xb8140e, 0x7a0a08};
constexpr PixelRamp kAlarm = {0xfff2b8, 0xffc83a, 0xf08a1a, 0x8a3a08};
constexpr PixelRamp kToxic = {0xd6ff8a, 0x7fce33, 0x57a322, 0x2c5c10};

// ---------------------------------------------------------------- fixed parts

/** The round pit inside the ring of blocks, with its bevelled edge. */
void pit(PixelCanvas &c) {
  for (int y = 0; y < kCells; y++) {
    for (int x = 0; x < kCells; x++) {
      const float dx = (float)x - kMid, dy = (float)y - kMid, r = vlen(dx, dy);
      if (r < 61.0f) c.set(x, y, px565(kPit));
      else if (r < 62.3f) c.set(x, y, px565(dy < dx ? kLow : kEdge));
    }
  }
}

/**
 * Ring of n blocks from psi0 over `sweep` degrees. color(i) is block i's colour, or kSkip to leave it as it is.
 * `groove` paints the channel around the blocks too (the fixed picture).
 */
constexpr uint32_t kSkip = 0xFFFFFFFF;
template <class F>
void blocks(PixelCanvas &c, int n, float psi0, float sweep, bool groove, F &&color) {
  for (int y = 0; y < kCells; y++) {
    for (int x = 0; x < kCells; x++) {
      const float dx = (float)x - kMid, dy = (float)y - kMid, r2 = dx * dx + dy * dy;
      if (r2 < 63.5f * 63.5f || r2 > 75.5f * 75.5f) continue;
      const float r = sqrtf(r2), px_deg = 57.29578f / r;  // degrees one cell covers here
      float a = fast_atan2(dx, -dy) * 57.29578f - psi0;
      if (sweep >= 360.0f && a < 0) a += 360.0f;
      if (a < -1.5f || a > sweep + 1.5f) continue;
      if (groove) c.set(x, y, px565(kGroove));
      const float step = sweep / (float)n;
      const int i = (int)floorf(a / step);
      if (i < 0 || i >= n || r < 64.5f || r > 74.6f) continue;
      const float in = a - (float)i * step, gap = px_deg * (sweep >= 360.0f ? 0.55f : 0.8f);
      if (in < gap || in > step - gap) continue;
      const uint32_t b = color(i);
      if (b == kSkip) continue;
      c.set(x, y, px565(r > 72.6f ? px_mix(b, 0xffffff, 0.27f) : (r < 66.5f ? px_mix(b, 0x000000, 0.3f) : b)));
    }
  }
}

constexpr int kBlocks = 24;

/** Dial with 24 unlit blocks over 260° and labels inside them. Blocks from `red_from` on are red. */
void dial(PixelCanvas &c, const char *const *labels, int count, int red_from, uint32_t cold = kColdBlock) {
  steel(c, 3);
  pit(c);
  blocks(c, kBlocks, -130, 260, true, [&](int i) { return i >= red_from ? kRedBlock : cold; });
  for (int i = 0; i < count; i++) {
    const float psi = -130.0f + 260.0f * (float)i / (float)(count - 1);
    const bool red = red_from < kBlocks && i * kBlocks >= red_from * (count - 1);
    c.text(polar_x(80, 53, psi), (int)lroundf(polar_y(80, 53, psi) - 3.5f), labels[i], red ? 0xff5a3c : kDimBone);
  }
  rivet(c, 37, 135);
  rivet(c, 123, 135);
}

uint32_t lava(int i, int red_from) {
  const float t = (float)i / kBlocks;
  if (i >= red_from) return 0xffeeb0;
  return t < 0.2f ? 0xb3170f : (t < 0.4f ? 0xd9330f : (t < 0.62f ? 0xf06a12 : 0xf9a51c));
}

/** Blocks lit for a 0..1 reading: a block lights when the reading passes its middle. */
int lit_blocks(float frac) { return (int)(clampf(frac, 0, 1) * kBlocks + 0.5f); }

/** Straight bar of n small blocks. */
void bar(PixelCanvas &c, int x, int y, int n, int h, float frac, uint32_t on, uint32_t off, bool heat = false) {
  for (int i = 0; i < n; i++) {
    const float t = (float)i / (float)n;
    uint32_t b = off;
    if (((float)i + 0.5f) / (float)n < frac) b = !heat ? on : (t < 0.15f ? 0xb3170f : (t < 0.3f ? 0xd9330f : (t < 0.6f ? 0xf06a12 : 0xf9a51c)));
    c.rect(x + i * 6, y, 5, h, b);
    c.rect(x + i * 6, y, 5, 1, px_mix(b, 0xffffff, 0.27f));
    if (h > 6) c.rect(x + i * 6, y + h - 1, 5, 1, px_mix(b, 0x000000, 0.35f));
  }
}

// ---------------------------------------------------------------- face base

/** Fingerprint of everything a face shows: the live picture is only redrawn when it changes. */
struct Sig {
  uint32_t h = 2166136261u;
  void add(uint32_t v) {
    for (int i = 0; i < 4; i++, v >>= 8) h = (h ^ (v & 0xFF)) * 16777619u;
  }
  void add(const char *s) {
    for (; s && *s; s++) h = (h ^ (uint8_t)*s) * 16777619u;
    add((uint32_t)0);
  }
};

class HellfireFace : public Face {
 public:
  ~HellfireFace() override { lv_mem_free(base_.b); }
  void paint(Canvas888 &c, const Geo &g) override {
    if (make_base()) PixelLayer::paint(c, g, base_.b);
  }
  void build(lv_obj_t *root, const Geo &g) override {
    if (!make_base()) return;
    PixelLayer *l = add<PixelLayer>(root);
    if (l->begin(g, base_.b)) layer_ = l;
  }
  void update(const GaugeData &d, float dt) override {
    if (!layer_) return;
    Sig s;
    sense(d, dt, s);
    if (drawn_ && s.h == sig_) return;
    drawn_ = true;
    sig_ = s.h;
    PixelCanvas c = layer_->next();
    live(c, d);
    layer_->commit();
  }

 protected:
  /** The fixed picture. */
  virtual void fixed(PixelCanvas &c) = 0;
  /** Work out what to show and add all of it to the fingerprint. */
  virtual void sense(const GaugeData &d, float dt, Sig &s) = 0;
  /** Draw it. */
  virtual void live(PixelCanvas &c, const GaugeData &d) = 0;

 private:
  bool make_base() {
    if (base_.b) return true;
    base_.b = (uint16_t *)lv_mem_alloc((size_t)kCells * kCells * sizeof(uint16_t));
    if (!base_.b) return false;
    fixed(base_);
    return true;
  }
  PixelCanvas base_;
  PixelLayer *layer_ = nullptr;
  uint32_t sig_ = 0;
  bool drawn_ = false;
};

/** Takes a first line of at most `max` cells off `t`, at a space when there is one; the rest is shortened to fit too. */
PixelText split(PixelText &t, int max) {
  PixelText a = t;
  size_t cut = 0, hard = 0;
  for (size_t i = 1; t.s[i]; i++) {
    a.s[i] = 0;
    const bool fits = a.width() <= max;
    a.s[i] = t.s[i];
    if (!fits) break;
    hard = i;
    if (t.s[i] == ' ') cut = i;
  }
  if (!cut) cut = hard;
  a.s[cut] = 0;
  const char *rest = t.s + cut + (t.s[cut] == ' ');
  memmove(t.s, rest, strlen(rest) + 1);
  t.fit(max);
  return a;
}

int clampi(int v, int lo, int hi) { return v < lo ? lo : (v > hi ? hi : v); }

// ---------------------------------------------------------------- speedometer

class HellfireSpeedo : public HellfireFace {
 protected:
  void fixed(PixelCanvas &c) override {
    static const char *const kL[] = {"0", "20", "40", "60", "80", "100", "120"};
    dial(c, kL, 7, kBlocks);
    c.text(80, 98, "MPH", kDimBone);
  }
  void sense(const GaugeData &d, float dt, Sig &s) override {
    lit_ = lit_blocks(mph_.step(d.fresh ? d.mph : 0, dt, 8.0f) / 120.0f);
    snprintf(speed_, sizeof(speed_), "%d", d.fresh ? clampi((int)(d.mph + 0.5f), 0, 999) : 0);
    banner_ = d.banner && d.banner[0];
    if (banner_) snprintf(odo_, sizeof(odo_), "%s", d.banner);
    else if (d.odo_valid) snprintf(odo_, sizeof(odo_), "%.1f", (double)d.odo_mi);
    else snprintf(odo_, sizeof(odo_), "-----.-");
    s.add((uint32_t)lit_);
    s.add(speed_);
    s.add((uint32_t)banner_);
    s.add(odo_);
  }
  void live(PixelCanvas &c, const GaugeData &) override {
    blocks(c, kBlocks, -130, 260, false, [&](int i) { return i < lit_ ? lava(i, kBlocks) : kSkip; });
    c.number(80, 64, speed_, 3, kRed);
    PixelText t(odo_);
    if (!banner_) {
      recess(c, 54, 128, 52, 13);
      c.text(80, 131, t.s, kGold);
      c.text(80, 145, "ODO", kBone, kLow);
      return;
    }
    if (t.width() <= 76) {
      const int w = LV_MAX(52, t.width() + 6);
      recess(c, 80 - w / 2, 128, w, 13, 0x3a0906);
      c.text(80, 131, t.s, kHotGold);
      return;
    }
    const PixelText first = split(t, 76);
    recess(c, 39, 121, 82, 22, 0x3a0906);
    c.text(80, 124, first.s, kHotGold);
    c.text(80, 133, t.s, kHotGold);
  }

 private:
  Smooth mph_;
  int lit_ = 0;
  bool banner_ = false;
  char speed_[8] = "", odo_[96] = "";
};

// ---------------------------------------------------------------- tachometer

class HellfireTach : public HellfireFace {
 protected:
  static constexpr int kRedline = 20;  // block of 5000 rpm
  void fixed(PixelCanvas &c) override {
    static const char *const kL[] = {"0", "1", "2", "3", "4", "5", "6"};
    dial(c, kL, 7, kRedline);
    c.text(80, 99, "RPM", kDimBone);
    recess(c, 47, 120, 31, 22);
    recess(c, 83, 120, 31, 22);
    c.text(62.5f, 122, "TEMP", kDimBone);
    c.text(98.5f, 122, "AMP", kDimBone);
  }
  void sense(const GaugeData &d, float dt, Sig &s) override {
    const bool f = d.fresh;
    const float v = rpm_s_.step(f ? d.rpm : 0, dt, 10.0f);
    lit_ = lit_blocks(v / 6000.0f);
    over_ = v > 5000.0f;
    head_ = -1;
    if (d.heading_valid) head_ = (int)(d.heading_deg * 24.0f / 45.0f + 0.5f) % 192;
    hot_ = f && d.coolant_f > 230;
    nochg_ = f && d.charging == 0;
    snprintf(rpm_, sizeof(rpm_), "%d", f ? clampi((int)d.rpm, 0, 9999) : 0);
    if (f) {
      snprintf(temp_, sizeof(temp_), "%d", clampi((int)d.coolant_f, -99, 999));
      snprintf(amp_, sizeof(amp_), "%+d", clampi((int)d.amp, -999, 999));
    } else {
      strcpy(temp_, "--");
      strcpy(amp_, "--");
    }
    s.add((uint32_t)(lit_ | (over_ << 8) | (hot_ << 9) | (nochg_ << 10) | ((uint32_t)(head_ + 1) << 16)));
    s.add(rpm_);
    s.add(temp_);
    s.add(amp_);
  }
  void live(PixelCanvas &c, const GaugeData &) override {
    blocks(c, kBlocks, -130, 260, false, [&](int i) { return i < lit_ ? lava(i, kRedline) : kSkip; });
    compass(c);
    c.number(80, 66, rpm_, 3, over_ ? kAlarm : kRed);
    c.text(62.5f, 132, temp_, hot_ ? 0xff5a3c : kGold);
    c.text(98.5f, 132, amp_, nochg_ ? 0xff5a3c : kGold);
  }

 private:
  /** The heading as a strip of tape that slides past the red mark: 24 cells to every 45 degrees. */
  void compass(PixelCanvas &c) {
    constexpr int kX0 = 51, kW = 58, kY = 45;
    recess(c, kX0, kY, kW, 14);
    if (head_ < 0) {
      c.text(80, kY + 4, "--", 0x8a7d68);
      return;
    }
    static const char *const kNames[8] = {"N", "NE", "E", "SE", "S", "SW", "W", "NW"};
    for (int t = 0; t < 24; t++) {  // a tick every 15 degrees, none under the names
      const int x = 80 + offset(t * 8);
      if (t % 3 && x > kX0 + 1 && x < kX0 + kW - 2) c.rect(x, kY + 10, 1, 2, 0x5a5144);
    }
    for (int i = 0; i < 8; i++) {
      const int off = offset(i * 24), half = (int)strlen(kNames[i]) * 3;
      if (80 + off - half < kX0 + 2 || 80 + off + half > kX0 + kW - 2) continue;
      c.text(80.0f + (float)off, kY + 5, kNames[i], off > -12 && off <= 12 ? kHotGold : 0x8a7d68);
    }
    c.rect(78, kY, 5, 1, 0xff3524);
    c.rect(79, kY + 1, 3, 1, 0xff3524);
    c.rect(80, kY + 2, 1, 1, 0xff3524);
  }
  /** Cells from the mark to a place on the tape (192 cells around), the short way. */
  int offset(int at) const { return (at - head_ + 192 + 96) % 192 - 96; }

  Smooth rpm_s_;
  int lit_ = 0, head_ = -1;
  bool over_ = false, hot_ = false, nochg_ = false;
  char rpm_[8] = "", temp_[8] = "", amp_[8] = "";
};

// ---------------------------------------------------------------- clock

class HellfireClock : public HellfireFace {
 public:
  bool uses_sensors() const override { return false; }

 protected:
  void fixed(PixelCanvas &c) override {
    steel(c, 3);
    pit(c);
    // A burning sky over the mountains, in five dithered bands.
    static const uint32_t kSky[5] = {kPit, 0x2a0d08, 0x4a130a, 0x741d0b, 0xa8330f};
    static const uint8_t kPeak[10][2] = {{18, 119}, {32, 108}, {44, 117}, {58, 104}, {70, 114},
                                         {86, 101}, {100, 115}, {114, 106}, {128, 113}, {144, 120}};
    for (int x = 18; x < 144; x++) {
      int p = 0;
      while (x > kPeak[p + 1][0]) p++;
      const float ridge = lerpf(kPeak[p][1], kPeak[p + 1][1], (float)(x - kPeak[p][0]) / (float)(kPeak[p + 1][0] - kPeak[p][0]));
      for (int y = 84; y < 141; y++) {
        const float dx = (float)x - kMid, dy = (float)y - kMid;
        if (dx * dx + dy * dy >= 61.0f * 61.0f) continue;
        const int band = clampi((int)floorf((float)(y - 84) / 7.5f + (float)((x + y) & 1) * 0.5f), 0, 4);
        uint32_t col = kSky[band];
        if ((float)y >= ridge) col = (float)y > ridge + 3.0f ? 0x1d100b : 0x3a1a10;
        if (y >= 124) col = 0x0c0807;
        c.set(x, y, px565(col));
      }
    }
    car(c);
    blocks(c, 60, 0, 360, true, [](int i) { return i % 5 == 0 ? 0x5a4030u : kColdBlock; });
  }
  void sense(const GaugeData &d, float, Sig &s) override {
    sec_ = clampi((int)d.second, 0, 59);
    snprintf(time_, sizeof(time_), "%d:%02d", hour12(d.hour), d.minute);
    pm_ = d.hour >= 12;
    s.add((uint32_t)(sec_ | (pm_ << 8) | (d.time_valid << 9)));
    s.add(time_);
    s.add(d.date_text);
    s.add(d.place_text);
  }
  void live(PixelCanvas &c, const GaugeData &d) override {
    blocks(c, 60, 0, 360, false, [&](int i) { return i < sec_ ? (i % 5 == 0 ? 0xf9a51cu : 0xd9330fu) : kSkip; });
    PixelText place(d.place_text), date(d.time_valid ? d.date_text : "No time source");
    place.fit(62);
    date.fit(86);
    c.text(80, 27, place.s, kDimBone);
    c.text(80, 38, date.s, d.time_valid ? kBone : 0xff5a3c);
    c.number(80, 53, time_, 3, kRed);
    c.text(80, 88, pm_ ? "PM" : "AM", kHotGold);
  }

 private:
  /** The car, parked in front of the mountains. */
  static void car(PixelCanvas &c) {
    c.rect(58, 127, 45, 5, 0x8d1d14);
    c.rect(58, 127, 45, 1, 0xd9432c);
    c.rect(70, 122, 14, 5, 0x8d1d14);
    c.rect(71, 123, 5, 4, 0x7fa0a8);
    c.rect(77, 123, 6, 4, 0x4d6a72);
    c.rect(70, 122, 13, 1, 0xd9432c);
    c.rect(84, 125, 3, 2, 0x8d1d14);
    c.rect(56, 130, 2, 2, 0xb8ac94);
    c.rect(103, 130, 2, 2, 0xb8ac94);
    c.rect(58, 128, 2, 2, 0xffe49a);
    c.rect(101, 128, 2, 2, 0xff3524);
    for (int x : {64, 92}) {
      c.rect(x, 129, 7, 6, 0x050404);
      c.rect(x + 2, 131, 3, 2, 0xb8ac94);
    }
  }
  int sec_ = 0;
  bool pm_ = false;
  char time_[8] = "";
};

// ---------------------------------------------------------------- media

/**
 * Album covers take the colours a shooter of 1993 had: 256-colour VGA, one palette for the whole game, so nothing
 * exists outside these ramps. Mostly reds, browns, greys and greens; cyan and violet have to settle for a neighbour.
 */
class VgaPalette {
 public:
  VgaPalette() {
    struct Ramp {
      uint8_t n;
      uint32_t from, to;
    };
    static constexpr Ramp kRamps[] = {
        {32, 0xf4f4f4, 0x000000},                           // greys
        {16, 0xffbcb4, 0xff1e1e}, {28, 0xf41a1a, 0x2c0000},  // reds
        {24, 0xffe8d8, 0xb87848}, {24, 0xb07040, 0x1c0c04},  // skin and tan, down to brown
        {20, 0xc0a488, 0x2c2014},                            // brown stone
        {16, 0xa09878, 0x24200f},                            // olive drab
        {20, 0x78ff70, 0x0c1c08},                            // slime green
        {14, 0xffd8a8, 0xff7a18}, {16, 0xf07010, 0x5a1c00},  // orange
        {14, 0xffffc8, 0xffe030}, {10, 0xe8b820, 0x6a4808},  // yellow and gold
        {12, 0xdcdcff, 0x3838ff}, {8, 0x2c2ce8, 0x00003c},   // blue
        {2, 0xff00ff, 0x780078},                             // a lone magenta pair
    };
    for (const Ramp &k : kRamps) {
      for (int i = 0; i < k.n; i++) {
        const int d = k.n - 1;
        for (int c = 0; c < 3; c++) {
          const int a = (int)((k.from >> (16 - 8 * c)) & 255), b = (int)((k.to >> (16 - 8 * c)) & 255);
          rgb_[n_][c] = (uint8_t)(a + (b - a) * i / d);
        }
        n_++;
      }
    }
  }
  /** Nearest palette colour, 0..255 a channel, as RGB565. */
  uint16_t nearest(int r, int g, int b) const {
    int best = 1 << 30, at = 0;
    for (int i = 0; i < n_; i++) {  // weighted as the eye sees differences: green most, blue least
      const int dr = r - rgb_[i][0], dg = g - rgb_[i][1], db = b - rgb_[i][2];
      const int d = 3 * dr * dr + 4 * dg * dg + 2 * db * db;
      if (d < best) {
        best = d;
        at = i;
      }
    }
    return px565((uint32_t)rgb_[at][0] << 16 | (uint32_t)rgb_[at][1] << 8 | rgb_[at][2]);
  }

 private:
  uint8_t rgb_[256][3];
  int n_ = 0;
};

class HellfireMedia : public HellfireFace {
 public:
  bool uses_sensors() const override { return false; }

 protected:
  static constexpr int kArt = 44;  // album cover, in cells
  void fixed(PixelCanvas &c) override {
    steel(c, 8);
    recess(c, 14, 72, 132, 36);
    recess(c, 22, 113, 116, 12);
    recess(c, 43, 131, 74, 13);
    rivet(c, 30, 52);
    rivet(c, 130, 52);
    rivet(c, 34, 136);
    rivet(c, 126, 136);
  }
  void sense(const GaugeData &d, float, Sig &s) override {
    track_ = d.media_connected && d.media_duration > 0;
    lit_ = track_ ? (int)(clampf(d.media_elapsed / d.media_duration, 0, 1) * 19.0f + 0.5f) : 0;
    signal_ = (int)(radio_signal(d) * 5.0f + 0.5f);
    line_[0] = 0;
    if (track_) {
      char e[12], u[12];
      fmt_mmss(e, sizeof(e), d.media_elapsed);
      fmt_mmss(u, sizeof(u), d.media_duration);
      snprintf(line_, sizeof(line_), "%s / %s", e, u);
    } else if (d.media_connected && d.media_detail) {
      snprintf(line_, sizeof(line_), "%s", d.media_detail);
    }
    art_ = d.media_connected && d.art_px && d.art_w > 0 && d.art_h > 0;
    if (art_ && (!have_art_ || art_id_ != d.art_id)) shrink(d);
    s.add((uint32_t)(lit_ | (signal_ << 8) | (track_ << 16) | (art_ << 17) | (d.media_radio << 18) | (d.media_connected << 19)));
    s.add(art_ ? art_id_ : (uint32_t)0);
    s.add(line_);
    s.add(media_title(d));
    s.add(media_artist(d));
  }
  void live(PixelCanvas &c, const GaugeData &d) override {
    const bool radio = d.media_connected && d.media_radio;
    c.text(80, 11, radio ? "RADIO" : (d.media_connected ? "NOW PLAYING" : "MEDIA"), kBone, kLow);
    if (art_) {
      recess(c, 80 - kArt / 2, 22, kArt, kArt);
      for (int y = 0; y < kArt; y++) {
        for (int x = 0; x < kArt; x++) c.set(80 - kArt / 2 + x, 22 + y, cover_[y * kArt + x]);
      }
    } else {
      recess(c, 47, 23, 66, 43, 0x1a1411);
      if (radio) receiver(c, signal_);
      else cassette(c);
    }
    title(c, media_title(d));
    PixelText artist(media_artist(d));
    artist.fit(128);
    c.text(80, 97, artist.s, kDimBone);
    if (radio) {  // the detail needs the long plate; the signal is five blocks on the short one
      PixelText t(line_);
      if (t.width() > 112 && strncmp(t.s, "PRESET ", 7) == 0) memmove(t.s + 1, t.s + 7, strlen(t.s + 7) + 1);
      t.fit(112);
      c.text(80, 115, t.s, kGold);
      bar(c, 66, 134, 5, 7, (float)signal_ / 5.0f, 0x7fce33, 0x1f2a17);
    } else {
      bar(c, 23, 115, 19, 8, (float)lit_ / 19.0f, 0, kColdBlock, true);
      c.text(80, 134, line_, kGold);
    }
  }

 private:
  /** Double size when it fits, else one line, else two. */
  static void title(PixelCanvas &c, const char *s) {
    PixelText t(s);
    if (t.width() * 2 <= 128) {
      c.text(80, 77, t.s, kHotGold, 0x000000, 2);
      return;
    }
    if (t.width() <= 128) {
      c.text(80, 81, t.s, kHotGold);
      return;
    }
    const PixelText first = split(t, 128);
    c.text(80, 75, first.s, kHotGold);
    c.text(80, 85, t.s, kHotGold);
  }

  static void cassette(PixelCanvas &c) {
    auto R = [&](int x, int y, int w, int h, uint32_t col) { c.rect(48 + x, 24 + y, w, h, col); };
    R(2, 2, 60, 37, 0x000000);
    R(3, 3, 58, 35, 0x34302c);
    R(3, 3, 58, 1, 0x6b645a);
    R(3, 3, 1, 35, 0x6b645a);
    R(3, 37, 58, 1, 0x1a1715);
    R(7, 6, 50, 23, 0xe8dcc0);
    R(7, 6, 50, 4, 0xa3201a);
    R(7, 11, 50, 2, 0xe0701a);
    R(7, 14, 50, 1, 0xf2b530);
    R(16, 16, 32, 10, 0x171310);
    R(24, 17, 16, 8, 0x4a3325);
    R(24, 17, 9, 8, 0x2a1b12);
    for (int x : {17, 39}) {  // reels
      R(x, 17, 8, 8, 0xe8dcc0);
      R(x + 1, 18, 6, 6, 0x2a2521);
      R(x + 3, 17, 2, 2, 0xe8dcc0);
      R(x + 3, 23, 2, 2, 0xe8dcc0);
      R(x, 20, 2, 2, 0xe8dcc0);
      R(x + 6, 20, 2, 2, 0xe8dcc0);
    }
    R(14, 31, 36, 7, 0x24201d);
    for (int x : {19, 31, 43}) R(x, 33, 2, 2, 0x0a0807);
    for (int x : {4, 58}) {
      R(x, 4, 2, 2, 0x8d8270);
      R(x, 35, 2, 2, 0x8d8270);
    }
  }

  /** A portable radio: lit dial, speaker, and waves off the antenna for the signal. */
  static void receiver(PixelCanvas &c, int signal) {
    auto R = [&](int x, int y, int w, int h, uint32_t col) { c.rect(48 + x, 24 + y, w, h, col); };
    for (int i = 0; i < 9; i++) R(46 + i, 13 - i, 2, 1, 0xb8ac94);  // antenna
    R(6, 13, 52, 26, 0x000000);
    R(7, 14, 50, 24, 0xa3201a);
    R(7, 14, 50, 1, 0xd9432c);
    R(7, 14, 1, 24, 0xd9432c);
    R(7, 37, 50, 1, 0x741310);
    R(10, 17, 18, 18, 0x171310);
    for (int y = 0; y < 8; y++) {
      for (int x = 0; x < 8; x++) R(11 + x * 2 + (y & 1), 18 + y * 2, 1, 1, 0x8d8270);
    }
    R(31, 17, 23, 9, 0x171310);
    R(32, 18, 21, 7, signal > 0 ? 0xf9a51c : 0x4a3325);
    for (int x = 34; x < 52; x += 3) R(x, 18, 1, 3, 0x5a2a0a);
    for (int x : {33, 45}) {
      R(x, 28, 6, 6, 0xe8dcc0);
      R(x + 1, 29, 4, 4, 0x2a2521);
    }
  }

  /** The album cover averaged down to one palette colour per cell. */
  void shrink(const GaugeData &d) {
    static const VgaPalette palette;
    const int side = d.art_w < d.art_h ? d.art_w : d.art_h, ox = (d.art_w - side) / 2, oy = (d.art_h - side) / 2;
    for (int y = 0; y < kArt; y++) {
      const int y0 = oy + y * side / kArt, y1 = LV_MAX(y0 + 1, oy + (y + 1) * side / kArt);
      for (int x = 0; x < kArt; x++) {
        const int x0 = ox + x * side / kArt, x1 = LV_MAX(x0 + 1, ox + (x + 1) * side / kArt);
        uint32_t r = 0, g = 0, b = 0, n = 0;
        for (int v = y0; v < y1 && v < d.art_h; v++) {
          for (int u = x0; u < x1 && u < d.art_w; u++, n++) {
            const uint16_t p = d.art_px[(size_t)v * (size_t)d.art_stride + (size_t)u];
            r += p >> 11;
            g += (p >> 5) & 63;
            b += p & 31;
          }
        }
        cover_[y * kArt + x] = n ? palette.nearest((int)(r * 255 / (31 * n)), (int)(g * 255 / (63 * n)), (int)(b * 255 / (31 * n))) : 0;
      }
    }
    have_art_ = true;
    art_id_ = d.art_id;
  }

  bool track_ = false, art_ = false, have_art_ = false;
  int lit_ = 0, signal_ = 0;
  uint32_t art_id_ = 0;
  char line_[64] = "";
  uint16_t cover_[kArt * kArt] = {};
};

// ---------------------------------------------------------------- fuel economy

class HellfireEcon : public HellfireFace {
 protected:
  static constexpr uint32_t kCold = 0x1f2a17;
  void fixed(PixelCanvas &c) override {
    static const char *const kL[] = {"0", "10", "20", "30", "40"};
    dial(c, kL, 5, kBlocks, kCold);
    c.text(80, 96, "AVG MPG", kDimBone);
    recess(c, 49, 107, 62, 8);
    recess(c, 36, 121, 23, 21);
    recess(c, 62, 121, 33, 21);
    recess(c, 98, 121, 27, 21);
    c.text(47.5f, 122, "NOW", kDimBone);
    c.text(78.5f, 122, "RANGE", kDimBone);
    c.text(111.5f, 122, "GAL", kDimBone);
  }
  void sense(const GaugeData &d, float dt, Sig &s) override {
    const bool ok = d.fresh && d.econ_valid;
    lit_ = lit_blocks(avg_s_.step(ok ? d.mpg_avg : 0, dt, 3.0f) / 40.0f);
    bar_ = (int)(clampf(inst_s_.step(ok ? d.mpg_inst : 0, dt, 5.0f) / 40.0f, 0, 1) * 10.0f + 0.5f);
    strcpy(avg_, "--.-");
    strcpy(now_, "--");
    strcpy(range_, "--");
    strcpy(gal_, "--");
    if (ok) {
      snprintf(avg_, sizeof(avg_), "%.1f", (double)clampf(d.mpg_avg, 0, 99.9f));
      snprintf(now_, sizeof(now_), "%d", clampi((int)(d.mpg_inst + 0.5f), 0, 99));
      snprintf(range_, sizeof(range_), "%d", clampi((int)(d.dte_mi + 0.5f), 0, 9999));
    }
    if (d.fresh) snprintf(gal_, sizeof(gal_), "%.1f", (double)clampf(d.fuel_pct / 100.0f * d.tank_gal, 0, 99.9f));
    s.add((uint32_t)(lit_ | (bar_ << 8)));
    for (const char *t : {avg_, now_, range_, gal_}) s.add(t);
  }
  void live(PixelCanvas &c, const GaugeData &) override {
    static const uint32_t kGreen[4] = {0x3f7a1c, 0x5aa524, 0x7fce33, 0xb4ee5a};
    blocks(c, kBlocks, -130, 260, false, [&](int i) { return i < lit_ ? kGreen[i / 6] : kSkip; });
    c.number(80, 65, avg_, 3, kToxic);
    bar(c, 51, 108, 10, 6, (float)bar_ / 10.0f, 0x7fce33, kCold);
    c.text(47.5f, 132, now_, 0xb4ee5a);
    c.text(78.5f, 132, range_, kGold);
    c.text(111.5f, 132, gal_, kGold);
  }

 private:
  Smooth avg_s_, inst_s_;
  int lit_ = 0, bar_ = 0;
  char avg_[8] = "", now_[8] = "", range_[8] = "", gal_[8] = "";
};

// ---------------------------------------------------------------- right display

class HellfireRight : public HellfireFace {
 protected:
  void fixed(PixelCanvas &c) override {
    steel(c, 5);
    c.text(80, 43, "OIL PSI", kBone, kLow);
    c.text(34, 93, "FUEL", kBone, kLow);
    c.text(126, 93, "TEMP", kBone, kLow);
    recess(c, 40, 107, 80, 27);
    recess(c, 57, 140, 46, 11);
    for (int x : {28, 132}) rivet(c, x, 48);
    for (int x : {26, 134}) rivet(c, x, 110);
  }
  void sense(const GaugeData &d, float, Sig &s) override {
    // Same limits as the other themes.
    const bool f = d.fresh;
    low_fuel_ = f && d.fuel_pct < 12;
    hot_ = f && d.coolant_f > 230;
    low_oil_ = f && d.rpm > 400 && d.oil_psi < 8;
    gen_ = f && d.charging == 0;
    if (f) {
      const int fuel = clampi((int)d.fuel_pct, 0, 100);
      snprintf(fuel_, sizeof(fuel_), fuel == 100 ? "%d" : "%d%%", fuel);
      snprintf(oil_, sizeof(oil_), "%d", clampi((int)(d.oil_psi + 0.5f), 0, 99));
      snprintf(temp_, sizeof(temp_), "%d", clampi((int)d.coolant_f, -99, 999));
      snprintf(amp_, sizeof(amp_), "AMP %+d", clampi((int)d.amp, -999, 999));
    } else {
      strcpy(fuel_, "--");
      strcpy(oil_, "--");
      strcpy(temp_, "--");
      strcpy(amp_, "AMP --");
    }
    s.add((uint32_t)(low_fuel_ | (hot_ << 1) | (low_oil_ << 2) | (gen_ << 3)));
    for (const char *t : {fuel_, oil_, temp_, amp_}) s.add(t);
  }
  void live(PixelCanvas &c, const GaugeData &) override {
    value(c, 80, 14, 40, oil_, low_oil_);
    value(c, 34, 64, 49, fuel_, low_fuel_);
    value(c, 126, 64, 49, temp_, hot_);
    recess(c, 62, 58, 36, 42);
    driver(c, 63, 59, hot_ || low_oil_);
    keycard(c, 49, 0x3d7bff, "GEN", gen_);
    keycard(c, 75, 0xffd23a, "OIL", low_oil_);
    keycard(c, 101, 0xff3524, "HOT", hot_);
    c.text(80, 142, amp_, gen_ ? 0xff5a3c : kGold);
  }

 private:
  static void value(PixelCanvas &c, int cx, int y, int w, const char *s, bool alarm) {
    recess(c, cx - w / 2, y, w, 25, alarm ? 0x3a0906 : kPit);
    c.number((float)cx, y + 4, s, 2, alarm ? kAlarm : kRed);
  }

  static void keycard(PixelCanvas &c, int x, uint32_t col, const char *name, bool on) {
    const uint32_t b = on ? col : px_mix(col, 0x1a1511, 0.78f), ink = px_mix(b, 0x000000, 0.55f);
    c.rect(x, 109, 10, 13, 0x000000);
    c.rect(x + 1, 110, 8, 11, b);
    c.rect(x + 1, 110, 8, 1, px_mix(b, 0xffffff, on ? 0.4f : 0.1f));
    c.rect(x + 3, 112, 4, 3, ink);
    c.rect(x + 2, 117, 6, 1, ink);
    c.rect(x + 2, 119, 4, 1, ink);
    c.text((float)x + 5, 124, name, on ? 0xfff2c8 : 0xa3967e);
  }

  /** The driver, cap and aviators, 34×40. `hurt`: the engine is in trouble and so is he. */
  static void driver(PixelCanvas &c, int x0, int y0, bool hurt) {
    auto R = [&](int x, int y, int w, int h, uint32_t col) { c.rect(x0 + x, y0 + y, w, h, col); };
    const uint32_t skin = hurt ? 0xc67a58 : 0xc98f62, shade = hurt ? 0xa0553c : 0xa86c45, dark = hurt ? 0x6f3526 : 0x7c4a2e;
    R(0, 0, 34, 40, 0x241d17);
    for (int y = 0; y < 40; y += 4) R(0, y, 34, 1, 0x2b231c);
    R(4, 35, 26, 5, 0x2c3f57);  // shoulders, neck
    R(2, 37, 30, 3, 0x2c3f57);
    R(12, 33, 10, 5, dark);
    R(14, 36, 6, 2, 0xd9d2c0);
    R(8, 10, 18, 20, skin);  // head
    R(9, 30, 16, 3, skin);
    R(11, 33, 12, 2, shade);
    R(8, 10, 2, 20, shade);
    R(24, 10, 2, 20, dark);
    R(23, 12, 1, 19, shade);
    R(6, 17, 2, 7, shade);  // ears, sideburns
    R(26, 17, 2, 7, dark);
    R(8, 13, 2, 6, 0x3a2417);
    R(24, 13, 2, 6, 0x3a2417);
    R(8, 3, 18, 8, 0xa3201a);  // cap
    R(10, 1, 14, 2, 0xa3201a);
    R(8, 3, 3, 7, 0xc8362b);
    R(10, 1, 5, 1, 0xc8362b);
    R(22, 3, 4, 8, 0x741310);
    R(12, 4, 10, 5, 0xe8dcc0);  // its patch: a little truck
    R(14, 5, 6, 1, 0x23201c);
    R(13, 6, 8, 1, 0x23201c);
    R(14, 7, 1, 1, 0x23201c);
    R(19, 7, 1, 1, 0x23201c);
    R(5, 10, 24, 2, 0x741310);
    R(5, 10, 12, 1, 0xa3201a);
    R(8, 14, 18, 1, 0xc9a545);  // aviators
    for (int x : {9, 18}) {
      R(x, 15, 7, 5, 0x15191c);
      R(x + 1, 20, 5, 1, 0x15191c);
      R(x + 1, 16, 3, 1, 0x5f7f8c);
      R(x + 1, 17, 1, 1, 0x5f7f8c);
    }
    R(16, 21, 2, 3, shade);  // nose
    R(15, 24, 4, 1, dark);
    if (!hurt) {
      R(11, 26, 12, 2, 0x4a2d1c);  // moustache
      R(10, 27, 1, 2, 0x4a2d1c);
      R(23, 27, 1, 2, 0x4a2d1c);
      R(14, 29, 7, 1, dark);
      R(21, 28, 1, 1, dark);
      return;
    }
    constexpr uint32_t kBlood = 0xb3100c, kCrack = 0xcfe0e6, kSweat = 0x8fd0e6;
    R(11, 25, 12, 2, 0x4a2d1c);  // gritted teeth
    R(12, 28, 10, 3, 0x2a0f0c);
    R(13, 28, 8, 1, 0xe8dcc0);
    R(13, 30, 8, 1, 0xcfc2a4);
    R(19, 15, 1, 2, kCrack);  // cracked lens
    R(20, 17, 1, 1, kCrack);
    R(21, 18, 1, 2, kCrack);
    R(22, 16, 2, 1, kCrack);
    R(10, 12, 2, 9, kBlood);
    R(11, 21, 1, 5, kBlood);
    R(9, 12, 1, 4, kBlood);
    R(17, 24, 1, 2, kBlood);
    R(22, 27, 1, 5, kBlood);
    R(21, 31, 2, 3, kBlood);
    R(7, 20, 1, 3, kSweat);
    R(26, 13, 1, 3, kSweat);
  }

  bool low_fuel_ = false, hot_ = false, low_oil_ = false, gen_ = false;
  char fuel_[8] = "", oil_[8] = "", temp_[8] = "", amp_[12] = "";
};

}  // namespace

Face *make_hellfire(GaugeFace f) {
  switch (f) {
    case GaugeFace::Speedo:
      return new HellfireSpeedo();
    case GaugeFace::Tach:
      return new HellfireTach();
    case GaugeFace::Clock:
      return new HellfireClock();
    case GaugeFace::Media:
      return new HellfireMedia();
    case GaugeFace::Econ:
      return new HellfireEcon();
    case GaugeFace::Right:
    default:
      return new HellfireRight();
  }
}

}  // namespace gauge
