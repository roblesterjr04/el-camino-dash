// Doom's controls on a round touch screen and over the serial console. See README.md for the layout.
#pragma once

#include <stdint.h>

// panel_w/panel_h: touch coordinates are the panel's pixels.
void doom_input_begin(int panel_w, int panel_h, bool touch);

// Reads the touch controller (at most every 10 ms) and the serial port; queues key events.
void doom_input_poll();

// Next queued event (Doom key code from doomkeys.h). Returns false when the queue is empty.
bool doom_input_next(int *pressed, unsigned char *key);
