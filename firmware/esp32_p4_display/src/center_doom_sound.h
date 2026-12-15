#pragma once

#include <stddef.h>

/**
 * Doom's sound effects to the car's speakers: mixed here at 16 kHz mono (esp32_p4_doom/src/doom_sound.c) and streamed
 * over CAN to the audio card (AUDIO_STREAM, docs/protocols/can_channels.md), about a third of the bus while a game runs.
 * Without an audio card, or while it refuses (a call), the game is silent and everything else is the same.
 */

/** A game starts / ends. Loop task. */
void center_doom_sound_start();
void center_doom_sound_stop();
/** For `doom status`. */
void center_doom_sound_describe(char *out, size_t n);
