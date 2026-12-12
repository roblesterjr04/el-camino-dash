// Scales Doom's 320×200 8-bit frame into a round panel's RGB565 framebuffer.
//
// Plain C with no Arduino or ESP-IDF headers, so tools/doom_preview compiles the same file on a PC.
#pragma once

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
  // The whole 320×200 frame inside the round glass: the rectangle's corners touch the circle (default).
  DOOM_SCALE_FIT = 0,
  // Taller: the frame fills the panel's width; the status bar's corners and the sky's are cut by the glass.
  DOOM_SCALE_FILL = 1,
} doom_scale_mode_t;

typedef struct {
  int panel_w, panel_h;  // framebuffer size
  int dst_x, dst_y;      // top-left of the scaled frame on the panel
  int dst_w, dst_h;      // scaled frame size (clipped to the panel)
  int src_x0, src_y0;    // first source pixel drawn (non-zero when FILL crops)
  uint16_t *xmap;        // dst_w entries: source column for each panel column
  uint16_t *ymap;        // dst_h entries: source row for each panel row
} doom_scaler_t;

// Computes the layout and the lookup tables (allocated with malloc). Returns 0 on success.
int doom_scaler_init(doom_scaler_t *s, int panel_w, int panel_h, doom_scale_mode_t mode);
void doom_scaler_free(doom_scaler_t *s);

// palette_rgb: 256 × {r, g, b} bytes. Writes RGB565 (native byte order) into pal565[256].
void doom_palette_to_rgb565(const uint8_t *palette_rgb, uint16_t pal565[256]);

// src: 320×200 palette indices. fb: panel_w × panel_h RGB565. Only the frame rectangle is written;
// call doom_scaler_clear() once to blank the rest.
void doom_scaler_draw(const doom_scaler_t *s, const uint8_t *src, const uint16_t pal565[256], uint16_t *fb);
void doom_scaler_clear(const doom_scaler_t *s, uint16_t *fb);

#ifdef __cplusplus
}
#endif
