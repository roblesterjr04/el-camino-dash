#pragma once

// Doom's sound effects as one 16 kHz mono signal (doom_sound.c, built when FEATURE_SOUND is defined). The engine starts
// and stops them from its own task; whoever plays them calls doom_sound_mix() from another. No music yet.

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define DOOM_SOUND_RATE 16000

/** The next n samples. False when nothing sounds (pcm is then silence). */
int doom_sound_mix(int16_t *pcm, size_t n);
/** Cuts every sound (leaving the game). */
void doom_sound_silence(void);
/** Effects held in memory, and how many were started since the start. */
int doom_sound_cached(void);
unsigned doom_sound_started(void);

/** The platform's lock between the two tasks (nothing in a single-threaded build). */
void doom_sound_lock(void);
void doom_sound_unlock(void);

#ifdef __cplusplus
}
#endif
