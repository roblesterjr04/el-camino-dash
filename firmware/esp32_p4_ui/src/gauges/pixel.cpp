// Pixel-art canvas and fonts for the Hellfire theme (see pixel.h).
// The painter runs per pixel: always build it optimised, even in -Os firmware builds.
#pragma GCC optimize("O3", "fast-math")

#include "pixel.h"

#include <string.h>

namespace gauge {

namespace {

constexpr char kDot = 1, kDegree = 2;  // "·" and "°" in folded text
constexpr size_t kBytes = (size_t)kCells * kCells * sizeof(uint16_t);

struct Glyph5 {
  char c;
  uint8_t w;
  uint8_t row[7];
};
struct Glyph9 {
  char c;
  uint8_t row[9];
};

constexpr Glyph5 kSmall[] = {
    {kDot, 1, {0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00}},
    {kDegree, 3, {0x07, 0x05, 0x07, 0x00, 0x00, 0x00, 0x00}},
    {' ', 3, {0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00}},
    {'!', 1, {0x01, 0x01, 0x01, 0x01, 0x01, 0x00, 0x01}},
    {'"', 3, {0x05, 0x05, 0x00, 0x00, 0x00, 0x00, 0x00}},
    {'#', 5, {0x0a, 0x0a, 0x1f, 0x0a, 0x1f, 0x0a, 0x0a}},
    {'$', 5, {0x04, 0x0f, 0x14, 0x0e, 0x05, 0x1e, 0x04}},
    {'%', 5, {0x19, 0x19, 0x02, 0x04, 0x08, 0x13, 0x13}},
    {'&', 5, {0x0c, 0x12, 0x14, 0x08, 0x15, 0x12, 0x0d}},
    {'\'', 1, {0x01, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00}},
    {'(', 2, {0x01, 0x02, 0x02, 0x02, 0x02, 0x02, 0x01}},
    {')', 2, {0x02, 0x01, 0x01, 0x01, 0x01, 0x01, 0x02}},
    {'*', 5, {0x00, 0x15, 0x0e, 0x1f, 0x0e, 0x15, 0x00}},
    {'+', 5, {0x00, 0x04, 0x04, 0x1f, 0x04, 0x04, 0x00}},
    {',', 2, {0x00, 0x00, 0x00, 0x00, 0x00, 0x01, 0x02}},
    {'-', 5, {0x00, 0x00, 0x00, 0x1f, 0x00, 0x00, 0x00}},
    {'.', 1, {0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01}},
    {'/', 5, {0x01, 0x01, 0x02, 0x04, 0x08, 0x10, 0x10}},
    {'0', 5, {0x0e, 0x11, 0x13, 0x15, 0x19, 0x11, 0x0e}},
    {'1', 5, {0x04, 0x0c, 0x04, 0x04, 0x04, 0x04, 0x0e}},
    {'2', 5, {0x0e, 0x11, 0x01, 0x06, 0x08, 0x10, 0x1f}},
    {'3', 5, {0x0e, 0x11, 0x01, 0x06, 0x01, 0x11, 0x0e}},
    {'4', 5, {0x02, 0x06, 0x0a, 0x12, 0x1f, 0x02, 0x02}},
    {'5', 5, {0x1f, 0x10, 0x1e, 0x01, 0x01, 0x11, 0x0e}},
    {'6', 5, {0x0e, 0x10, 0x1e, 0x11, 0x11, 0x11, 0x0e}},
    {'7', 5, {0x1f, 0x01, 0x02, 0x04, 0x04, 0x08, 0x08}},
    {'8', 5, {0x0e, 0x11, 0x11, 0x0e, 0x11, 0x11, 0x0e}},
    {'9', 5, {0x0e, 0x11, 0x11, 0x11, 0x0f, 0x01, 0x0e}},
    {':', 1, {0x00, 0x00, 0x01, 0x00, 0x01, 0x00, 0x00}},
    {';', 2, {0x00, 0x00, 0x01, 0x00, 0x01, 0x01, 0x02}},
    {'<', 4, {0x01, 0x02, 0x04, 0x08, 0x04, 0x02, 0x01}},
    {'=', 5, {0x00, 0x00, 0x1f, 0x00, 0x1f, 0x00, 0x00}},
    {'>', 4, {0x08, 0x04, 0x02, 0x01, 0x02, 0x04, 0x08}},
    {'?', 5, {0x0e, 0x11, 0x01, 0x06, 0x04, 0x00, 0x04}},
    {'@', 5, {0x0e, 0x11, 0x17, 0x15, 0x17, 0x10, 0x0e}},
    {'A', 5, {0x0e, 0x11, 0x11, 0x1f, 0x11, 0x11, 0x11}},
    {'B', 5, {0x1e, 0x11, 0x11, 0x1e, 0x11, 0x11, 0x1e}},
    {'C', 5, {0x0f, 0x10, 0x10, 0x10, 0x10, 0x10, 0x0f}},
    {'D', 5, {0x1e, 0x11, 0x11, 0x11, 0x11, 0x11, 0x1e}},
    {'E', 5, {0x1f, 0x10, 0x10, 0x1e, 0x10, 0x10, 0x1f}},
    {'F', 5, {0x1f, 0x10, 0x10, 0x1e, 0x10, 0x10, 0x10}},
    {'G', 5, {0x0f, 0x10, 0x10, 0x13, 0x11, 0x11, 0x0f}},
    {'H', 5, {0x11, 0x11, 0x11, 0x1f, 0x11, 0x11, 0x11}},
    {'I', 5, {0x0e, 0x04, 0x04, 0x04, 0x04, 0x04, 0x0e}},
    {'J', 5, {0x07, 0x02, 0x02, 0x02, 0x02, 0x12, 0x0c}},
    {'K', 5, {0x11, 0x12, 0x14, 0x18, 0x14, 0x12, 0x11}},
    {'L', 5, {0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x1f}},
    {'M', 5, {0x11, 0x1b, 0x15, 0x15, 0x11, 0x11, 0x11}},
    {'N', 5, {0x11, 0x19, 0x15, 0x13, 0x11, 0x11, 0x11}},
    {'O', 5, {0x0e, 0x11, 0x11, 0x11, 0x11, 0x11, 0x0e}},
    {'P', 5, {0x1e, 0x11, 0x11, 0x1e, 0x10, 0x10, 0x10}},
    {'Q', 5, {0x0e, 0x11, 0x11, 0x11, 0x15, 0x12, 0x0d}},
    {'R', 5, {0x1e, 0x11, 0x11, 0x1e, 0x14, 0x12, 0x11}},
    {'S', 5, {0x0f, 0x10, 0x10, 0x0e, 0x01, 0x01, 0x1e}},
    {'T', 5, {0x1f, 0x04, 0x04, 0x04, 0x04, 0x04, 0x04}},
    {'U', 5, {0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x0e}},
    {'V', 5, {0x11, 0x11, 0x11, 0x11, 0x11, 0x0a, 0x04}},
    {'W', 5, {0x11, 0x11, 0x11, 0x15, 0x15, 0x1b, 0x11}},
    {'X', 5, {0x11, 0x11, 0x0a, 0x04, 0x0a, 0x11, 0x11}},
    {'Y', 5, {0x11, 0x11, 0x0a, 0x04, 0x04, 0x04, 0x04}},
    {'Z', 5, {0x1f, 0x01, 0x02, 0x04, 0x08, 0x10, 0x1f}},
    {'[', 2, {0x03, 0x02, 0x02, 0x02, 0x02, 0x02, 0x03}},
    {'\\', 5, {0x10, 0x10, 0x08, 0x04, 0x02, 0x01, 0x01}},
    {']', 2, {0x03, 0x01, 0x01, 0x01, 0x01, 0x01, 0x03}},
    {'_', 5, {0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x1f}},
};

// Big numerals, 7×9 cells; each cell is drawn k×k and shaded.
constexpr Glyph9 kBig[] = {
    {'0', {0x3e, 0x7f, 0x63, 0x63, 0x63, 0x63, 0x63, 0x7f, 0x3e}},
    {'1', {0x1c, 0x3c, 0x7c, 0x1c, 0x1c, 0x1c, 0x1c, 0x7f, 0x7f}},
    {'2', {0x7e, 0x7f, 0x03, 0x03, 0x3f, 0x7e, 0x60, 0x7f, 0x7f}},
    {'3', {0x7e, 0x7f, 0x03, 0x1f, 0x1f, 0x03, 0x03, 0x7f, 0x7e}},
    {'4', {0x63, 0x63, 0x63, 0x7f, 0x7f, 0x03, 0x03, 0x03, 0x03}},
    {'5', {0x7f, 0x7f, 0x60, 0x7e, 0x7f, 0x03, 0x03, 0x7f, 0x7e}},
    {'6', {0x3f, 0x7f, 0x60, 0x7e, 0x7f, 0x63, 0x63, 0x7f, 0x3e}},
    {'7', {0x7f, 0x7f, 0x03, 0x07, 0x0e, 0x1c, 0x1c, 0x1c, 0x1c}},
    {'8', {0x3e, 0x7f, 0x63, 0x3e, 0x7f, 0x63, 0x63, 0x7f, 0x3e}},
    {'9', {0x3e, 0x7f, 0x63, 0x63, 0x7f, 0x3f, 0x03, 0x7f, 0x7e}},
    {'%', {0x63, 0x63, 0x06, 0x0e, 0x1c, 0x38, 0x30, 0x63, 0x63}},
    {'-', {0x00, 0x00, 0x00, 0x00, 0x3e, 0x3e, 0x00, 0x00, 0x00}},
};

const Glyph5 &small(char c) {
  const Glyph5 *q = nullptr;
  for (const Glyph5 &g : kSmall) {
    if (g.c == c) return g;
    if (g.c == '?') q = &g;
  }
  return *q;
}

const Glyph9 *big(char c) {
  for (const Glyph9 &g : kBig) {
    if (g.c == c) return &g;
  }
  return nullptr;
}

int text_width(const char *s) {
  int w = 0;
  for (; *s; s++) w += small(*s).w + 1;
  return w ? w - 1 : 0;
}

// U+00C0..U+00DF and U+0100..U+017F without their accents (U+00E0..U+00FF are the first row again).
const char kLatin1[33] = "AAAAAAACEEEEIIIIDNOOOOOXOUUUUYPS";
const char kLatinA[129] =
    "AAAAAACCCCCCCCDDDDEEEEEEEEEEGGGGGGGGHHHHIIIIIIIIIIIIJJKKKLLLLLLLLLLNNNNNNNNNOOOOOOOORRRRRRSSSSSSSSTTTTTT"
    "UUUUUUUUUUUUWWYYYZZZZZZS";

/** Pixel-font character for a code point; 0 = draw nothing. */
char fold(uint32_t u) {
  if (u >= 'a' && u <= 'z') return (char)(u - 32);
  if (u >= 0x20 && u < 0x7F) return (u == '`') ? '\'' : (u == '{' ? '(' : (u == '}' ? ')' : (u == '|' ? '/' : (u == '~' || u == '^' ? '-' : (char)u))));
  if (u == 0xA0) return ' ';
  if (u == 0xB0) return kDegree;
  if (u == 0xB7 || u == 0x2022) return kDot;
  if (u == 0xF7) return '/';
  if (u == 0xFF) return 'Y';
  if (u >= 0xC0 && u <= 0xFF) return kLatin1[(u - 0xC0) & 31];
  if (u >= 0x100 && u <= 0x17F) return kLatinA[u - 0x100];
  if (u >= 0x300 && u <= 0x36F) return 0;  // combining accents
  if (u == 0x2018 || u == 0x2019) return '\'';
  if (u == 0x201C || u == 0x201D) return '"';
  if (u >= 0x2010 && u <= 0x2015) return '-';
  if (u < 0x20 || (u >= 0x200B && u <= 0x200F) || u == 0xFE0F) return 0;
  return '?';
}

/** Cells under screen pixel i (counted from the face's corner): c0, and c1 with weight w1 when it straddles two. */
struct Span {
  int c0, c1;
  float w1;
};
inline Span span(int i, float cells_per_px) {
  const float a = (float)i * cells_per_px, e = a + cells_per_px;
  Span s;
  s.c0 = (int)(a + 1e-3f);
  s.c1 = (int)(e - 1e-3f);
  if (s.c0 > kCells - 1) s.c0 = kCells - 1;
  if (s.c1 > kCells - 1) s.c1 = kCells - 1;
  s.w1 = s.c1 > s.c0 ? (e - (float)s.c1) / cells_per_px : 0.0f;
  return s;
}

inline Rgb sample(const uint16_t *cells, const Span &x, const Span &y) {
  const uint16_t *r0 = cells + y.c0 * kCells, *r1 = cells + y.c1 * kCells;
  const uint16_t a = r0[x.c0], b = r0[x.c1], c = r1[x.c0], d = r1[x.c1];
  if (a == b && a == c && a == d) return px_rgb(a);
  return mix(mix(px_rgb(a), px_rgb(b), x.w1), mix(px_rgb(c), px_rgb(d), x.w1), y.w1);
}

}  // namespace

uint32_t px_mix(uint32_t a, uint32_t b, float t) {
  const Rgb c = mix(hex(a), hex(b), t);
  return ((uint32_t)(c.r + 0.5f) << 16) | ((uint32_t)(c.g + 0.5f) << 8) | (uint32_t)(c.b + 0.5f);
}

// ---------------------------------------------------------------- PixelText

PixelText::PixelText(const char *p) {
  size_t n = 0;
  const uint8_t *u = (const uint8_t *)(p ? p : "");
  while (*u && n + 1 < sizeof(s)) {
    uint32_t c = *u++;
    int more = c >= 0xF0 ? 3 : (c >= 0xE0 ? 2 : (c >= 0xC0 ? 1 : 0));
    if (more) c &= 0x3Fu >> more;
    else if (c >= 0x80) c = 0xFFFD;  // stray continuation byte
    for (; more && (*u & 0xC0) == 0x80; more--) c = (c << 6) | (*u++ & 0x3Fu);
    if (c == 0x2026) {
      for (int i = 0; i < 3 && n + 1 < sizeof(s); i++) s[n++] = '.';
      continue;
    }
    if (const char f = fold(c)) s[n++] = f;
  }
  s[n] = 0;
}

int PixelText::width() const { return text_width(s); }

void PixelText::fit(int max) {
  if (width() <= max) return;
  size_t n = strlen(s);
  if (n > sizeof(s) - 4) n = sizeof(s) - 4;
  while (n > 0) {
    n--;
    while (n > 0 && s[n - 1] == ' ') n--;
    memcpy(s + n, "...", 4);
    if (width() <= max) return;
  }
}

// ---------------------------------------------------------------- PixelCanvas

void PixelCanvas::rect(int x, int y, int w, int h, uint32_t c) {
  const uint16_t p = px565(c);
  for (int j = y; j < y + h; j++) {
    for (int i = x; i < x + w; i++) set(i, j, p);
  }
}

void PixelCanvas::text(float cx, int y, const char *s, uint32_t c, uint32_t shadow, int k) {
  const int x0 = (int)floorf(cx - (float)(text_width(s) * k) * 0.5f + 0.5f);
  for (int pass = 0; pass < 2; pass++) {  // all the shadows first, so no letter is shaded by its neighbour
    const uint16_t p = px565(pass ? c : shadow);
    const int o = pass ? 0 : 1;
    int x = x0 + o;
    for (const char *q = s; *q; q++) {
      const Glyph5 &g = small(*q);
      for (int j = 0; j < 7; j++) {
        for (int i = 0; i < g.w; i++) {
          if (!((g.row[j] >> (g.w - 1 - i)) & 1)) continue;
          for (int v = 0; v < k; v++) {
            for (int u = 0; u < k; u++) set(x + i * k + u, y + o + j * k + v, p);
          }
        }
      }
      x += (g.w + 1) * k;
    }
  }
}

void PixelCanvas::number(float cx, int y, const char *s, int k, const PixelRamp &r) {
  auto width = [k](char c) { return (c == '.' || c == ':') ? 3 * k : 7 * k; };
  int tot = -k;
  for (const char *q = s; *q; q++) tot += width(*q) + k;
  const int x0 = (int)floorf(cx - (float)tot * 0.5f + 0.5f);
  const uint16_t black = px565(0), hi = px565(r.hi), up = px565(r.up), lo = px565(r.lo), sh = px565(r.sh);
  static const int8_t kOut[8][2] = {{1, 1}, {2, 2}, {1, 2}, {2, 1}, {-1, 0}, {0, -1}, {1, 0}, {0, 1}};
  for (int pass = 0; pass < 2; pass++) {  // outlines and shadows, then the numerals
    int x = x0;
    for (const char *q = s; *q; x += width(*q) + k, q++) {
      const Glyph9 *g = big(*q);
      const bool dot = *q == '.' || *q == ':';
      if (!g && !dot) continue;
      auto on = [&](int i, int j) {
        if (dot) {  // one square on the baseline, or two for the colon
          const int a = i - k / 2;
          if (a < 0 || a >= 2 * k) return false;
          if (*q == '.') return j >= 7 * k && j < 9 * k;
          return (j >= 2 * k && j < 4 * k) || (j >= 6 * k - 1 && j < 8 * k - 1);
        }
        return i >= 0 && j >= 0 && i < 7 * k && j < 9 * k && ((g->row[j / k] >> (6 - i / k)) & 1) != 0;
      };
      for (int j = 0; j < 9 * k; j++) {
        for (int i = 0; i < width(*q); i++) {
          if (!on(i, j)) continue;
          if (!pass) {
            for (const auto &o : kOut) set(x + i + o[0], y + j + o[1], black);
            continue;
          }
          const bool mid = j * 50 > 21 * 9 * k && j * 50 < 29 * 9 * k;  // dithered where the halves meet
          bool top = j * 2 < 9 * k;
          if (mid && ((i + j) & 1)) top = !top;
          uint16_t c = top ? up : lo;
          if (!on(i, j - 1) || !on(i - 1, j)) c = hi;
          if (!on(i, j + 1) || !on(i + 1, j)) c = sh;
          set(x + i, y + j, c);
        }
      }
    }
  }
}

// ---------------------------------------------------------------- metalwork

void steel(PixelCanvas &c, uint32_t seed) {
  static const uint32_t kFleck[4] = {0x4b443a, 0x443d34, 0x524a3f, 0x3b352d};
  uint32_t r = seed * 2654435761u + 1;
  for (int y = 0; y < kCells; y++) {
    for (int x = 0; x < kCells; x++) {
      r = r * 1664525u + 1013904223u;
      const uint32_t v = r >> 16;
      const float dx = (float)x - 79.5f, dy = (float)y - 79.5f;
      const bool rim = dx * dx + dy * dy > 77.5f * 77.5f;
      c.set(x, y, px565(rim ? 0x231f1a : ((v & 0xFF) < 56 ? kFleck[(v >> 8) & 3] : kFleck[0])));
    }
  }
}

void recess(PixelCanvas &c, int x, int y, int w, int h, uint32_t fill) {
  c.rect(x - 1, y - 1, w + 2, h + 2, 0x1d1915);
  c.rect(x - 1, y + h, w + 2, 1, 0x7a7060);
  c.rect(x + w, y - 1, 1, h + 2, 0x7a7060);
  c.rect(x, y, w, h, fill);
}

void rivet(PixelCanvas &c, int x, int y) {
  c.rect(x - 1, y - 1, 3, 3, 0x2a251f);
  c.rect(x - 1, y - 1, 2, 2, 0x8d8270);
  c.rect(x - 1, y - 1, 1, 1, 0xb8ac94);
}

// ---------------------------------------------------------------- PixelLayer

PixelLayer::~PixelLayer() {
  lv_mem_free(cur_);
  lv_mem_free(next_);
}

bool PixelLayer::begin(const Geo &g, const uint16_t *base) {
  g_ = g;
  base_ = base;
  cur_ = (uint16_t *)lv_mem_alloc(kBytes);
  next_ = (uint16_t *)lv_mem_alloc(kBytes);
  if (!base_ || !cur_ || !next_) return false;
  memcpy(cur_, base_, kBytes);
  return true;
}

PixelCanvas PixelLayer::next() {
  memcpy(next_, base_, kBytes);
  PixelCanvas c;
  c.b = next_;
  return c;
}

void PixelLayer::commit() {
  // Compare in tiles; a run of changed tiles is one rectangle, joined with the row above when it spans the same tiles.
  constexpr int kTile = 8, kN = kCells / kTile, kMax = 20;  // LVGL redraws the whole screen past 32 areas
  struct Run {
    int x0, x1, y0, y1;
  } run[kMax];
  int n = 0;
  bool full = false;
  int ux0 = kN, ux1 = 0, uy0 = kN, uy1 = 0;
  for (int ty = 0; ty < kN; ty++) {
    int from = -1;
    for (int tx = 0; tx <= kN; tx++) {
      bool ch = false;
      for (int y = ty * kTile; tx < kN && !ch && y < (ty + 1) * kTile; y++) {
        const size_t o = (size_t)y * kCells + (size_t)tx * kTile;
        ch = memcmp(cur_ + o, next_ + o, kTile * sizeof(uint16_t)) != 0;
      }
      if (ch && from < 0) from = tx;
      if (ch || from < 0) continue;
      ux0 = LV_MIN(ux0, from);
      ux1 = LV_MAX(ux1, tx);
      uy0 = LV_MIN(uy0, ty);
      uy1 = LV_MAX(uy1, ty + 1);
      bool joined = false;
      for (int i = 0; i < n && !joined; i++) {
        if (run[i].y1 == ty && run[i].x0 == from && run[i].x1 == tx) {
          run[i].y1 = ty + 1;
          joined = true;
        }
      }
      if (!joined) {
        if (n < kMax) run[n++] = Run{from, tx, ty, ty + 1};
        else full = true;
      }
      from = -1;
    }
  }
  if (full) {
    run[0] = Run{ux0, ux1, uy0, uy1};
    n = 1;
  }
  uint16_t *t = cur_;
  cur_ = next_;
  next_ = t;
  const float k = 800.0f / kCells * kTile;
  for (int i = 0; i < n; i++) {
    invalidate(Box{g_.X((float)run[i].x0 * k), g_.Y((float)run[i].y0 * k), g_.X((float)run[i].x1 * k), g_.Y((float)run[i].y1 * k)});
  }
}

void PixelLayer::draw(LvSurface &s) {
  if (!cur_) return;
  const int ox = (int)g_.x0, oy = (int)g_.y0, size = (int)lroundf(g_.L(800));
  const float cpp = (float)kCells / (float)size;
  const int x0 = LV_MAX(s.clip_x0, ox), x1 = LV_MIN(s.clip_x1, ox + size);
  const int y0 = LV_MAX(s.clip_y0, oy), y1 = LV_MIN(s.clip_y1, oy + size);
  for (int y = y0; y < y1; y++) {
    const Span sy = span(y - oy, cpp);
    const size_t r0 = (size_t)sy.c0 * kCells, r1 = (size_t)sy.c1 * kCells;
    for (int x = x0; x < x1; x++) {
      const Span sx = span(x - ox, cpp);
      // The dial image underneath already shows the base.
      if (cur_[r0 + sx.c0] == base_[r0 + sx.c0] && cur_[r0 + sx.c1] == base_[r0 + sx.c1] &&
          cur_[r1 + sx.c0] == base_[r1 + sx.c0] && cur_[r1 + sx.c1] == base_[r1 + sx.c1]) {
        continue;
      }
      s.blend(x, y, sample(cur_, sx, sy), 1.0f);
    }
  }
}

void PixelLayer::paint(Canvas888 &c, const Geo &g, const uint16_t *cells) {
  const int size = (int)lroundf(g.L(800));
  const float cpp = (float)kCells / (float)size;
  for (int y = 0; y < size && y < c.h; y++) {
    const Span sy = span(y, cpp);
    for (int x = 0; x < size && x < c.w; x++) c.blend(x, y, sample(cells, span(x, cpp), sy), 1.0f);
  }
}

}  // namespace gauge
