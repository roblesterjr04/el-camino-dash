// doomgeneric's sound module: the WAD's digital effects (DS* lumps: 8-bit unsigned mono, mostly 11025 Hz) mixed to one
// signal. Every effect is read into memory once at the start, so a shot never waits for the card. Stereo separation is
// dropped (the output is mono); the engine already turns distance into volume.
#ifdef FEATURE_SOUND

#include "doom_sound.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "doomtype.h"
#include "i_sound.h"
#include "w_wad.h"
#include "z_zone.h"

#define VOICES 16  // the engine asks for 8 (snd_channels)
#define PAD 16     // samples of padding at both ends of a DMX lump

typedef struct {
  uint32_t len;   // samples
  uint32_t step;  // samples per output sample, 16.16
  uint8_t pcm[];
} sfx_t;

typedef struct {
  const sfx_t *sfx;  // NULL = free
  uint32_t at;       // the sample being played
  uint32_t frac;     // 0..65535 towards the next one
  int vol;           // 0..127
} voice_t;

static voice_t s_voice[VOICES];
static boolean s_prefix;
static int s_cached;
static unsigned s_started;

// i_sound.c and m_config.c name these whenever sound is built in (they belong to the SDL version).
int use_libsamplerate = 0;
float libsamplerate_scale = 0.65f;

static int lump_of(sfxinfo_t *s) {
  char name[16];
  if (s->link) s = s->link;
  snprintf(name, sizeof(name), "%s%s", s_prefix ? "ds" : "", s->name);
  return W_CheckNumForName(name);
}

static const sfx_t *load(sfxinfo_t *s) {
  if (s->link) s = s->link;
  if (s->driver_data) return (const sfx_t *)s->driver_data;
  const int lump = lump_of(s);
  if (lump < 0) return NULL;
  const int size = W_LumpLength(lump);
  if (size <= 8 + 2 * PAD) return NULL;
  const uint8_t *d = W_CacheLumpNum(lump, PU_STATIC);
  const uint32_t rate = (uint32_t)(d[2] | d[3] << 8);
  uint32_t len = (uint32_t)d[4] | (uint32_t)d[5] << 8 | (uint32_t)d[6] << 16 | (uint32_t)d[7] << 24;
  sfx_t *x = NULL;
  if (d[0] == 3 && d[1] == 0 && rate >= 4000 && rate <= 48000 && len <= (uint32_t)size - 8 && len > 2 * PAD) {
    len -= 2 * PAD;
    x = malloc(sizeof(*x) + len);
  }
  if (x) {
    x->len = len;
    x->step = (uint32_t)(((uint64_t)rate << 16) / DOOM_SOUND_RATE);
    memcpy(x->pcm, d + 8 + PAD, len);
    s->driver_data = x;
    s_cached++;
  }
  W_ReleaseLumpNum(lump);
  return x;
}

static boolean snd_init(boolean prefix) {
  s_prefix = prefix;
  return true;
}
static void snd_shutdown(void) { doom_sound_silence(); }
static int snd_lump(sfxinfo_t *s) { return lump_of(s); }
static void snd_update(void) {}

static void snd_params(int ch, int vol, int sep) {
  (void)sep;
  if (ch < 0 || ch >= VOICES) return;
  doom_sound_lock();
  s_voice[ch].vol = vol;
  doom_sound_unlock();
}

static int snd_start(sfxinfo_t *s, int ch, int vol, int sep) {
  (void)sep;
  if (ch < 0 || ch >= VOICES) return -1;
  const sfx_t *x = load(s);
  doom_sound_lock();
  s_voice[ch] = (voice_t){x, 0, 0, vol};
  doom_sound_unlock();
  if (!x) return -1;
  s_started++;
  return ch;
}

static void snd_stop(int ch) {
  if (ch < 0 || ch >= VOICES) return;
  doom_sound_lock();
  s_voice[ch].sfx = NULL;
  doom_sound_unlock();
}

static boolean snd_playing(int ch) { return ch >= 0 && ch < VOICES && s_voice[ch].sfx != NULL; }

static void snd_cache(sfxinfo_t *s, int n) {
  for (int i = 0; i < n; i++) load(&s[i]);
}

static snddevice_t s_devices[] = {SNDDEVICE_SB, SNDDEVICE_PAS, SNDDEVICE_GUS, SNDDEVICE_WAVEBLASTER,
                                  SNDDEVICE_SOUNDCANVAS, SNDDEVICE_AWE32};
sound_module_t DG_sound_module = {s_devices, sizeof(s_devices) / sizeof(s_devices[0]),
                                  snd_init, snd_shutdown, snd_lump, snd_update, snd_params,
                                  snd_start, snd_stop, snd_playing, snd_cache};

// ---- music: none yet; i_sound.c wants a module that answers

static boolean mus_init(void) { return true; }
static void mus_none(void) {}
static void mus_volume(int v) { (void)v; }
static void *mus_register(void *d, int n) { (void)d; (void)n; return NULL; }
static void mus_unregister(void *h) { (void)h; }
static void mus_play(void *h, boolean loop) { (void)h; (void)loop; }
static boolean mus_playing(void) { return false; }
music_module_t DG_music_module = {s_devices, sizeof(s_devices) / sizeof(s_devices[0]), mus_init, mus_none, mus_volume,
                                  mus_none, mus_none, mus_register, mus_unregister, mus_play, mus_none, mus_playing, NULL};

// ---- the player's side

int doom_sound_mix(int16_t *pcm, size_t n) {
  int any = 0;
  memset(pcm, 0, n * sizeof(*pcm));
  doom_sound_lock();
  for (size_t i = 0; i < n; i++) {
    int32_t sum = 0;
    for (int k = 0; k < VOICES; k++) {
      voice_t *v = &s_voice[k];
      const sfx_t *x = v->sfx;
      if (!x) continue;
      any = 1;
      const int32_t a = ((int32_t)x->pcm[v->at] - 128) * 256;
      const int32_t b = v->at + 1 < x->len ? ((int32_t)x->pcm[v->at + 1] - 128) * 256 : 0;
      sum += (a + (int32_t)(((int64_t)(b - a) * v->frac) >> 16)) * v->vol / 127;
      v->frac += x->step;
      v->at += v->frac >> 16;
      v->frac &= 0xFFFF;
      if (v->at >= x->len) v->sfx = NULL;
    }
    // Several loud sounds at once: above 3/4 of full scale the rest is squeezed into what is left, then cut.
    const int32_t knee = 24576;
    if (sum > knee) sum = knee + (sum - knee) / 4;
    if (sum < -knee) sum = -knee + (sum + knee) / 4;
    pcm[i] = (int16_t)(sum > 32767 ? 32767 : (sum < -32768 ? -32768 : sum));
  }
  doom_sound_unlock();
  return any;
}

void doom_sound_silence(void) {
  doom_sound_lock();
  memset(s_voice, 0, sizeof(s_voice));
  doom_sound_unlock();
}

int doom_sound_cached(void) { return s_cached; }
unsigned doom_sound_started(void) { return s_started; }

#endif
