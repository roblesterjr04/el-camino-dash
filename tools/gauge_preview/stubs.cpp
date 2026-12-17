// Host stand-ins for the few platform hooks the gauge code and LVGL config expect.
#include <stdint.h>
#include <stdlib.h>

static uint32_t g_ms = 0;
extern "C" uint32_t millis(void) { return g_ms; }
void host_set_ms(uint32_t ms) { g_ms = ms; }
extern "C" void *lv_psram_malloc(size_t n) { return malloc(n); }
extern "C" void lv_psram_free(void *p) { free(p); }
extern "C" void *lv_psram_realloc(void *p, size_t n) { return realloc(p, n); }

// The menu's accessory pages ask for the screen's channel node; the preview has none (no accessories heard).
#include <chan_screen.h>
ElcChannels *chan_screen() { return nullptr; }

// No audio card either: silence (the faces and the phone demo get made-up levels).
#include <media_can.h>
bool media_can_levels(uint8_t out[3], uint32_t) {
  out[0] = out[1] = out[2] = 0;
  return false;
}
bool media_can_call_levels(uint8_t out[3], uint32_t) {
  out[0] = out[1] = out[2] = 0;
  return false;
}
