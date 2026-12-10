#ifndef NMEA_H
#define NMEA_H

// NMEA 0183 from the puck: the sentence parser (`$`, fields, `*hh` checksum) and the epoch assembler that turns RMC +
// GGA (+ GSA for the fix mode, PDOP and constellations, GSV for satellites in view) into one gps_fix. Any talker (GP,
// GN, GL, GA, GB, BD, GQ), NMEA 2.3 to 4.11. Ported from gps_card_stm32/src/nmea.* (C++). No hardware: host-tested.
#include <stdbool.h>
#include <stdint.h>

#include "gps_fix.h"

#ifdef __cplusplus
extern "C" {
#endif

#define NMEA_MAX 100u  // NMEA says 82; a little over for receivers whose GSV runs long

typedef struct {
  char buf[NMEA_MAX + 1];
  uint8_t n;
  bool in;
  uint32_t good, bad;
} nmea_parser;

void nmea_parser_init(nmea_parser *p);
/** True when b ended a sentence with a good checksum: p->buf then holds it without the `$` and the `*hh` (valid
 *  until the next byte). A sentence with no checksum is refused (it cannot be told from noise at the wrong baud). */
bool nmea_feed(nmea_parser *p, uint8_t b);

/** Epochs: an epoch is the sentences with one time of day; it completes when RMC and GGA of that time are both in,
 *  or the one of them the puck sends (one not heard for 2.5 s is not waited for, once the stream has run that long). */
void nmea_epoch_init(void);
/** One good sentence (from nmea_feed). Destroys the buffer (splits it into fields). True when it completed an epoch:
 *  *out is the solution. */
bool nmea_epoch_apply(char *s, uint32_t now_ms, gps_fix *out);
/** Satellites in view (GSV) and constellations used (GSA) as of now. */
gps_sky nmea_sky(uint32_t now_ms);

/** For the tests: "4807.038" + 'N' -> 48.1173 degrees in 1e-7. */
bool nmea_coord_e7(const char *field, char hemi, int32_t *out);
/** "123519.25" -> ms of the day, -1 if malformed. */
int32_t nmea_time_ms(const char *field);

#ifdef __cplusplus
}
#endif
#endif
