#pragma once

/**
 * Pixel-art canvas for the Hellfire theme: a 160×160 picture of square cells, scaled to the face (5 px per cell on the
 * 800 px panel, 4.5 on the 720 px ones, where cells that share a screen pixel are blended so every stroke has the
 * same weight). Everything is drawn in code; there are no bitmaps.
 *
 * A face paints its fixed parts once into a base picture (which is also the cached dial) and redraws its live parts
 * into a copy when something they show changes. PixelLayer then repaints only the cells that differ.
 */

#include "widgets.h"

namespace gauge {

constexpr int kCells = 160;

/** RGB565 as stored in a cell. */
constexpr uint16_t px565(uint32_t h) {
  return (uint16_t)(((h >> 8) & 0xF800) | ((h >> 5) & 0x07E0) | ((h >> 3) & 0x001F));
}
/** Middle of the 565 step: survives both the dial's dithering and to_lv() as exactly the same colour. */
inline Rgb px_rgb(uint16_t c) {
  return Rgb{(float)((c >> 11) * 8 + 4), (float)(((c >> 5) & 63) * 4 + 2), (float)((c & 31) * 8 + 4)};
}
/** 0xRRGGBB mix. */
uint32_t px_mix(uint32_t a, uint32_t b, float t);

/** Colours of the big shaded numerals: lit edge, upper half, lower half, shadow edge. */
struct PixelRamp {
  uint32_t hi, up, lo, sh;
};

/** Text folded to the pixel font: capitals, accents dropped, "?" for what it cannot show. */
struct PixelText {
  char s[100];
  explicit PixelText(const char *utf8);
  int width() const;
  /** Shorten to `max` cells, ending in "...". */
  void fit(int max);
};

class PixelCanvas {
 public:
  uint16_t *b = nullptr;  // kCells × kCells

  void set(int x, int y, uint16_t c) {
    if ((unsigned)x < (unsigned)kCells && (unsigned)y < (unsigned)kCells) b[y * kCells + x] = c;
  }
  void rect(int x, int y, int w, int h, uint32_t c);
  /** 5×7 text scaled by k with a one-cell shadow; centred on cx, top at y. */
  void text(float cx, int y, const char *s, uint32_t c, uint32_t shadow = 0x000000, int k = 1);
  /** Shaded numerals (0-9 % - . :), each cell k×k; centred on cx, top at y. */
  void number(float cx, int y, const char *s, int k, const PixelRamp &r);
};

/** Speckled steel plate with a dark rim. */
void steel(PixelCanvas &c, uint32_t seed);
/** Sunken panel: w×h inside, a shadowed lip above and left, a lit one below and right. */
void recess(PixelCanvas &c, int x, int y, int w, int h, uint32_t fill = 0x120e0b);
void rivet(PixelCanvas &c, int x, int y);

/** The live picture over the dial image: paints the cells that differ from the base. */
class PixelLayer : public Shape {
 public:
  ~PixelLayer() override;
  /** base: the fixed picture (kept by the caller). False when memory is short. */
  bool begin(const Geo &g, const uint16_t *base);
  /** Canvas to draw the next picture in; starts as a copy of the base. */
  PixelCanvas next();
  /** Show what next() returned, repainting only the changed cells. */
  void commit();
  void draw(LvSurface &s) override;

  /** Scale `cells` onto the dial canvas (origin at the face's corner). */
  static void paint(Canvas888 &c, const Geo &g, const uint16_t *cells);

 private:
  Geo g_;
  const uint16_t *base_ = nullptr;
  uint16_t *cur_ = nullptr, *next_ = nullptr;
};

}  // namespace gauge
