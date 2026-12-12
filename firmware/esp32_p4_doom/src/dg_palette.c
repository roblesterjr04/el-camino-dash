// Reads the engine's current palette. Plain C: doomtype.h's `boolean` clashes with Arduino.h's in C++.
#include <stdint.h>

#include "doomgeneric.h"
#include "i_video.h"  // colors[256] (CMAP256 build)

void dg_palette_rgb(uint8_t out[256 * 3]) {
  for (int i = 0; i < 256; i++) {
    out[3 * i + 0] = (uint8_t)colors[i].r;
    out[3 * i + 1] = (uint8_t)colors[i].g;
    out[3 * i + 2] = (uint8_t)colors[i].b;
  }
}
