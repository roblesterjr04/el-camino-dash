#pragma once

// A Bluetooth LE gamepad for Doom on the center screen (ELC_DOOM builds only; no-ops otherwise).
//
// The center's ESP32-C6 co-processor speaks BLE only (no Classic Bluetooth): pads that pair over BLE HID work
// (Xbox Series / One pads with the BLE firmware, 8BitDo pads in their BLE / Xbox mode, most "BLE gamepads"); a
// Switch Pro Controller or a DualShock / DualSense does not (Classic only).
//
// `pad pair` scans 20 s for a gamepad in pairing mode, bonds to the strongest one and remembers it; after that the
// center looks for it whenever it is not connected and reconnects when it wakes. `pad forget` drops it.
// `pad status` says what it is doing. Nothing here runs or scans until a pad has been paired.

#include <stddef.h>

#if defined(ELC_DOOM) && ELC_DOOM

void center_pad_begin();
/** In the loop task: the latest reports, to center_doom_pad(). */
void center_pad_loop();
bool center_pad_command(const char *line, char *reply, size_t n);

#else

inline void center_pad_begin() {}
inline void center_pad_loop() {}
inline bool center_pad_command(const char *, char *, size_t) { return false; }

#endif
