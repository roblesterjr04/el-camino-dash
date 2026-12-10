#ifndef ELC_CAN_H
#define ELC_CAN_H

// The parts of the CAN protocol (firmware/elc_can, C++) the PIC cards need, in C for XC8: the frame, slots and node
// numbers, the heartbeat, and the channel protocol's card end (docs/protocols/can_channels.md): transfers framed with
// the tail byte, reassembly of what is sent to the card, NET ANNOUNCE / QUERY / IDENTIFY / RESTART, and the SENSOR
// and UI encodings. Same bytes on the wire as elc_can (each card's test/host checks that against the C++ library).
// Shared by gps_card_pic and radio_card_pic.
//
// XC8 note: int is 16 bits on the PIC18, so anything wider is spelled out as int32_t / uint32_t.
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
  uint16_t id;
  uint8_t len;
  uint8_t data[8];
} elc_frame;

#define ELC_CAN_BITRATE_KBPS 500
#define ELC_ID_HEARTBEAT 0x700u
#define ELC_TYPE_SENSOR 3u
#define ELC_TYPE_SINK 5u
#define ELC_TYPE_RADIO 9u
#define ELC_PRODUCT_GPS 0x0005u
#define ELC_PRODUCT_RADIO 0x0009u

/** Node of the card in rev 2 slot 1 .. 6 (0x14 + slot - 1), or 0. */
uint8_t elc_node_for_slot(uint8_t slot);
/** Slot 1 .. 6 from the slot ID pin in mV (main board resistor against the card's 10k), 0 when nothing pulls it
 *  down (above 2950 mV). */
uint8_t elc_slot_from_mv(uint16_t mv);

/** Heartbeat 0x700 + node: type, fw u16, uptime s u32, flags (bit0 = speaks the channel protocol). */
void elc_heartbeat(uint8_t node, uint8_t type, uint16_t fw, uint32_t uptime_s, elc_frame *out);

void elc_put16(uint8_t *p, uint16_t v);
void elc_put32(uint8_t *p, uint32_t v);
uint16_t elc_get16(const uint8_t *p);
uint32_t elc_get32(const uint8_t *p);

// ---- channels: base + node ----
#define ELC_CH_INPUT 0x040u
#define ELC_CH_SYSTEM 0x060u
#define ELC_CH_SENSOR 0x120u
#define ELC_CH_AUDIO_CMD 0x240u
#define ELC_CH_UI 0x260u
#define ELC_CH_NET 0x3C0u
#define ELC_CH_LOG 0x3E0u
#define ELC_CH_BIT(base) (1UL << ((base) >> 5))

#define ELC_NET_ANNOUNCE 0x01u
#define ELC_NET_QUERY 0x81u
#define ELC_NET_IDENTIFY 0x82u
#define ELC_NET_RESTART 0x83u
#define ELC_NET_RAIL 0x84u
#define ELC_NET_RESTART_MAGIC 0x5Au
#define ELC_NET_Q_ANNOUNCE 0x01u
#define ELC_NET_Q_SENSORS 0x02u
#define ELC_NET_Q_ITEMS 0x08u

#define ELC_SENSOR_DEFINE 0x01u
#define ELC_SENSOR_VALUE 0x02u
#define ELC_SENSOR_OK 0u
#define ELC_SENSOR_NOT_READY 1u
#define ELC_SENSOR_F_LOG 1u
#define ELC_SENSOR_F_GAUGE 2u
#define ELC_Q_SPEED 6u
#define ELC_Q_DISTANCE 10u
#define ELC_Q_ANGLE 13u
#define ELC_Q_COUNT 15u

/** The longest transfer a card sends (the GPS card: a SENSOR DEFINE, 33 + its name; the radio: a UI ITEM with its
 *  options, up to 200). A card sets it with -DELC_CH_MAX_PAYLOAD=n; at most 240. */
#ifndef ELC_CH_MAX_PAYLOAD
#define ELC_CH_MAX_PAYLOAD 64u
#endif
#define ELC_CH_MAX_FRAMES ((ELC_CH_MAX_PAYLOAD + 2u + 6u) / 7u)
/** How much of a received transfer is kept (longer ones are still checked, then handed over cut short). */
#ifndef ELC_RX_KEEP
#define ELC_RX_KEEP 16u
#endif
/** Multi-frame transfers being received at once (one per CAN ID). */
#ifndef ELC_RX_SLOTS
#define ELC_RX_SLOTS 3u
#endif

uint16_t elc_ch_crc16(const uint8_t *p, uint8_t n);
uint16_t elc_ch_crc16_step(uint16_t c, uint8_t b);
/** Frames of one transfer on CAN ID `id`; returns how many (0 = bad length). out holds ELC_CH_MAX_FRAMES. */
uint8_t elc_ch_frames(uint16_t id, const uint8_t *payload, uint8_t len, uint8_t tid, elc_frame *out);

/** A little-endian payload being built (ElcChWriter). */
typedef struct {
  uint8_t b[ELC_CH_MAX_PAYLOAD];
  uint8_t n;
  bool over;
} elc_writer;
void elc_w_init(elc_writer *w);
void elc_w_u8(elc_writer *w, uint8_t v);
void elc_w_u16(elc_writer *w, uint16_t v);
void elc_w_u32(elc_writer *w, uint32_t v);
/** Up to max bytes of s (no terminator). */
void elc_w_text(elc_writer *w, const char *s, uint8_t max);

typedef struct {
  uint8_t sensor, quantity;
  int8_t exponent;
  uint8_t flags;
  uint16_t period_ms;
  int32_t disp_min, disp_max;
  const char *name;  // up to 20 characters
} elc_sensor_define;
void elc_sensor_encode_define(const elc_sensor_define *d, elc_writer *w);
void elc_sensor_encode_value(uint8_t sensor, int32_t value, uint8_t status, elc_writer *w);

// ---- UI (a card's menu page) ----
#define ELC_UI_ITEM 0x01u
#define ELC_UI_VALUE 0x02u
#define ELC_UI_TEXT 0x03u
#define ELC_UI_RESULT 0x04u
#define ELC_UI_SET 0x81u
#define ELC_UI_VIEW 0x82u
#define ELC_UI_TOP 0xFFu  // as a parent: the top of the page; in VIEW: closed
#define ELC_K_GROUP 0u
#define ELC_K_READOUT 1u
#define ELC_K_TOGGLE 2u
#define ELC_K_NUMBER 3u
#define ELC_K_CHOICE 4u
#define ELC_K_ACTION 5u
#define ELC_K_TEXT 6u
#define ELC_F_RO 1u
#define ELC_F_CONFIRM 2u
#define ELC_F_ADV 4u
#define ELC_F_LIVE 8u
#define ELC_F_SETTING 16u
#define ELC_UI_OK 0u
#define ELC_UI_RANGE 1u
#define ELC_UI_READONLY 2u
#define ELC_UI_BUSY 3u
#define ELC_UI_UNKNOWN 4u

typedef struct {
  uint8_t item, parent, kind, flags;
  int8_t exp;
  int32_t lo, hi, step;
  const char *label, *unit;  // unit may be NULL
} elc_ui_item;
/** ITEM: the description, then label \0 unit \0 options (options '\n'-separated, written by `options`, may be
 *  NULL), trailing \0s left out. */
void elc_ui_encode_item(const elc_ui_item *it, void (*options)(elc_writer *w), elc_writer *w);
void elc_ui_encode_value(uint8_t item, int32_t v, elc_writer *w);
void elc_ui_encode_text(uint8_t item, const char *s, elc_writer *w);
void elc_ui_encode_result(uint8_t item, uint8_t result, uint8_t asker, elc_writer *w);

// ---- the card's end of the channels (sensor_card/src/card_net.*: no table of other nodes) ----
typedef bool (*elc_tx_fn)(const elc_frame *f);
typedef uint8_t (*elc_free_fn)(void);
typedef struct {
  uint8_t type;
  uint16_t product, fw;
  uint32_t uid;
  uint32_t produces, consumes;
  uint32_t listens;  // channel bits whose transfers go to on_transfer (NET is always looked at)
  uint8_t slot;
  const char *name;  // up to 24 characters
  elc_tx_fn tx;
  elc_free_fn tx_free;                       // frames the transmit queue still takes
  void (*describe)(uint8_t what);            // QUERY bits 1-3 (and bit1 | bit3 once at boot)
  void (*net_cmd)(uint8_t op, uint8_t arg);  // IDENTIFY (seconds) or RESTART (magic) addressed to this node
  /** A whole transfer from `src`: on a listened channel, or on NET with another opcode (ANNOUNCE, RAIL). p holds
   *  the first n bytes (at most ELC_RX_KEEP) of `total`. Opcodes 0x80 and up are only passed on when byte 1 names
   *  this node or 0. May be NULL. */
  void (*on_transfer)(uint16_t base, uint8_t src, const uint8_t *p, uint8_t n, uint8_t total, uint32_t now);
} elc_net_cfg;

void elc_net_begin(uint8_t node, const elc_net_cfg *cfg);
uint8_t elc_net_node(void);
/** ANNOUNCE's description generation (bumped when the card's items change) and its "factory defaults" flag. */
void elc_net_set_desc(uint8_t generation, bool factory);
/** Every frame heard on the bus. */
void elc_net_feed(const elc_frame *f, uint32_t now_ms);
/** The boot ANNOUNCE, then answers to queries after (node x 8) ms. */
void elc_net_poll(uint32_t now_ms);
/** One transfer on base + node. False (nothing sent) when the queue cannot take all of it. */
bool elc_net_send(uint16_t base, const elc_writer *w);
/** Frames a payload of n bytes takes. */
uint8_t elc_frames_for(uint8_t n);
uint32_t elc_net_in(void);
uint32_t elc_net_out(void);
uint32_t elc_net_dropped(void);

#ifdef __cplusplus
}
#endif
#endif
