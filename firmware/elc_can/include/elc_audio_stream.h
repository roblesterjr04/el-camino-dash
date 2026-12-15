#pragma once

// AUDIO_STREAM (0x300 + node, docs/protocols/can_channels.md): live mono audio over the bus to the audio sink, as
// IMA-ADPCM at 8 or 16 kHz, 14 samples a frame. One stream at a time, granted by the sink.
//
//   ElcStreamEncoder   samples to frames (the node that plays something)
//   ElcStreamSource    asks the sink for the stream, keeps it, and knows when frames may be sent
//   ElcStreamDecoder   frames to samples; lost frames become silence of the same length
//   ElcStreamSink      the sink's side: who holds the stream, its time-outs, and the decoder
//
// No Arduino dependencies: host-tested (test/host/test_elc_audio_stream.cpp).

#include <stddef.h>
#include <stdint.h>

#include "elc_can_codec.h"
#include "elc_chan.h"

static const uint8_t ELC_STREAM_CODEC_ADPCM = 1;
static const uint8_t ELC_STREAM_8K = 0, ELC_STREAM_16K = 1;
static const int ELC_STREAM_FRAME_SAMPLES = 14, ELC_STREAM_SYNC_SAMPLES = 8, ELC_STREAM_SYNC_EVERY = 32;

static inline uint32_t elc_stream_rate_hz(uint8_t rate) { return rate == ELC_STREAM_16K ? 16000u : 8000u; }
static inline int elc_stream_samples(uint8_t seq) {
  return seq % ELC_STREAM_SYNC_EVERY == 0 ? ELC_STREAM_SYNC_SAMPLES : ELC_STREAM_FRAME_SAMPLES;
}

/** IMA-ADPCM's state: the same steps in the encoder and the decoder. */
struct ElcAdpcm {
  int predictor = 0;
  int index = 0;
  uint8_t encode(int16_t sample);
  int16_t decode(uint8_t nibble);
};

class ElcStreamEncoder {
 public:
  void reset() { *this = ElcStreamEncoder(); }
  /** Samples the next frame holds: give frame() exactly this many. */
  int need() const { return elc_stream_samples(_seq); }
  void frame(uint8_t node, const int16_t *pcm, ElcCanFrame &out);

 private:
  ElcAdpcm _s;
  uint8_t _seq = 0;
};

class ElcStreamDecoder {
 public:
  static const int kMaxGap = 64;  // more frames missing than this: a restart, not a loss
  static const int kMaxOut = (kMaxGap + 1) * ELC_STREAM_FRAME_SAMPLES;

  void reset() { *this = ElcStreamDecoder(); }
  /** One frame's 8 bytes into out (kMaxOut samples of room). The result counts the silence that stands in for frames
   *  missing before it, so the sound keeps its time. 0 for a frame sent twice. */
  size_t feed(const uint8_t d[8], int16_t *out);
  uint32_t frames() const { return _frames; }
  uint32_t missed() const { return _missed; }

 private:
  ElcAdpcm _s;
  bool _any = false, _synced = false;
  uint8_t _next = 0;
  uint32_t _frames = 0, _missed = 0;
};

/** The sending side's agreement with the sink. want(), transfer() and poll() in the loop; open() from any task. */
class ElcStreamSource {
 public:
  /** Start asking for a stream (again after a refusal or a loss, once a second), or give it back. */
  void want(bool on, uint8_t rate = ELC_STREAM_16K, uint8_t priority = 1, uint8_t level_pct = 100);
  void transfer(const ElcChTransfer &t, uint8_t node, uint32_t now_ms);
  void poll(ElcChannels &ch, uint32_t now_ms);
  /** The sink granted it: send frames. */
  bool open() const { return _open; }

 private:
  volatile bool _open = false;
  bool _want = false, _close = false, _asked = false;
  uint8_t _rate = ELC_STREAM_16K, _prio = 1, _level = 100;
  uint32_t _ask_ms = 0, _grant_ms = 0;
};

/** Where the sink's samples go (the audio card's engine). */
class ElcStreamOut {
 public:
  virtual ~ElcStreamOut() = default;
  /** A stream may play now (not during a call). */
  virtual bool allowed() = 0;
  /** A new stream, or (restart false) the same one asked for again, perhaps at another level. */
  virtual void start(uint32_t rate_hz, uint8_t level_pct, uint8_t priority, bool restart) = 0;
  virtual void write(const int16_t *pcm, size_t n) = 0;
  virtual void stop(uint8_t node, const char *why, uint32_t frames, uint32_t missed) = 0;
};

class ElcStreamSink {
 public:
  static const uint32_t kQuietMs = 200;     // no frames
  static const uint32_t kGraceMs = 1000;    // ... but the first may take this long after the grant
  static const uint32_t kRenewMs = 30000;   // without another STREAM_OPEN

  void begin(ElcChannels *ch, ElcStreamOut *out) {
    _ch = ch;
    _out = out;
  }
  /** STREAM_OPEN / STREAM_CLOSE. True when it was one of them. */
  bool transfer(const ElcChTransfer &t, uint32_t now_ms);
  /** Every frame received; true when it was a stream frame. */
  bool frame(const ElcCanFrame &f, uint32_t now_ms);
  void tick(uint32_t now_ms);
  /** The node whose stream plays, 0 = none. */
  uint8_t owner() const { return _owner; }

 private:
  void grant();
  void close(const char *why);

  ElcChannels *_ch = nullptr;
  ElcStreamOut *_out = nullptr;
  ElcStreamDecoder _dec;
  uint8_t _owner = 0, _rate = 0, _prio = 0;
  bool _heard = false;
  uint32_t _open_ms = 0, _frame_ms = 0;
};
