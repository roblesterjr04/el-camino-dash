#include "doom_scale.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

#define SRC_W 320
#define SRC_H 200

int doom_scaler_init(doom_scaler_t *s, int panel_w, int panel_h, doom_scale_mode_t mode) {
  memset(s, 0, sizeof(*s));
  s->panel_w = panel_w;
  s->panel_h = panel_h;

  // The visible glass is the circle inscribed in the panel's shorter side (a 1024×600 panel: its centred 600 circle
  // is not glass, but the same rule keeps the frame inside the middle of it).
  const double d = (double)(panel_w < panel_h ? panel_w : panel_h);
  double scale;
  if (mode == DOOM_SCALE_FILL) {
    // Width fills the circle's diameter: the frame's left and right edges sit on the glass at mid-height.
    scale = d / SRC_W;
  } else {
    // The frame's diagonal equals the diameter, less 1 % so the corner pixels are not on the bezel's edge.
    scale = 0.99 * d / sqrt((double)SRC_W * SRC_W + (double)SRC_H * SRC_H);
    // A whole-number scale within 10 % is crisper (every source pixel the same size): 2× on the 800 panel.
    const double whole = floor(scale);
    if (whole >= 1.0 && whole / scale >= 0.9) {
      scale = whole;
    }
  }

  int w = (int)(SRC_W * scale + 0.5);
  int h = (int)(SRC_H * scale + 0.5);
  if (w < 1 || h < 1) {
    return -1;
  }
  int x = (panel_w - w) / 2;
  int y = (panel_h - h) / 2;

  // Clip to the panel (FILL on a wide panel never clips; on a square one the frame is never taller than the panel).
  int sx0 = 0, sy0 = 0;
  if (x < 0) {
    sx0 = -x;
    w += 2 * x;
    x = 0;
  }
  if (y < 0) {
    sy0 = -y;
    h += 2 * y;
    y = 0;
  }
  if (w > panel_w) w = panel_w;
  if (h > panel_h) h = panel_h;

  s->dst_x = x;
  s->dst_y = y;
  s->dst_w = w;
  s->dst_h = h;
  s->src_x0 = sx0;
  s->src_y0 = sy0;
  s->xmap = (uint16_t *)malloc(sizeof(uint16_t) * (size_t)w);
  s->ymap = (uint16_t *)malloc(sizeof(uint16_t) * (size_t)h);
  if (!s->xmap || !s->ymap) {
    doom_scaler_free(s);
    return -1;
  }
  // Nearest neighbour, sampling each panel pixel's centre.
  for (int i = 0; i < w; i++) {
    int sx = (int)(((double)(i + sx0) + 0.5) / scale);
    s->xmap[i] = (uint16_t)(sx < SRC_W ? sx : SRC_W - 1);
  }
  for (int j = 0; j < h; j++) {
    int sy = (int)(((double)(j + sy0) + 0.5) / scale);
    s->ymap[j] = (uint16_t)(sy < SRC_H ? sy : SRC_H - 1);
  }
  return 0;
}

void doom_scaler_free(doom_scaler_t *s) {
  free(s->xmap);
  free(s->ymap);
  s->xmap = NULL;
  s->ymap = NULL;
}

void doom_palette_to_rgb565(const uint8_t *p, uint16_t pal565[256]) {
  for (int i = 0; i < 256; i++) {
    const uint8_t r = p[3 * i + 0], g = p[3 * i + 1], b = p[3 * i + 2];
    pal565[i] = (uint16_t)(((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3));
  }
}

void doom_scaler_draw(const doom_scaler_t *s, const uint8_t *src, const uint16_t pal565[256], uint16_t *fb) {
  const int w = s->dst_w;
  const uint16_t *xmap = s->xmap;
  int prev_sy = -1;
  uint16_t *prev_row = NULL;
  for (int j = 0; j < s->dst_h; j++) {
    uint16_t *row = fb + (size_t)(s->dst_y + j) * (size_t)s->panel_w + (size_t)s->dst_x;
    const int sy = s->ymap[j];
    if (sy == prev_sy) {
      // Same source row as the line above: copy the converted line instead of converting it again.
      memcpy(row, prev_row, (size_t)w * sizeof(uint16_t));
      continue;
    }
    const uint8_t *line = src + (size_t)sy * SRC_W;
    for (int i = 0; i < w; i++) {
      row[i] = pal565[line[xmap[i]]];
    }
    prev_sy = sy;
    prev_row = row;
  }
}

void doom_scaler_clear(const doom_scaler_t *s, uint16_t *fb) {
  memset(fb, 0, (size_t)s->panel_w * (size_t)s->panel_h * sizeof(uint16_t));
}
