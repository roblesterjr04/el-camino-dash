#ifndef RADIO_H
#define RADIO_H

// The radio card's behaviour (docs/hardware/radio_card.md; tools/radio_sim.py sends the same): its menu page (UI
// items 0-26), the presets, the I2S rail's RET (NET RAIL with the audio card), AUDIO_CMD STATUS / MEDIA / NOW
// PLAYING, INPUT keys with no audio card, SYSTEM POWER. Settings are kept in the EEPROM through `store`.
// Portable C: the tuner is si47xx.h, the bus elc_can.h.
#include <stdbool.h>
#include <stdint.h>

#include "elc_can.h"

#ifdef __cplusplus
extern "C" {
#endif

// UI items (radio_sim.py's numbers)
#define R_I_ON 0u
#define R_I_BAND 1u
#define R_I_FREQ 2u
#define R_I_SEEK_UP 3u
#define R_I_SEEK_DN 4u
#define R_I_STATION 5u
#define R_I_TEXT 6u
#define R_I_STEREO 7u
#define R_I_SIGNAL 8u
#define R_I_RECALL 9u
#define R_I_STORE 10u
#define R_I_REGION 11u
#define R_I_RSSI_MIN 12u
#define R_I_SNR_MIN 13u
#define R_I_MEMORY 14u
#define R_I_PRESET0 15u
#define R_PRESETS 12u
#define R_ITEMS (R_I_PRESET0 + R_PRESETS)

// AUDIO_CMD
#define R_AUDIO_STATUS 0x01u
#define R_AUDIO_NOW 0x04u
#define R_AUDIO_MEDIA 0x84u
#define R_SRC_RADIO 2u
#define R_MEDIA_TOGGLE 1u
#define R_MEDIA_PLAY 2u
#define R_MEDIA_PAUSE 3u
#define R_MEDIA_NEXT 4u
#define R_MEDIA_PREV 5u
#define R_MEDIA_TUNE_UP 6u
#define R_MEDIA_TUNE_DOWN 7u
#define R_MEDIA_PRESET_NEXT 8u
#define R_MEDIA_PRESET_PREV 9u
#define R_MEDIA_PRESET_STORE 10u
#define R_MEDIA_SEEK_UP 11u
#define R_MEDIA_SEEK_DOWN 12u
#define R_MEDIA_PRESET_RECALL 13u
// INPUT, SYSTEM
#define R_INPUT_KEY 0x01u
#define R_KEY_PLAY 16u
#define R_KEY_NEXT 17u
#define R_KEY_PREV 18u
#define R_G_CLICK 1u
#define R_G_REPEAT 3u
#define R_SYS_POWER 0x04u

#define R_SETTINGS_SIZE 80u

typedef struct {
  /** EEPROM: read / write `n` bytes at 0. */
  void (*load)(uint8_t *b, uint8_t n);
  void (*save)(const uint8_t *b, uint8_t n);
  /** The RET buffer (74HC125 enable). */
  void (*ret_enable)(bool on);
} radio_cfg;

/** At boot, before the bus: settings from the store (factory defaults if they do not check out). */
void radio_init(const radio_cfg *cfg, uint32_t now_ms);
/** On the bus as `node` in `slot`: the item descriptions and the rail use them. */
void radio_set_node(uint8_t node, uint8_t slot);

/** Every frame heard (the audio card's heartbeat is all it looks at). */
void radio_frame(const elc_frame *f, uint32_t now_ms);
/** elc_net_cfg.on_transfer. */
void radio_transfer(uint16_t base, uint8_t src, const uint8_t *p, uint8_t n, uint8_t total, uint32_t now_ms);
/** elc_net_cfg.describe: QUERY bit 3 (and at boot) sends the page again. */
void radio_describe(uint8_t what);
void radio_poll(uint32_t now_ms);
/** Before a restart: the settings out now. */
void radio_save_now(void);

/** The LEDs: TUNED (off = tuner off, blinking = seeking or starting, on = tuned) and STEREO / RDS. */
bool radio_led_tuned(uint32_t now_ms);
bool radio_led_stereo(void);

// for the host tests
uint32_t radio_khz(void);
uint8_t radio_band(void);
bool radio_is_source(void);
uint8_t radio_rail(void);  // 0 none, 1 requested, 2 granted
const char *radio_ps(void);
const char *radio_rt(void);
/** "101.1 FM" / "1070 AM" */
void radio_fmt_khz(uint32_t khz, char *out);

#ifdef __cplusplus
}
#endif
#endif
