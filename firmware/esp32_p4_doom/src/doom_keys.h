#pragma once

// The key queue between the controls and doomgeneric's DG_GetKey, with each press held long enough for the game to see.
// Doom reads fire, use and the weapon keys as "is it down?" once per tic, after taking in every waiting key event: a
// press and its release read together never happened. So a release waits until DOOM_KEYS_TICS game tics after its press.
// Plain C, no hardware: the firmware and tools/doom_preview share it.

#include <stdbool.h>
#include <stdint.h>

#define DOOM_KEYS_LEN 64
#define DOOM_KEYS_TICS 2  // the press is in a tic's command by the second one, even when the engine's tic buffer was full

typedef struct {
  struct { uint8_t pressed, key; } q[DOOM_KEYS_LEN];
  int head, tail;
  int down_tic[256];  // the game tic a key's press was handed over in
} doom_keys_t;

static inline void doom_keys_push(doom_keys_t *k, bool pressed, uint8_t key) {
  const int next = (k->head + 1) % DOOM_KEYS_LEN;
  if (next == k->tail) return;
  k->q[k->head].pressed = pressed;
  k->q[k->head].key = key;
  k->head = next;
}

static inline void doom_keys_tap(doom_keys_t *k, uint8_t key) {
  doom_keys_push(k, true, key);
  doom_keys_push(k, false, key);
}

/** The next event for DG_GetKey, or false: none, or a release that must wait. gametic: the engine's. */
static inline bool doom_keys_next(doom_keys_t *k, int gametic, int *pressed, unsigned char *key) {
  if (k->tail == k->head) return false;
  const uint8_t c = k->q[k->tail].key;
  if (k->q[k->tail].pressed) k->down_tic[c] = gametic;
  else if (gametic - k->down_tic[c] < DOOM_KEYS_TICS) return false;
  *pressed = k->q[k->tail].pressed;
  *key = c;
  k->tail = (k->tail + 1) % DOOM_KEYS_LEN;
  return true;
}
