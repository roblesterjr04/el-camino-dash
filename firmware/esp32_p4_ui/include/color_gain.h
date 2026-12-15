#pragma once

#include <stdint.h>

/**
 * White balance for one panel: turns red, green or blue down a little on RGB565 pixels on their way to the panel, so
 * screens whose whites differ can be matched. Gains are n/255. A 2x2 pattern spreads the rounding, or a small correction
 * would show as steps in smooth fades. Plain C++: host-tested in test/host.
 */
static const uint8_t kColorGainMin = 153;  // 60 %: no setting can black out a screen or hide a red warning

inline bool color_gain_ok(uint8_t r, uint8_t g, uint8_t b) {
  return r >= kColorGainMin && g >= kColorGainMin && b >= kColorGainMin;
}

class ColorGain {
 public:
  ColorGain() { set(255, 255, 255); }

  bool neutral() const { return r_ == 255 && g_ == 255 && b_ == 255; }
  uint8_t r() const { return r_; }
  uint8_t g() const { return g_; }
  uint8_t b() const { return b_; }

  /** False, and nothing changes, if a gain is below kColorGainMin. */
  bool set(uint8_t r, uint8_t g, uint8_t b) {
    if (!color_gain_ok(r, g, b)) return false;
    r_ = r;
    g_ = g;
    b_ = b;
    // A pixel is looked up by its two bytes and the halves are added: a third of the work of three colors apart. Green is
    // in both, so it is rounded twice: up to a level and a half of 64 off, instead of one.
    static const uint32_t kStep[4] = {1, 5, 7, 3};  // eighths of a level, by (y & 1) * 2 + (x & 1)
    for (uint32_t p = 0; p < 4; p++) {
      for (uint32_t v = 0; v < 256; v++) {
        high_[p][v] = (uint16_t)((scaled(v >> 3, r, kStep[p]) << 11) | (scaled((v & 7) << 3, g, kStep[p]) << 5));
        low_[p][v] = (uint16_t)((scaled(v >> 5, g, 4) << 5) | scaled(v & 31, b, kStep[p]));
      }
    }
    return true;
  }

  /** One row of n pixels that starts at screen position (x, y). Fastest when dst and src are both 4-byte aligned. */
  __attribute__((optimize("O3", "no-shrink-wrap"))) void row(uint16_t *dst, const uint16_t *src, int n, int x, int y) const {
    int p = (y & 1) * 2 + (x & 1);
    if (n > 0 && ((uintptr_t)dst & 2)) {
      *dst++ = one(*src++, p);
      p ^= 1;
      n--;
    }
    const uint16_t *const h0 = high_[p], *const l0 = low_[p], *const h1 = high_[p ^ 1], *const l1 = low_[p ^ 1];
    if (!((uintptr_t)src & 2)) {
      typedef uint32_t __attribute__((may_alias)) Pair;
      const Pair *s = (const Pair *)src;
      Pair *d = (Pair *)dst;
      const Pair *const end = s + (n >> 1);
      uint32_t last = 0, out = 0;  // black stays black
      while (s < end) {
        const uint32_t w = *s++;
        // Much of a screen is flat: a pair like the last one is not worked out again.
        if (__builtin_expect(w != last, 0)) {
          last = w;
          out = (uint32_t)(uint16_t)(h0[(w >> 8) & 255] + l0[w & 255]) |
                (uint32_t)(uint16_t)(h1[w >> 24] + l1[(w >> 16) & 255]) << 16;
#if defined(__riscv)
          __asm__ volatile("" : "+r"(out));  // or the compiler works it out before looking whether it must
#endif
        }
        *d++ = out;
      }
      src = (const uint16_t *)s;
      dst = (uint16_t *)d;
    } else {
      for (int i = n >> 1; i > 0; i--, src += 2, dst += 2) {
        dst[0] = (uint16_t)(h0[src[0] >> 8] + l0[src[0] & 255]);
        dst[1] = (uint16_t)(h1[src[1] >> 8] + l1[src[1] & 255]);
      }
    }
    if (n & 1) *dst = one(*src, p);
  }

 private:
  static uint32_t scaled(uint32_t v, uint32_t gain, uint32_t step) { return (v * gain * 8u + step * 255u) / (255u * 8u); }
  uint16_t one(uint16_t c, int p) const { return (uint16_t)(high_[p][c >> 8] + low_[p][c & 255]); }

  uint8_t r_ = 255, g_ = 255, b_ = 255;
  uint16_t high_[4][256], low_[4][256];
};
