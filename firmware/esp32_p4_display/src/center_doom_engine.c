// Runs doomgeneric so that its exits come back here: Quit Game and I_Error longjmp out of the engine instead of ending
// the program (which would reboot the cluster). Linked with -Wl,--wrap=I_Quit -Wl,--wrap=I_Error (the doom envs).
// Plain C: doomtype.h's `boolean` clashes with Arduino.h's in C++, and longjmp crosses only C frames.
#if defined(ELC_DOOM) && ELC_DOOM

#include <setjmp.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>

#include <freertos/FreeRTOS.h>
#include <freertos/idf_additions.h>
#include <freertos/semphr.h>
#include <freertos/task.h>
#include <esp_heap_caps.h>

#include "d_event.h"
#include "doomgeneric.h"
#include "m_controls.h"
#include "doomstat.h"
#include "i_video.h"

#include "center_doom_engine.h"

static jmp_buf s_jmp;
static int s_inside = 0;
static char s_error[160];

void __real_I_Quit(void);

void __wrap_I_Quit(void) {
  if (s_inside) longjmp(s_jmp, DOOM_ENGINE_QUIT);
  __real_I_Quit();
}

void __wrap_I_Error(char *fmt, ...) {
  va_list ap;
  va_start(ap, fmt);
  vsnprintf(s_error, sizeof(s_error), fmt, ap);
  va_end(ap);
  printf("[doom] engine error: %s\n", s_error);
  if (s_inside) longjmp(s_jmp, DOOM_ENGINE_ERROR);
  abort();
}

static int create_here(int argc, char **argv) {
  const int r = setjmp(s_jmp);
  if (r) {
    s_inside = 0;
    return r;
  }
  s_inside = 1;
  doomgeneric_Create(argc, argv);
  s_inside = 0;
  return DOOM_ENGINE_OK;
}

static int tick_here(void) {
  const int r = setjmp(s_jmp);
  if (r) {
    s_inside = 0;
    return r;
  }
  s_inside = 1;
  doomgeneric_Tick();
  s_inside = 0;
  return DOOM_ENGINE_OK;
}

// The engine runs in a task of its own, for its stack: the renderer recurses through the BSP tree and wants 64 KB, which
// the display cannot spare in internal RAM, so it is in PSRAM and made only when a game first starts. The loop task waits
// while the engine works, so the two never run at once and nothing here needs a lock.
#define ENGINE_STACK (64 * 1024)
static SemaphoreHandle_t s_go, s_done;
static TaskHandle_t s_task;
static int s_argc, s_result;
static char **s_argv;  // set for a create, NULL for a tick

static void engine_task(void *arg) {
  (void)arg;
  for (;;) {
    xSemaphoreTake(s_go, portMAX_DELAY);
    s_result = s_argv ? create_here(s_argc, s_argv) : tick_here();
    xSemaphoreGive(s_done);
  }
}

static int run(int argc, char **argv) {
  s_argc = argc;
  s_argv = argv;
  xSemaphoreGive(s_go);
  xSemaphoreTake(s_done, portMAX_DELAY);
  return s_result;
}

int doom_engine_create(int argc, char **argv) {
  if (!s_go) s_go = xSemaphoreCreateBinary();
  if (!s_done) s_done = xSemaphoreCreateBinary();
  if (!s_go || !s_done ||
      (!s_task && xTaskCreatePinnedToCoreWithCaps(engine_task, "doom", ENGINE_STACK, NULL, uxTaskPriorityGet(NULL), &s_task,
                                                  xPortGetCoreID(), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT) != pdPASS)) {
    snprintf(s_error, sizeof(s_error), "no memory for the engine's task");
    return DOOM_ENGINE_ERROR;
  }
  return run(argc, argv);
}

int doom_engine_tick(void) { return run(0, NULL); }

const char *doom_engine_error(void) { return s_error; }

void doom_engine_turn(int dx) {
  if (!dx) return;
  event_t ev = {0};
  ev.type = ev_mouse;
  ev.data2 = dx;  // G_Responder: mousex = data2 * (sensitivity + 5) / 10, angleturn -= mousex * 8 (default sens 5)
  D_PostEvent(&ev);
}

void doom_engine_bind_extra_keys(void) {
  key_prevweapon = DOOM_KEY_PREV_WEAPON;
  key_nextweapon = DOOM_KEY_NEXT_WEAPON;
}

int doom_engine_gametic(void) { return gametic; }

int doom_engine_menu_active(void) { return menuactive ? 1 : 0; }

extern int messageToPrint;
extern boolean messageNeedsInput;
int doom_engine_menu_question(void) { return messageToPrint && messageNeedsInput ? 1 : 0; }

const uint8_t *doom_engine_frame(void) { return (const uint8_t *)DG_ScreenBuffer; }

void doom_engine_palette(uint8_t out[256 * 3]) {
  for (int i = 0; i < 256; i++) {
    out[3 * i + 0] = (uint8_t)colors[i].r;
    out[3 * i + 1] = (uint8_t)colors[i].g;
    out[3 * i + 2] = (uint8_t)colors[i].b;
  }
}

#endif
