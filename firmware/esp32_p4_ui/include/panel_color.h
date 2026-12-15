#pragma once

#include <elc_can_codec.h>

/**
 * This screen's own white balance (color_gain.h): loaded from NVS at boot, set live over CAN (0x21A) by
 * tools/screen_color.py, with a test picture of white and greys that goes away by itself when the tool stops.
 */
void panel_color_begin(uint8_t screen, bool (*send)(const ElcCanFrame &f));  // after p4_screen_begin(); ELC_CAN_SCREEN_*
bool panel_color_frame(const ElcCanFrame &f);                              // true = it was for this
void panel_color_poll(uint32_t now_ms);                                    // every loop, before p4_screen_frame()
