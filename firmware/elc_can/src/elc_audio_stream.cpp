#include "elc_audio_stream.h"

#include <string.h>

#include "elc_chan_msg.h"

namespace {

const int16_t kStep[89] = {
    7,    8,    9,    10,   11,   12,   13,   14,   16,   17,   19,   21,   23,    25,    28,    31,    34,    37,
    41,   45,   50,   55,   60,   66,   73,   80,   88,   97,   107,  118,  130,   143,   157,   173,   190,   209,
    230,  253,  279,  307,  337,  371,  408,  449,  494,  544,  598,  658,  724,   796,   876,   963,   1060,  1166,
    1282, 1411, 1552, 1707, 1878, 2066, 2272, 2499, 2749, 3024, 3327, 3660, 4026,  4428,  4871,  5358,  5894,  6484,
    7132, 7845, 8630, 9493, 10442, 11487, 12635, 13899, 15289, 16818, 18500, 20350, 22385, 24623, 27086, 29794, 32767};
const int8_t kIndex[8] = {-1, -1, -1, -1, 2, 4, 6, 8};

const uint32_t kAskMs = 1000;      // not granted: ask again
const uint32_t kRefreshMs = 5000;  // granted: renew (the sink's limit is 30 s; this also finds a sink that restarted)
const uint32_t kLostMs = 12000;    // no answer to two renewals

}  // namespace

int16_t ElcAdpcm::decode(uint8_t nibble) {
  const int step = kStep[index];
  int diff = step >> 3;
  if (nibble & 4) diff += step;
  if (nibble & 2) diff += step >> 1;
  if (nibble & 1) diff += step >> 2;
  predictor += nibble & 8 ? -diff : diff;
  if (predictor > 32767) predictor = 32767;
  if (predictor < -32768) predictor = -32768;
  index += kIndex[nibble & 7];
  if (index < 0) index = 0;
  if (index > 88) index = 88;
  return (int16_t)predictor;
}

uint8_t ElcAdpcm::encode(int16_t sample) {
  int diff = sample - predictor;
  uint8_t n = 0;
  if (diff < 0) {
    n = 8;
    diff = -diff;
  }
  int step = kStep[index];
  for (uint8_t bit = 4; bit; bit >>= 1, step >>= 1) {
    if (diff >= step) {
      n |= bit;
      diff -= step;
    }
  }
  decode(n);  // follow what the decoder will have
  return n;
}

void ElcStreamEncoder::frame(uint8_t node, const int16_t *pcm, ElcCanFrame &out) {
  out.id = (uint16_t)(ELC_CH_AUDIO_STREAM + (node & 0x1F));
  out.len = 8;
  memset(out.data, 0, sizeof(out.data));
  out.data[0] = _seq;
  const int n = need();
  int at = 1;
  if (n == ELC_STREAM_SYNC_SAMPLES) {
    out.data[1] = (uint8_t)(_s.predictor & 0xFF);
    out.data[2] = (uint8_t)((_s.predictor >> 8) & 0xFF);
    out.data[3] = (uint8_t)_s.index;
    at = 4;
  }
  for (int i = 0; i < n; i++) out.data[at + i / 2] |= (uint8_t)(_s.encode(pcm[i]) << (i & 1 ? 4 : 0));
  _seq++;
}

size_t ElcStreamDecoder::feed(const uint8_t d[8], int16_t *out) {
  const uint8_t seq = d[0];
  size_t n = 0;
  if (_any) {
    const uint8_t gap = (uint8_t)(seq - _next);
    if (gap == 0xFF) return 0;  // the last one again
    if (gap) {
      _synced = false;
      _missed += gap;
      if (gap <= kMaxGap) {
        for (uint8_t s = _next; s != seq; s++) n += (size_t)elc_stream_samples(s);
        memset(out, 0, n * sizeof(int16_t));
      }
    }
  }
  _any = true;
  _next = (uint8_t)(seq + 1);
  _frames++;
  const int count = elc_stream_samples(seq);
  int at = 1;
  if (count == ELC_STREAM_SYNC_SAMPLES) {
    _s.predictor = (int16_t)(uint16_t)(d[1] | d[2] << 8);
    _s.index = d[3] > 88 ? 88 : d[3];
    _synced = true;
    at = 4;
  }
  for (int i = 0; i < count; i++) {
    const uint8_t nib = (uint8_t)(i & 1 ? d[at + i / 2] >> 4 : d[at + i / 2] & 0x0F);
    out[n++] = _synced ? _s.decode(nib) : (int16_t)0;
  }
  return n;
}

// ---- the sending side

void ElcStreamSource::want(bool on, uint8_t rate, uint8_t priority, uint8_t level_pct) {
  if (!on) {
    _close = _close || (_want && _asked);
    _want = false;
    _open = false;
    return;
  }
  if (!_want) _asked = false;  // ask at the next poll
  _want = true;
  _rate = rate;
  _prio = priority;
  _level = level_pct;
}

void ElcStreamSource::transfer(const ElcChTransfer &t, uint8_t node, uint32_t now_ms) {
  ElcAudioGrant g;
  if (!_want || !elc_audio_decode(t, g)) return;
  // The answer names the stream's holder: someone else, or nobody, means it is not ours.
  _open = g.node == node && g.codec == ELC_STREAM_CODEC_ADPCM && g.rate == _rate;
  if (_open) _grant_ms = now_ms;
}

void ElcStreamSource::poll(ElcChannels &ch, uint32_t now_ms) {
  const uint8_t sink = ch.findNode(ELC_TYPE_AUDIO_SINK);
  if (_close) {
    _close = false;
    if (sink) {
      ElcAudioStreamClose c;
      c.dest = sink;
      ElcChWriter w;
      elc_audio_encode(c, w);
      ch.send(ELC_CH_AUDIO_CMD, w);
    }
  }
  if (!_want) return;
  if (_open && now_ms - _grant_ms >= kLostMs) _open = false;
  if (!sink || (_asked && now_ms - _ask_ms < (_open ? kRefreshMs : kAskMs))) return;
  _asked = true;
  _ask_ms = now_ms;
  ElcAudioStreamOpen o;
  o.dest = sink;
  o.codec = ELC_STREAM_CODEC_ADPCM;
  o.rate = _rate;
  o.zones_prio = (uint8_t)(_prio & 0x0F);
  o.level = _level;
  ElcChWriter w;
  elc_audio_encode(o, w);
  ch.send(ELC_CH_AUDIO_CMD, w);
}

// ---- the sink

void ElcStreamSink::grant() {
  if (!_ch) return;
  ElcAudioGrant g;
  g.node = _owner;
  g.codec = _owner ? ELC_STREAM_CODEC_ADPCM : 0;
  g.rate = _owner ? _rate : 0;
  ElcChWriter w;
  elc_audio_encode(g, w);
  _ch->send(ELC_CH_AUDIO_CMD, w);
}

void ElcStreamSink::close(const char *why) {
  const uint8_t node = _owner;
  _owner = 0;
  if (_out) _out->stop(node, why, _dec.frames(), _dec.missed());
}

bool ElcStreamSink::transfer(const ElcChTransfer &t, uint32_t now_ms) {
  ElcAudioStreamOpen o;
  ElcAudioStreamClose c;
  if (elc_audio_decode(t, o)) {
    const uint8_t prio = o.zones_prio & 0x0F;
    const bool can = o.codec == ELC_STREAM_CODEC_ADPCM && o.rate <= ELC_STREAM_16K && _out && _out->allowed();
    if (can && (!_owner || _owner == t.src || prio > _prio)) {
      const bool restart = _owner != t.src || _rate != o.rate;
      if (_owner && _owner != t.src) close("a higher priority took it");
      _owner = t.src;
      _rate = o.rate;
      _prio = prio;
      _open_ms = now_ms;
      if (restart) {
        _dec.reset();
        _heard = false;
        _frame_ms = now_ms;
      }
      _out->start(elc_stream_rate_hz(o.rate), o.level, prio, restart);
    } else if (_owner == t.src) {
      close("refused");
    }
    grant();
    return true;
  }
  if (elc_audio_decode(t, c)) {
    if (_owner && _owner == t.src) {
      close("closed");
      grant();
    }
    return true;
  }
  return false;
}

bool ElcStreamSink::frame(const ElcCanFrame &f, uint32_t now_ms) {
  if ((f.id & ~0x1F) != ELC_CH_AUDIO_STREAM) return false;
  if (!_owner || (f.id & 0x1F) != _owner || f.len != 8) return true;
  _heard = true;
  _frame_ms = now_ms;
  int16_t pcm[ElcStreamDecoder::kMaxOut];
  const size_t n = _dec.feed(f.data, pcm);
  if (n && _out) _out->write(pcm, n);
  return true;
}

void ElcStreamSink::tick(uint32_t now_ms) {
  if (!_owner) return;
  const char *why = nullptr;
  if (_out && !_out->allowed()) why = "a call";
  else if (now_ms - _frame_ms >= (_heard ? kQuietMs : kGraceMs)) why = "no frames";
  else if (now_ms - _open_ms >= kRenewMs) why = "not renewed";
  if (!why) return;
  close(why);
  grant();
}
