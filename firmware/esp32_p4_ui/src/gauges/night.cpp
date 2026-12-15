// The painter runs per pixel: always build it optimised, even in -Os firmware builds.
#pragma GCC optimize("O3", "fast-math")

#include "night.h"

namespace gauge {

const Glow kGreenGlow = {hex(0x6cffa6), 400, 125, 0.22f, 0.42f, 8};
const Glow kBulbGlow = {hex(0xffc274), 362, 150, 0.32f, 0.32f, 8};

namespace {

/** The light at `d` design units inward from the rim. */
float strength(const Glow &g, float d) { return g.middle + (1.0f - g.middle) * expf(-fmaxf(d, 0.0f) / g.reach); }

Rgb reflect(const Glow &g, Rgb c, float k) {
  const float red = clampf((c.r - fmaxf(c.g, c.b)) / 160.0f, 0, 1);  // 0 grey .. 1 a warning's red
  const Rgb l = mix(g.light, hex(0xffe0c8), red);
  k = lerpf(k, fmaxf(k, 0.75f), red) / 255.0f;
  return Rgb{clampf(c.r * l.r * k, 0, 255), clampf(c.g * l.g * k, 0, 255), clampf(c.b * l.b * k, 0, 255)};
}

}  // namespace

Rgb lit(const Glow &g, Rgb c, float r) { return reflect(g, c, strength(g, g.rim - r)); }

void relight(Canvas888 &c, const Geo &geo, const Glow &g) {
  constexpr int kN = 600;
  static float k[kN + 1], haze[kN + 1];
  for (int i = 0; i <= kN; i++) {  // by radius
    const float d = g.rim - (float)i;
    k[i] = strength(g, d);
    haze[i] = d >= 0 ? g.haze * (0.72f * expf(-d / 34.0f) + 0.28f * expf(-d / 105.0f)) : 0.10f * g.haze;
  }
  const float cx = geo.cx(), cy = geo.cy(), inv = 1.0f / geo.s;
  for (int y = 0; y < c.h; y++) {
    uint8_t *p = c.px + (size_t)y * (size_t)c.w * 3;
    for (int x = 0; x < c.w; x++, p += 3) {
      const float dx = ((float)x + 0.5f - cx) * inv, dy = ((float)y + 0.5f - cy) * inv;
      const float r = vlen(dx, dy);
      const int i = r < (float)kN ? (int)r : kN;
      const float near = clampf(1.0f - (g.rim - r) / 170.0f, 0, 1);
      const float spot = 1.0f + 0.13f * near * cosf((float)g.bulbs * fast_atan2(dy, dx));
      const Rgb o = reflect(g, Rgb{(float)p[0], (float)p[1], (float)p[2]}, k[i] * spot);
      const float h = haze[i] * spot;
      // The haze fills what is dark; something already bright does not get brighter from it.
      p[0] = (uint8_t)(o.r + (255.0f - o.r) * h * g.light.r / 255.0f * 0.9f);
      p[1] = (uint8_t)(o.g + (255.0f - o.g) * h * g.light.g / 255.0f * 0.9f);
      p[2] = (uint8_t)(o.b + (255.0f - o.b) * h * g.light.b / 255.0f * 0.9f);
    }
  }
}

}  // namespace gauge
