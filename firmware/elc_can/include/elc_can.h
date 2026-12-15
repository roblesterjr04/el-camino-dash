#pragma once

// CAN (TWAI) node for the DigiDash bus: one MCP2562 transceiver per board, 500 kbit/s.
// See docs/protocols/can_bus.md.
//
// Frames are sent single-shot (no hardware retry). Everything on this bus is periodic, so a lost
// frame is replaced by the next one; and with no transceiver fitted (bench) or nobody else on the
// bus, the controller does not sit retransmitting an unacknowledged frame forever. The exception is
// BULK data (0x340 + node), which the controller retries: it is sent only to receivers that asked
// for it (elc_bulk.h), so someone is there to acknowledge it, and the channel protocol's frames (elc_chan.h) and
// the heartbeat while another node is heard on the bus: transfers do not repeat, and one lost frame loses its whole
// transfer. AUDIO_STREAM frames too: one lost frame is a gap of up to 28 ms in the sound.
//
// The driver's transmit queue holds 16 frames. A frame that does not fit waits in a software queue (kSoftTxLen) and goes
// out, in order, from later send() and poll() calls: a burst such as a card's whole settings page (the audio card's is
// about 110 frames) is not cut off at the 16th frame. send() fails when the software queue is full, and for BULK data, which does not wait
// there (its writer tries again). Bus-off empties both queues. send() and poll() belong to one task: there is
// no lock (sendStreamFrame() is the exception).
//
// Build flags: ELC_CAN_TX_PIN / ELC_CAN_RX_PIN (-1 disables CAN on that board).
//
// The USB link (elc_usb_link.h) rides along: while a relay talks to the board, its frames go up the USB port too, and
// frames from the relay arrive through the same handler as the bus's. running() is true while either works.

#include <stddef.h>
#include <stdint.h>

#include "elc_can_codec.h"
#include "elc_can_ids.h"
#include "elc_chan.h"
#include "elc_usb_link.h"

#ifndef ELC_CAN_FW_VERSION
#define ELC_CAN_FW_VERSION 1
#endif

struct ElcCanStats {
  uint32_t tx_ok = 0;
  uint32_t tx_fail = 0;   // queue full or driver not running
  uint32_t rx = 0;
  uint32_t bus_off = 0;   // times the controller went bus-off (and was recovered)
  uint32_t tec = 0;       // transmit / receive error counters at the last poll
  uint32_t rec = 0;
  uint32_t stray_tx_intr = 0;  // classic ESP32: TX interrupts the patched HAL ignored (src/esp32_twai_hal_v1_fix.c)
  bool running = false;    // the CAN controller
};

/** Last heartbeat seen from each node (index = node number). */
struct ElcCanNodeInfo {
  bool seen = false;
  uint32_t last_ms = 0;
  ElcCanHeartbeat hb;
};

class ElcCan {
 public:
  using FrameHandler = void (*)(const ElcCanFrame &f, void *ctx);

  /** Installs and starts the driver. Returns false (and stays inert) when pins are -1 or the driver fails. */
  bool begin(int tx_pin, int rx_pin, uint8_t node, ElcCanNodeType type);

  /** The channel protocol (elc_chan.h): every received frame goes through it, its poll() runs from poll(), it sends
   *  through send(), and the heartbeat's flags bit0 says this node speaks it. Call after begin(). */
  void attachChannels(ElcChannels *ch, const ElcNetAnnounce &me);
  ElcChannels *channels() const { return _chan; }

  /** Every frame received is passed to this handler from poll() (loop context, not an ISR). */
  void onFrame(FrameHandler h, void *ctx) {
    _handler = h;
    _ctx = ctx;
  }

  /** Drains received frames, recovers from bus-off, sends the 1 Hz heartbeat. Call from loop(). */
  void poll();

  bool send(const ElcCanFrame &f);
  /** For a task other than the loop's: one AUDIO_STREAM frame (elc_audio_stream.h) straight into the driver's queue, which
   *  has its own lock, waiting up to wait_ms for room. Not through the software queue or the USB link. */
  bool sendStreamFrame(const ElcCanFrame &f, uint32_t wait_ms);
  /** Free places in the driver's transmit queue (0 when the driver is not running, or while frames wait in the
   *  software queue). Bulk senders (album art) fill only this many per pass, so a full queue is not counted as a
   *  failed send. */
  size_t txFree() const;
  /** The bus or the USB link carries frames. stats().running is the CAN controller alone. */
  bool running() const { return _stats.running || elc_usb_active(); }
  uint8_t node() const { return _node; }
  const ElcCanStats &stats() const { return _stats; }

  /** The uptime in this node's last heartbeat, s: what every other node knows as its uptime. */
  uint32_t sent_uptime_s() const { return _beat_s; }
  /** Node info from heartbeats; seen within max_age_ms. */
  bool nodeAlive(uint8_t node, uint32_t max_age_ms = 3000) const;
  const ElcCanNodeInfo &nodeInfo(uint8_t node) const { return _nodes[node % ELC_CAN_MAX_NODES]; }

  /** One-line summary for bench consoles. */
  void describe(char *out, size_t n) const;

 private:
  void heartbeat(uint32_t now);
  uint32_t _beat_s = 0;
  void deliver(const ElcCanFrame &f, uint32_t now);
  bool bus_send(const ElcCanFrame &f, bool may_wait);
  void drain();
  bool othersHeard() const;

  static const uint16_t kSoftTxLen = 192;
  ElcCanFrame *_q = nullptr;  // kSoftTxLen frames, from begin(): in PSRAM when the board has it (loop task only)
  uint16_t _qh = 0, _qn = 0;  // the software queue: head and count
  bool _bus_heard = false;    // a frame came in from the bus (not the USB link), at _bus_rx_ms
  bool _bus_gone = false;     // it was heard, then went quiet
  uint32_t _bus_rx_ms = 0;

  FrameHandler _handler = nullptr;
  void *_ctx = nullptr;
  uint8_t _node = 0;
  ElcCanNodeType _type = ElcCanNodeType::Unknown;
  uint32_t _last_hb_ms = 0;
  uint32_t _recover_ms = 0;
  bool _recovering = false;
  ElcCanStats _stats;
  ElcCanNodeInfo _nodes[ELC_CAN_MAX_NODES];
  ElcChannels *_chan = nullptr;
};

/** Rev 1 carrier: strap value (0..2) from the two SLOT_ID straps, a grounded pin reads as 1. -1 pin = not strapped.
 *  The node is ELC_CAN_NODE_SLOT0 + that value. */
uint8_t elc_can_read_slot_id(int id0_pin, int id1_pin);

/** Rev 2 slot card: the slot (1 .. 6) from the slot ID pin (slot pin 11, 10k to 3.3 V on the card) on an ADC pin,
 *  0 when no main board pulls it down. The node is elc_can_node_for_card_slot() of it. */
uint8_t elc_can_read_card_slot(int adc_pin);
