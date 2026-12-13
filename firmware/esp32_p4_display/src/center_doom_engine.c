// Runs doomgeneric so that its exits come back here: Quit Game and I_Error longjmp out of the engine instead of ending
// the program (which would reboot the cluster). Linked with -Wl,--wrap=I_Quit -Wl,--wrap=I_Error (the doom envs).
// Plain C: doomtype.h's `boolean` clashes with Arduino.h's in C++, and longjmp crosses only C frames.
#if defined(ELC_DOOM) && ELC_DOOM

#include <setjmp.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>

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

int doom_engine_create(int argc, char **argv) {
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

int doom_engine_tick(void) {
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
