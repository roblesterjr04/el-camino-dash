#pragma once

// Black panel (after Saab's Night Panel): for night driving, every screen goes dark but the center, which shows only
// the speed on black at a backlight just bright enough to read it. The center owns it (0x210 flag bit4, setting 12,
// docs/protocols/can_bus.md); the console toggles it with a long hold of the right ring to the left.
//
// This is the cover: a black panel over the face, the menu and the call card, with the speed when asked. It also
// sets the backlight (elc_backlight_override): `level` while on, the user level again when off.

#include <stdint.h>

#include <elc_gauges.h>

/** Call every loop pass after the gauges and the call card, before fw_overlay_poll() and p4_screen_frame().
 *  on: black panel now. speed: show the speed (the center); false = all black (the side screens). level: the raw
 *  backlight while on (0 = off). fresh / mph: the speed reading. True while the cover shows. */
bool black_panel_poll(bool on, bool speed, int16_t level, GaugeTheme theme, bool fresh, float mph);
