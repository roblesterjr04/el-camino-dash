#ifndef RDS_H
#define RDS_H

// RDS: the program-service name (group 0A / 0B, 8 characters) and radiotext (2A: 64, 2B: 32 characters), put
// together from the tuner's groups. A text is published once every segment of it has come in.
#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
  char ps[9];   // published, trailing spaces cut
  char rt[65];
  char ps_work[8];
  char rt_work[64];
  uint8_t ps_mask;
  uint16_t rt_mask;
  uint8_t rt_ab;    // the text A/B flag: a flip means a new text
  uint8_t rt_end;   // characters up to the end mark (0x0D), 0xFF = none seen
  bool rt_b;        // the text came in 2B groups (32 characters)
  bool changed;     // ps or rt changed since the last rds_take_changed
} rds_state;

void rds_reset(rds_state *r);
/** One group: blocks A..D, block errors (2 bits each, A in 7:6; 3 = uncorrectable). */
void rds_group(rds_state *r, const uint16_t *blocks, uint8_t ble);
bool rds_take_changed(rds_state *r);

#ifdef __cplusplus
}
#endif
#endif
