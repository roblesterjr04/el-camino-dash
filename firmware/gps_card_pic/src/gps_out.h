#ifndef GPS_OUT_H
#define GPS_OUT_H

// The puck link and what the card sends, when (docs/hardware/gps_card.md, "CAN messages"):
//   - each solution with a fix (1 Hz for a typical NMEA puck): 0x222 position, 0x223 motion, SENSOR 0 "GPS speed"
//   - once a second, as soon as the solution of a new UTC second arrives: 0x225 time, 0x224 quality, 0x226 status,
//     SENSOR 1-3 (heading, altitude, satellites)
//   - no fix or no puck: every frame still once a second, fix type 0, so receivers know the card is alive
// The SENSOR numbers and names are tools/cards_sim.py's GpsCard (and the STM32 card's), so the center sees this card
// as it saw the simulator. Nothing goes out before the card has a slot. No hardware: host-tested.
#include <stdbool.h>
#include <stdint.h>

#include "elc_can.h"
#include "gps_fix.h"

#ifdef __cplusplus
extern "C" {
#endif

#define GPS_ID_POSITION 0x222u
#define GPS_ID_MOTION 0x223u
#define GPS_ID_QUALITY 0x224u
#define GPS_ID_TIME 0x225u
#define GPS_ID_STATUS 0x226u

// 0x224 flags
#define GPS_Q_FIX_VALID 0x01u
#define GPS_Q_TIME_VALID 0x02u
#define GPS_Q_DATE_VALID 0x04u
#define GPS_Q_UBX 0x08u  // never set here: NMEA only
// 0x225 flags
#define GPS_T_VALID 0x01u

// the fixed frames (gps_card.md): 8 bytes, little-endian
void gps_pack_position(const gps_fix *f, bool valid, elc_frame *out);
void gps_pack_motion(const gps_fix *f, bool valid, elc_frame *out);
void gps_pack_quality(const gps_fix *f, bool valid, bool time_ok, elc_frame *out);
void gps_pack_time(const gps_fix *f, bool time_ok, uint8_t seq, elc_frame *out);
void gps_pack_status(const gps_sky *sky, uint16_t since_fix_s, uint8_t puck, uint16_t fw, uint8_t slot,
                     elc_frame *out);

// ---- the puck: find its baud rate (9600, 38400, 115200, 2.2 s each) until two good sentences come in; back to
// that search after 3 s of silence (unplugged). The UART is the caller's: this asks for the rate to change.
#define PUCK_PROBE_MS 2200u
#define PUCK_SILENT_MS 3000u
void puck_init(void (*set_baud)(uint32_t baud), uint32_t now_ms);
/** Bytes from the puck's UART: complete epochs go to gps_out_fix(). */
void puck_rx(uint8_t b, uint32_t now_ms);
void puck_poll(uint32_t now_ms);
bool puck_heard(uint32_t now_ms);  // a good sentence in the last 3 s
uint32_t puck_baud(void);

// ---- the output
#define GPS_FRESH_MS 2000u  // a solution older than this is no fix
#define GPS_S_SPEED 0u
#define GPS_S_HEADING 1u
#define GPS_S_ALTITUDE 2u
#define GPS_S_SATS 3u
#define GPS_SENSORS 4u

void gps_out_init(uint16_t fw, elc_tx_fn tx, uint32_t now_ms);
/** On the bus as the card in `slot` (elc_net already begun). Before this nothing is sent; fixes are still tracked. */
void gps_out_set_slot(uint8_t slot);
void gps_out_fix(const gps_fix *f, uint32_t now_ms);
void gps_out_poll(uint32_t now_ms);
/** elc_net's describe hook: the four SENSOR DEFINEs, one transfer per poll. */
void gps_out_describe(uint8_t what);
bool gps_out_fix_valid(uint32_t now_ms);
uint8_t gps_out_fix_type(uint32_t now_ms);  // 0, 2 or 3
const gps_fix *gps_out_last(void);

/** The LED: off = nothing from the puck, blinking 2 Hz = searching, steady = 3D fix; IDENTIFY blinks it at 8 Hz. */
bool gps_led(bool heard, bool fix3d, bool identify, uint32_t now_ms);

#ifdef __cplusplus
}
#endif
#endif
