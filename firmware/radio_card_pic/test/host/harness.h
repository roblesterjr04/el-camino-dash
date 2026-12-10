#ifndef HARNESS_H
#define HARNESS_H

// The radio card on a fake bus with a fake tuner, for test_radio.cpp. Plain names only: the C++ side includes the
// protocol library, whose names the card's C header would clash with.
#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/** Power on in `slot` (EEPROM kept unless h_wipe). */
void h_boot(uint8_t slot);
void h_wipe(void);
/** Advance ms milliseconds, 1 ms at a time (bus drains 4 frames a ms, 48-frame queue). */
void h_run(uint32_t ms);
uint32_t h_now(void);
/** A transfer from another node: id = channel base + its node. */
void h_inject(uint16_t id, const uint8_t *p, uint8_t n);
/** A raw frame (a heartbeat). */
void h_frame(uint16_t id, const uint8_t *data, uint8_t len);

/** Frames the card sent, in order. */
int h_count(void);
void h_get(int i, uint16_t *id, uint8_t *data, uint8_t *len);
void h_clear(void);
int h_overflows(void);  // frames sent with the queue full (must stay 0)

bool h_ret(void);  // the RET buffer
uint8_t h_node(void);
// the fake tuner
int h_si_starts(void);
int h_si_stops(void);
bool h_si_stop_clocks(void);
uint8_t h_si_band(void);
uint8_t h_si_region(void);
uint32_t h_si_khz(void);
bool h_si_muted(void);
uint8_t h_si_state(void);
// the card
uint32_t h_khz(void);
uint8_t h_rail(void);
bool h_led_tuned(void);
bool h_led_stereo(void);
const char *h_ps(void);
const char *h_rt(void);

#ifdef __cplusplus
}
#endif
#endif
