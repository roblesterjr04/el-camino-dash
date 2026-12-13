#pragma once

// The time zones the menus offer, with the POSIX rule the center gives to libc (daylight saving works offline).
// The index + 1 goes on CAN (setting 12 in 0x212, byte 7 of 0x220; docs/protocols/can_bus.md), so keep the order and
// add new ones at the end. 0 = another zone (set with the center's `tz` command or on the SD card), or an older center.

#include <stdint.h>
#include <stdio.h>
#include <string.h>

struct ElcTimeZone {
  const char *name;
  const char *posix;
};
static const ElcTimeZone ELC_TIME_ZONES[] = {
    {"Eastern", "EST5EDT,M3.2.0,M11.1.0"},   {"Central", "CST6CDT,M3.2.0,M11.1.0"},
    {"Mountain", "MST7MDT,M3.2.0,M11.1.0"},  {"Arizona", "MST7"},
    {"Pacific", "PST8PDT,M3.2.0,M11.1.0"},   {"Alaska", "AKST9AKDT,M3.2.0,M11.1.0"},
    {"Hawaii", "HST10"},                     {"Atlantic", "AST4ADT,M3.2.0,M11.1.0"},
    {"UTC", "GMT0"},
};
static const uint8_t ELC_TIME_ZONE_COUNT = sizeof(ELC_TIME_ZONES) / sizeof(ELC_TIME_ZONES[0]);

/** The zone number on CAN (1..) for a POSIX rule, or 0 when it is none of these. */
inline uint8_t elc_time_zone_find(const char *posix) {
  for (uint8_t i = 0; posix && i < ELC_TIME_ZONE_COUNT; i++) {
    if (!strcmp(posix, ELC_TIME_ZONES[i].posix)) return (uint8_t)(i + 1);
  }
  return 0;
}
/** A zone's name; for 0 its offset, "UTC-4" or "UTC+5:30". */
inline void elc_time_zone_text(uint8_t zone, int offset_min, char *out, size_t n) {
  if (zone >= 1 && zone <= ELC_TIME_ZONE_COUNT) {
    snprintf(out, n, "%s", ELC_TIME_ZONES[zone - 1].name);
    return;
  }
  const int a = offset_min < 0 ? -offset_min : offset_min;
  if (a % 60) snprintf(out, n, "UTC%c%d:%02d", offset_min < 0 ? '-' : '+', a / 60, a % 60);
  else snprintf(out, n, "UTC%c%d", offset_min < 0 ? '-' : '+', a / 60);
}
