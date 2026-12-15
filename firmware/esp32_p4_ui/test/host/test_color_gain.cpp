#include <stdio.h>
#include <stdlib.h>

#include "../../include/color_gain.h"

static int fails = 0;
#define CHECK(x) do { if (!(x)) { printf("FAIL %d: %s\n", __LINE__, #x); fails++; } } while (0)

int main() {
  static uint16_t in[65536], out[65537];
  for (int i = 0; i < 65536; i++) in[i] = (uint16_t)i;
  ColorGain c;
  CHECK(c.neutral());
  for (int y = 0; y < 2; y++)
    for (int x = 0; x < 2; x++) {  // neutral changes nothing, and nothing is written past the end
      out[65536] = 0xBEEF;
      c.row(out, in, 65536, x, y);
      for (int i = 0; i < 65536; i++) CHECK(out[i] == in[i]);
      CHECK(out[65536] == 0xBEEF);
    }
  CHECK(!c.set(255, 255, 152) && c.neutral());  // too dark: refused whole
  CHECK(c.set(255, 245, 225) && !c.neutral());
  for (int y = 0; y < 2; y++)
    for (int x = 0; x < 2; x++) {
      c.row(out, in, 65535, x, y);  // odd count
      CHECK(out[0] == 0);
      for (int i = 0; i < 65535; i++) {
        const int r = in[i] >> 11, g = (in[i] >> 5) & 63, b = in[i] & 31;
        CHECK(out[i] >> 11 == r);  // an untouched color is exact
        const float eg = g * 245 / 255.0f - ((out[i] >> 5) & 63), eb = b * 225 / 255.0f - (out[i] & 31);
        CHECK(eg < 1.5f && eg > -1.5f && eb < 1 && eb > -1);
      }
    }
  // source and destination on every alignment give the same picture
  for (int so = 0; so < 2; so++)
    for (int d = 0; d < 2; d++)
      for (int n = 0; n < 9; n++) {
        static uint16_t sb[12], db[12];
        for (int i = 0; i < 12; i++) { sb[i] = (uint16_t)(i * 5003 + 77); db[i] = 0xBEEF; }
        c.row(db + d, sb + so, n, 1, 1);
        for (int i = 0; i < n; i++) {
          uint16_t v;
          c.row(&v, sb + so + i, 1, 1 + i, 1);
          CHECK(db[d + i] == v);
        }
        CHECK(db[d + n] == 0xBEEF && (!d || db[0] == 0xBEEF));
      }
  // every setting: black stays black, and nothing spills into the next color
  for (int gain = 153; gain < 256; gain++) {
    ColorGain k;
    CHECK(k.set((uint8_t)gain, (uint8_t)gain, (uint8_t)gain));
    for (int y = 0; y < 2; y++) {
      k.row(out, in, 65536, 0, y);
      CHECK(out[0] == 0);
      for (int i = 0; i < 65536; i++)
        CHECK(out[i] >> 11 <= in[i] >> 11 && ((out[i] >> 5) & 63) <= ((in[i] >> 5) & 63) + 1 && (out[i] & 31) <= (in[i] & 31));
    }
  }
  // flat areas average out to the right level, whatever piece of the screen is redrawn
  uint16_t flat[7], whole[8][8];
  for (uint16_t &v : flat) v = 0xFFFF;
  float sum = 0;
  for (int y = 0; y < 8; y++) {
    uint16_t row[8];
    for (uint16_t &v : row) v = 0xFFFF;
    c.row(whole[y], row, 8, 0, y);
    for (uint16_t v : whole[y]) sum += v & 31;
    uint16_t part[7];
    c.row(part, flat, 7, 1, y);
    for (int i = 0; i < 7; i++) CHECK(part[i] == whole[y][i + 1]);
  }
  CHECK(sum / 64 > 31 * 225 / 255.0f - 0.2f && sum / 64 < 31 * 225 / 255.0f + 0.2f);
  printf("%s\n", fails ? "FAILED" : "color gain: ok");
  return fails != 0;
}
