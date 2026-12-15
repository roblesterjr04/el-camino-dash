// Headless doomgeneric back end for the PC: runs the firmware's engine build and scaler (firmware/esp32_p4_doom) on a
// virtual clock, presses scripted keys and writes the round panel's framebuffer as PPM files.
//
//   host IWAD PANEL_W PANEL_H MODE OUTDIR "ms:key:down ..." "ms ms ..."
//   down: 1 press, 0 release, 2 a tap as the firmware sends one (both at once, through doom_keys.h).
//   MODE: fit | fill. key: up down left right fire use enter esc tab strafel strafer, or one character.
//   DOOM_WAV=file in the environment also writes the sound effects, 16 kHz mono (doom_sound.c).
//   Each shot ms writes OUTDIR/shot_<ms>.ppm at the first frame drawn at or after that time; exits after the last.
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "doom_keys.h"
#include "doom_scale.h"
#include "doom_sound.h"
#include "doomgeneric.h"
#include "doomkeys.h"
#include "doomstat.h"
#include "i_video.h"

static uint32_t s_now;  // virtual milliseconds
static doom_scaler_t s_scaler;
static uint16_t *s_fb;
static const char *s_outdir;

typedef struct { uint32_t ms; unsigned char key; int down; } ev_t;
static ev_t s_ev[256];
static int s_nev, s_iev;
static uint32_t s_shots[64];
static int s_nshots, s_ishot;

static unsigned char key_code(const char *name) {
  static const struct { const char *n; unsigned char k; } names[] = {
      {"up", KEY_UPARROW}, {"down", KEY_DOWNARROW}, {"left", KEY_LEFTARROW}, {"right", KEY_RIGHTARROW},
      {"fire", KEY_FIRE}, {"use", KEY_USE}, {"enter", KEY_ENTER}, {"esc", KEY_ESCAPE}, {"tab", KEY_TAB},
      {"strafel", KEY_STRAFE_L}, {"strafer", KEY_STRAFE_R}, {"run", KEY_RSHIFT}};
  for (size_t i = 0; i < sizeof(names) / sizeof(names[0]); i++)
    if (!strcmp(names[i].n, name)) return names[i].k;
  if (strlen(name) == 1) return (unsigned char)name[0];
  fprintf(stderr, "unknown key %s\n", name);
  exit(2);
}

static void write_shot(uint32_t ms) {
  char path[512];
  snprintf(path, sizeof(path), "%s/shot_%06u.ppm", s_outdir, (unsigned)ms);
  FILE *f = fopen(path, "wb");
  if (!f) { perror(path); exit(1); }
  const int w = s_scaler.panel_w, h = s_scaler.panel_h;
  fprintf(f, "P6\n%d %d\n255\n", w, h);
  const double cx = (w - 1) / 2.0, cy = (h - 1) / 2.0, r = (w < h ? w : h) / 2.0;
  for (int y = 0; y < h; y++) {
    for (int x = 0; x < w; x++) {
      unsigned char px[3];
      const double dx = x - cx, dy = y - cy;
      if (dx * dx + dy * dy > r * r) {
        // Outside the round glass: the bezel.
        px[0] = px[1] = px[2] = 28;
      } else {
        const uint16_t c = s_fb[(size_t)y * w + x];
        px[0] = (unsigned char)(((c >> 11) & 0x1F) * 255 / 31);
        px[1] = (unsigned char)(((c >> 5) & 0x3F) * 255 / 63);
        px[2] = (unsigned char)((c & 0x1F) * 255 / 31);
      }
      fwrite(px, 1, 3, f);
    }
  }
  fclose(f);
  printf("shot %s\n", path);
}

void DG_Init(void) {}

void DG_DrawFrame(void) {
  uint8_t rgb[256 * 3];
  uint16_t pal[256];
  for (int i = 0; i < 256; i++) {
    rgb[3 * i] = colors[i].r;
    rgb[3 * i + 1] = colors[i].g;
    rgb[3 * i + 2] = colors[i].b;
  }
  doom_palette_to_rgb565(rgb, pal);
  doom_scaler_draw(&s_scaler, (const uint8_t *)DG_ScreenBuffer, pal, s_fb);
  while (s_ishot < s_nshots && s_now >= s_shots[s_ishot]) {
    write_shot(s_shots[s_ishot++]);
  }
  if (s_ishot >= s_nshots) exit(0);
}

// ---- the sound effects into a WAV, in step with the virtual clock
static FILE *s_wav;
static uint32_t s_wav_n;
void doom_sound_lock(void) {}
void doom_sound_unlock(void) {}
static void wav_header(void) {
  const uint32_t bytes = s_wav_n * 2, rate = DOOM_SOUND_RATE, h[11] = {0x46464952, 36 + bytes, 0x45564157, 0x20746d66, 16,
      1 | 1 << 16, rate, rate * 2, 2 | 16 << 16, 0x61746164, bytes};
  fseek(s_wav, 0, SEEK_SET);
  fwrite(h, 4, 11, s_wav);
}
static void wav_end(void) {
  wav_header();
  fclose(s_wav);
  printf("sound: %d effects in memory, %u started, %u samples\n", doom_sound_cached(), doom_sound_started(), (unsigned)s_wav_n);
}
static void wav_run(void) {
  int16_t pcm[16];
  if (!s_wav) return;
  for (; s_wav_n / 16 < s_now; s_wav_n += 16) {
    doom_sound_mix(pcm, 16);
    fwrite(pcm, 2, 16, s_wav);
  }
}

void DG_SleepMs(uint32_t ms) {
  s_now += ms ? ms : 1;
  wav_run();
}
uint32_t DG_GetTicksMs(void) { return s_now; }

int DG_GetKey(int *pressed, unsigned char *key) {
  static doom_keys_t keys;
  for (; s_iev < s_nev && s_ev[s_iev].ms <= s_now; s_iev++) {
    if (s_ev[s_iev].down == 2) doom_keys_tap(&keys, s_ev[s_iev].key);
    else doom_keys_push(&keys, s_ev[s_iev].down, s_ev[s_iev].key);
  }
  return doom_keys_next(&keys, gametic, pressed, key);
}

void DG_SetWindowTitle(const char *title) { (void)title; }

int main(int argc, char **argv) {
  if (argc != 8) {
    fprintf(stderr, "usage: %s IWAD PANEL_W PANEL_H fit|fill OUTDIR EVENTS SHOTS\n", argv[0]);
    return 2;
  }
  const int pw = atoi(argv[2]), ph = atoi(argv[3]);
  s_outdir = argv[5];
  if (doom_scaler_init(&s_scaler, pw, ph, strcmp(argv[4], "fill") ? DOOM_SCALE_FIT : DOOM_SCALE_FILL)) return 1;
  s_fb = calloc((size_t)pw * ph, 2);
  printf("frame %dx%d at (%d,%d) on %dx%d\n", s_scaler.dst_w, s_scaler.dst_h, s_scaler.dst_x, s_scaler.dst_y, pw, ph);

  char *ev = strdup(argv[6]);
  for (char *tok = strtok(ev, " "); tok; tok = strtok(NULL, " ")) {
    char name[32];
    unsigned ms;
    int down;
    if (sscanf(tok, "%u:%31[^:]:%d", &ms, name, &down) != 3) { fprintf(stderr, "bad event %s\n", tok); return 2; }
    s_ev[s_nev++] = (ev_t){ms, key_code(name), down};
  }
  char *sh = strdup(argv[7]);
  for (char *tok = strtok(sh, " "); tok; tok = strtok(NULL, " ")) s_shots[s_nshots++] = (uint32_t)atoi(tok);

  if (getenv("DOOM_WAV") && (s_wav = fopen(getenv("DOOM_WAV"), "wb"))) {
    wav_header();
    atexit(wav_end);
  }

  char *dargv[] = {"doom", "-iwad", argv[1], NULL};
  doomgeneric_Create(3, dargv);
  int use = 0, weapon = -1;
  for (;;) {
    doomgeneric_Tick();
    const player_t *p = &players[consoleplayer];
    if (gamestate != GS_LEVEL || demoplayback) continue;
    if (p->usedown && !use) printf("%u use\n", (unsigned)s_now);
    use = p->usedown;
    if ((int)p->readyweapon != weapon) printf("%u weapon %d\n", (unsigned)s_now, (weapon = (int)p->readyweapon) + 1);
  }
}
