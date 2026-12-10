#ifndef GPS_FIX_H
#define GPS_FIX_H

// One solution from the puck (an NMEA epoch: RMC + GGA + GSA), and the sky (GSV, GSA). No hardware: host-tested.
#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
  uint8_t fix_type;  // 0 none, 2 2D, 3 3D
  bool fix_ok;       // RMC status A (or GGA quality > 0)
  int32_t lat_e7, lon_e7;
  int32_t alt_mm;    // above mean sea level
  uint32_t speed_mm_s;
  uint32_t heading_e5;  // 1e-5 degrees, 0 = north
  bool heading_valid;
  uint8_t sats_used;
  uint16_t pdop_x100;  // 0xFFFF = unknown
  bool time_valid, date_valid;
  uint8_t hour, minute, second;
  uint16_t ms;
  uint32_t unix_s;  // set when time and date are both valid
} gps_fix;

/** Constellation bits of 0x226: GPS, Galileo, GLONASS, BeiDou, QZSS, SBAS. */
#define GPS_C_GPS 0x01u
#define GPS_C_GALILEO 0x02u
#define GPS_C_GLONASS 0x04u
#define GPS_C_BEIDOU 0x08u
#define GPS_C_QZSS 0x10u
#define GPS_C_SBAS 0x20u

typedef struct {
  uint8_t seen;       // satellites in view, all constellations
  uint8_t used_mask;  // GPS_C_* in the solution
} gps_sky;

bool gps_has_fix(const gps_fix *f);
bool gps_has_time(const gps_fix *f);
/** Unix seconds of a UTC date and time; 0 for a date before 2000 or after 2105, or a field out of range. */
uint32_t gps_unix_seconds(uint16_t y, uint8_t mo, uint8_t d, uint8_t h, uint8_t mi, uint8_t s);

#ifdef __cplusplus
}
#endif
#endif
