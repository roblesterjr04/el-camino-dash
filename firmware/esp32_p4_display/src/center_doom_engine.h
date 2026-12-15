#pragma once

// The engine's side of center_doom (center_doom_engine.c). C linkage.

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

enum { DOOM_ENGINE_OK = 0, DOOM_ENGINE_QUIT = 1, DOOM_ENGINE_ERROR = 2 };

/** doomgeneric_Create / doomgeneric_Tick, returning DOOM_ENGINE_QUIT for Quit Game and DOOM_ENGINE_ERROR for I_Error
 *  instead of exiting. After an error the engine's state is unknown: do not tick it again. */
int doom_engine_create(int argc, char **argv);
int doom_engine_tick(void);
const char *doom_engine_error(void);
/** Turn by dx "mouse units" this tic (about 160 = a keyboard turn at full speed). */
void doom_engine_turn(int dx);
/** Previous / next weapon keys ('[' and ']'; unbound by default). Call after create. */
#define DOOM_KEY_PREV_WEAPON '['
#define DOOM_KEY_NEXT_WEAPON ']'
void doom_engine_bind_extra_keys(void);
/** Game tics run so far. */
int doom_engine_gametic(void);
int doom_engine_menu_active(void);
/** A yes / no question is up (Quit Game, End Game...): it takes only 'y', 'n' and Esc, not Enter. */
int doom_engine_menu_question(void);
/** The 320×200 palette indices of the last frame, and the palette as 256 × r, g, b. */
const uint8_t *doom_engine_frame(void);
void doom_engine_palette(uint8_t out[256 * 3]);

#ifdef __cplusplus
}
#endif
