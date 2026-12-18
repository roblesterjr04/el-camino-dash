#ifndef SI47XX_H
#define SI47XX_H

// The Si4737 on the RadioCard2 breakout, over I2C (AN332, Si47xx Programming Guide). Digital audio out only: the
// tuner is a slave on the slots' I2S rail (DCLK = BCK, DFS = WS) and takes its reference from DCLK, so it can only be
// powered up while the audio card runs the rail. Nothing here blocks for long: power-up, tune and seek finish in
// si_poll(), which hands back one event at a time.
#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define SI_FM 0u
#define SI_AM 1u
#define SI_WB 2u  // NOAA weather band, 162.400-162.550 MHz (khz in kHz; the chip counts 2.5 kHz steps). No seek
#define SI_US 0u
#define SI_EU 1u

#define SI_OFF 0u
#define SI_POWERING 1u  // POWER_UP sent, waiting for it
#define SI_TUNING 2u
#define SI_SEEKING 3u
#define SI_READY 4u
#define SI_FAILED 5u  // no answer or an error: si_stop, then si_start again

#define SI_EV_NONE 0u
#define SI_EV_TUNED 1u   // a tune or seek finished: khz, valid, rssi, snr
#define SI_EV_RSQ 2u     // once a second while ready: rssi, snr, stereo
#define SI_EV_RDS 3u     // an RDS group: blocks, ble
#define SI_EV_FAILED 4u  // the tuner stopped answering

typedef struct {
  uint8_t what;
  uint32_t khz;
  bool valid, stereo;
  uint8_t rssi, snr;  // dBuV, dB
  uint16_t blocks[4];
  uint8_t ble;  // block errors, 2 bits each: A in 7:6 .. D in 1:0 (3 = uncorrectable)
} si_event;

/** Reset, POWER_UP in `band`, the reference from DCLK, the region's seek band and de-emphasis, then tune to khz
 *  and set the sample rate (48 kHz). The rail's clocks must be running. */
void si_start(uint8_t band, uint8_t region, uint32_t khz, uint8_t rssi_min, uint8_t snr_min, bool muted,
              uint32_t now_ms);
/** Sample rate 0 (only while `clocks` still run), POWER_DOWN, reset held. */
void si_stop(bool clocks);
void si_tune(uint32_t khz, uint32_t now_ms);
/** FM and AM only: the weather band has no seek (radio.c scans its 7 channels itself). */
void si_seek(bool up, uint32_t now_ms);
void si_mute(bool muted);
void si_thresholds(uint8_t rssi_min, uint8_t snr_min);
uint8_t si_state(void);
/** Moves things on; true with one event in ev. */
bool si_poll(uint32_t now_ms, si_event *ev);

// ---- what the driver needs (hw_pic.c on the card, a fake in the host tests)
/** RST: true = held in reset. Rising edge: SCLK must be high (the I2C idles high). */
void si_hw_reset(bool hold);
bool si_hw_write(const uint8_t *b, uint8_t n);
bool si_hw_read(uint8_t *b, uint8_t n);
/** GPO2 / INT asserted (low). */
bool si_hw_int(void);
void si_hw_delay_us(uint16_t us);

#ifdef __cplusplus
}
#endif
#endif
