#pragma once

// Doom on the center screen: an Easter egg built only into the display-*-doom envs (ELC_DOOM=1; doomgeneric is GPL-2.0,
// see ../../esp32_p4_doom/README.md). Everything here is a no-op in the normal envs.
//
// Start: a 3 s hold on the speedometer (the left screen sends a start request, 0x4C0), a paired Bluetooth gamepad's
// Start + Select held for 2 s, or `doom` on the serial console. It starts only while parked: fresh sensor data under
// 1 mph (a bench that has never had sensor data counts as parked), no reverse, no call card and no unacknowledged
// caution or warning. The IWAD comes from the TF card's root. The first start after a restart loads it (some 30 s)
// behind a loading screen.
// Stop: Doom's own Quit Game, the console's right knob held, the gamepad's Home button, `doom stop`, or by itself at
// 2 mph, on lost sensor data, demo drive, reverse, a call or a caution / warning. Stopping pauses the game; the next
// start carries on where it left off. An engine error stops it until the next restart.
//
// While it runs the console forwards its remote and knobs (0x213 bit5, 0x4C0) and the center draws Doom straight into
// the panel's framebuffers (p4_screen direct mode, as the rear camera does). The side screens keep their gauges.

#include <stddef.h>
#include <stdint.h>

#include <elc_can_codec.h>

#if defined(ELC_DOOM) && ELC_DOOM

bool center_doom_running();
/** One loop pass while running: the lock checks, the input, one engine tick and its frame. */
void center_doom_loop(uint32_t now_ms);
/** Starts (or resumes) the game if allowed; otherwise false with the reason in why. */
bool center_doom_request(const char *who, char *why, size_t n);
void center_doom_stop(const char *why);
/** 0x4C0 from the console, or the left screen's start request (called from the CAN frame handler, in the loop task). */
void center_doom_game_input(const ElcCanGameInput &g);
/** Console: `doom`, `doom stop`, `doom status`. False when not a doom command. */
bool center_doom_command(const char *line, char *reply, size_t n);

/** A gamepad's state (center_pad.cpp), in Doom's terms. */
struct DoomPadState {
  bool connected = false;
  float lx = 0, ly = 0, rx = 0;  // sticks, -1..1, + right / down
  bool up = false, down = false, left = false, right = false;  // d-pad
  bool fire = false, use = false, run = false, strafe_l = false, strafe_r = false;
  bool start = false, select = false, home = false;
  bool next_weapon = false, prev_weapon = false;
};
void center_doom_pad(const DoomPadState &s);

#else

inline bool center_doom_running() { return false; }
inline void center_doom_loop(uint32_t) {}
inline void center_doom_game_input(const ElcCanGameInput &) {}
inline bool center_doom_command(const char *, char *, size_t) { return false; }

#endif
