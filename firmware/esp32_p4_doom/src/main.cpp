// Doom on a round ESP32-P4 display: doomgeneric's platform layer (DG_*) for the cluster's MIPI panels.
//
// Boot: panel (esp32_p4_common's create_tsps_display), touch, TF card, the IWAD (TF card first, then the "wad" flash
// partition), then the engine. Each frame: 320×200 palette indices → scaled RGB565 in the DSI framebuffer.
#include <Arduino.h>
#include <Arduino_GFX_Library.h>
#include <SD_MMC.h>
#include <esp_heap_caps.h>

#include <display_setup.h>
#include <p4_touch.h>

#include "doom_input.h"
#include "doom_scale.h"
#include "flash_wad.h"

extern "C" {
#include "doomgeneric.h"
void dg_palette_rgb(uint8_t out[256 * 3]);  // dg_palette.c
}

// The engine recurses through the BSP and the zone code is not shy with the stack.
SET_LOOP_TASK_STACK_SIZE(64 * 1024);

#ifndef DOOM_SCALE_MODE
#define DOOM_SCALE_MODE DOOM_SCALE_FIT
#endif

namespace {

Arduino_GFX *s_gfx = nullptr;
uint16_t *s_fb = nullptr;
doom_scaler_t s_scaler;
uint16_t s_pal565[256];
bool s_sd = false;

constexpr const char *kSdMount = "/sdcard";

// Searched on the TF card's root in this order; the first found is played.
const char *const kIwadNames[] = {"doom2.wad", "plutonia.wad", "tnt.wad", "doom.wad", "doomu.wad", "doom1.wad",
                                  "freedoom2.wad", "freedoom1.wad", "freedm.wad"};

bool mount_sd() {
#if defined(DOOM_HAS_SD_SLOT1) && DOOM_HAS_SD_SLOT1
  if (!SD_MMC.setPins(SDMMC_CLK, SDMMC_CMD, SDMMC_D0, SDMMC_D1, SDMMC_D2, SDMMC_D3)) {
    Serial.println("[doom] TF card: setPins failed");
    return false;
  }
#endif
  if (!SD_MMC.begin(kSdMount, false /* 4-bit */)) {
    Serial.println("[doom] TF card: none (or not readable)");
    return false;
  }
  Serial.printf("[doom] TF card: %llu MB\n", (unsigned long long)(SD_MMC.cardSize() / (1024ull * 1024ull)));
  return true;
}

// Returns a path for -iwad, or nullptr.
const char *find_iwad() {
  static char path[64];
  if (s_sd) {
    for (const char *name : kIwadNames) {
      snprintf(path, sizeof(path), "%s/%s", kSdMount, name);
      FILE *f = fopen(path, "rb");
      if (f) {
        fclose(f);
        return path;
      }
    }
    Serial.println("[doom] no IWAD on the TF card's root");
  }
  size_t size = 0;
  if (flash_wad_mount(&size)) {
    Serial.printf("[doom] IWAD in flash: %u bytes\n", (unsigned)size);
    return FLASH_WAD_PATH;
  }
  return nullptr;
}

void show_message(const char *line1, const char *line2) {
  s_gfx->fillScreen(0x0000);
  s_gfx->setTextColor(0xF800);
  s_gfx->setTextSize(3, 3, 0);
  int16_t x1, y1;
  uint16_t w, h;
  s_gfx->getTextBounds(line1, 0, 0, &x1, &y1, &w, &h);
  s_gfx->setCursor((s_gfx->width() - (int)w) / 2, s_gfx->height() / 2 - 30);
  s_gfx->print(line1);
  s_gfx->setTextColor(0xFFFF);
  s_gfx->setTextSize(2, 2, 0);
  s_gfx->getTextBounds(line2, 0, 0, &x1, &y1, &w, &h);
  s_gfx->setCursor((s_gfx->width() - (int)w) / 2, s_gfx->height() / 2 + 10);
  s_gfx->print(line2);
  s_gfx->flush(true);
}

}  // namespace

// ---- doomgeneric platform layer ----------------------------------------------------------------------------------

extern "C" void DG_Init() {}

extern "C" void DG_DrawFrame() {
  // The palette changes with damage / pickups / the radiation suit; 256 conversions a frame is nothing.
  uint8_t rgb[256 * 3];
  dg_palette_rgb(rgb);
  doom_palette_to_rgb565(rgb, s_pal565);
  doom_scaler_draw(&s_scaler, (const uint8_t *)DG_ScreenBuffer, s_pal565, s_fb);
  s_gfx->flush(true);
  doom_input_poll();
}

extern "C" void DG_SleepMs(uint32_t ms) {
  doom_input_poll();
  delay(ms);
}

extern "C" uint32_t DG_GetTicksMs() { return millis(); }

extern "C" int DG_GetKey(int *pressed, unsigned char *key) { return doom_input_next(pressed, key) ? 1 : 0; }

extern "C" void DG_SetWindowTitle(const char *title) { Serial.printf("[doom] %s\n", title); }

// ---- Arduino ------------------------------------------------------------------------------------------------------

void setup() {
  Serial.begin(115200);
  delay(300);
  Serial.println();
  Serial.println("[doom] El Camino Dash: Doom on the round display");

  s_gfx = create_tsps_display();
  if (!s_gfx) {
    Serial.println("[doom] FATAL: display init failed");
    while (true) delay(1000);
  }
  s_fb = static_cast<Arduino_DSI_Display *>(s_gfx)->getFramebuffer();
  const int w = s_gfx->width(), h = s_gfx->height();
  Serial.printf("[doom] panel %dx%d, PSRAM free %u KB\n", w, h,
                (unsigned)(heap_caps_get_free_size(MALLOC_CAP_SPIRAM) / 1024));
  tsps_backlight_set_level(255);

  if (doom_scaler_init(&s_scaler, w, h, (doom_scale_mode_t)DOOM_SCALE_MODE) != 0) {
    Serial.println("[doom] FATAL: scaler init failed");
    while (true) delay(1000);
  }
  Serial.printf("[doom] frame %dx%d at (%d,%d)\n", s_scaler.dst_w, s_scaler.dst_h, s_scaler.dst_x, s_scaler.dst_y);

  // Touch shares the PMIC's I2C pins (7/8), which display init has already started.
  p4_touch_begin();
  doom_input_begin(w, h, true);

  s_sd = mount_sd();
  const char *iwad = find_iwad();
  if (!iwad) {
    Serial.println("[doom] no IWAD: put doom1.wad on the TF card, or run upload_wad.sh (see README.md)");
    show_message("NO IWAD", "doom1.wad on TF card or upload_wad.sh");
    while (true) delay(1000);
  }
  Serial.printf("[doom] IWAD %s\n", iwad);

  doom_scaler_clear(&s_scaler, s_fb);
  s_gfx->flush(true);

  static char arg0[] = "doom";
  static char arg1[] = "-iwad";
  static char iwad_arg[64];
  snprintf(iwad_arg, sizeof(iwad_arg), "%s", iwad);
  static char *argv[] = {arg0, arg1, iwad_arg, nullptr};
  doomgeneric_Create(3, argv);
  Serial.println("[doom] running. Serial keys: WASD / arrows, F fire, space use, Q/E strafe, enter, esc, tab");
}

void loop() { doomgeneric_Tick(); }
