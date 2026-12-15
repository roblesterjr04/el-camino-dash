// AUDIO_STREAM (elc_audio_stream.cpp): the codec, lost frames, and the agreement between a source and the sink.
#include <cmath>
#include <cstdio>
#include <cstring>
#include <deque>
#include <string>
#include <vector>

#include "elc_audio_stream.h"
#include "elc_chan_msg.h"

static int s_fail = 0;
#define CHECK(c)                                                  \
  do {                                                            \
    if (!(c)) {                                                   \
      std::printf("  FAIL %s:%d  %s\n", __FILE__, __LINE__, #c); \
      s_fail++;                                                   \
    }                                                             \
  } while (0)

static std::vector<int16_t> tone(size_t n, double hz = 440, double amp = 12000) {
  std::vector<int16_t> v(n);
  for (size_t i = 0; i < n; i++) v[i] = (int16_t)(amp * std::sin(2 * M_PI * hz * (double)i / 16000.0));
  return v;
}
static std::vector<ElcCanFrame> encode(const std::vector<int16_t> &pcm) {
  ElcStreamEncoder e;
  std::vector<ElcCanFrame> out;
  for (size_t at = 0; at + (size_t)e.need() <= pcm.size();) {
    ElcCanFrame f;
    const int n = e.need();
    e.frame(1, &pcm[at], f);
    at += (size_t)n;
    out.push_back(f);
  }
  return out;
}
static double snr(const std::vector<int16_t> &a, const std::vector<int16_t> &b, size_t from, size_t to) {
  double s = 0, e = 0;
  for (size_t i = from; i < to; i++) {
    s += (double)a[i] * a[i];
    e += ((double)a[i] - b[i]) * ((double)a[i] - b[i]);
  }
  return 10 * std::log10(s / (e + 1e-9));
}

static void test_codec() {
  std::printf("a tone through the codec\n");
  const auto in = tone(16000);
  const auto fr = encode(in);
  CHECK(fr.size() > 1150 && fr.size() < 1165);  // the doc's 1,160 frames a second
  CHECK(fr[0].id == 0x301 && fr[0].len == 8 && fr[0].data[0] == 0 && fr[33].data[0] == 33);
  ElcStreamDecoder d;
  std::vector<int16_t> out;
  int16_t buf[ElcStreamDecoder::kMaxOut];
  for (const auto &f : fr) out.insert(out.end(), buf, buf + d.feed(f.data, buf));
  CHECK(out.size() <= in.size() && out.size() > in.size() - 14);
  const double db = snr(in, out, 200, out.size());
  std::printf("  signal to noise %.1f dB\n", db);
  CHECK(db > 25);
  CHECK(d.missed() == 0 && d.frames() == fr.size());
  // full-scale noise and square waves stay in range and do not upset the sanitizers
  std::vector<int16_t> hard(4000);
  for (size_t i = 0; i < hard.size(); i++) hard[i] = (i / 3) & 1 ? 32767 : -32768;
  for (const auto &f : encode(hard)) d.feed(f.data, buf);
}

static void test_loss() {
  std::printf("lost frames are silence of the same length until the next sync\n");
  const auto in = tone(16000);
  const auto fr = encode(in);
  ElcStreamDecoder d;
  std::vector<int16_t> out;
  int16_t buf[ElcStreamDecoder::kMaxOut];
  for (size_t i = 0; i < fr.size(); i++) {
    if (i == 100 || i == 101 || (i >= 300 && i < 330)) continue;
    const size_t n = d.feed(fr[i].data, buf);
    out.insert(out.end(), buf, buf + n);
    if (i == 200) CHECK(d.feed(fr[i].data, buf) == 0);  // sent twice
  }
  CHECK(d.missed() == 32);
  const size_t sync = 4 * 442;  // frame 128: where it picks up after the first loss
  CHECK(snr(in, out, 200, 1300) > 25);
  bool silent = true;
  for (size_t i = 100 * 14 - 3 * 6 - 6 + 20; i < sync; i++) silent = silent && out[i] == 0;
  CHECK(silent);
  CHECK(snr(in, out, sync + 20, 9 * 442) > 25);   // in time with the original again
  CHECK(snr(in, out, 11 * 442 + 20, out.size()) > 25);
  // joining in the middle: silence, then sound from the next sync
  ElcStreamDecoder j;
  CHECK(j.feed(fr[40].data, buf) == 14 && buf[0] == 0 && buf[13] == 0 && j.missed() == 0);
  // a restart far away does not fill minutes of silence
  CHECK(j.feed(fr[40 + 120].data, buf) == 8);
}

// ---- a small bus: the center (1), the audio card (0x14) and another node (9)
struct Out : ElcStreamOut {
  bool ok = true, playing = false;
  uint32_t hz = 0, starts = 0, stops = 0;
  uint8_t level = 0;
  size_t samples = 0;
  std::string why;
  bool allowed() override { return ok; }
  void start(uint32_t r, uint8_t l, uint8_t, bool restart) override {
    hz = r;
    level = l;
    playing = true;
    if (restart) starts++;
  }
  void write(const int16_t *, size_t n) override { samples += n; }
  void stop(uint8_t, const char *w, uint32_t, uint32_t) override {
    playing = false;
    stops++;
    why = w;
  }
};
struct Peer {
  ElcChannels ch;
  ElcStreamSource src;
  ElcStreamEncoder enc;
};
static std::deque<ElcCanFrame> s_bus;
static bool put(const ElcCanFrame &f, void *) {
  s_bus.push_back(f);
  return true;
}
static uint32_t s_now = 1000;
static Peer s_a, s_b;
static ElcChannels s_card;
static ElcStreamSink s_sink;
static Out s_out;
static bool s_cut = false;  // the card hears nothing

static void hear(const ElcChTransfer &t, void *ctx) {
  Peer *p = (Peer *)ctx;
  p->src.transfer(t, p->ch.node(), s_now);
}
static void card_hear(const ElcChTransfer &t, void *) {
  if (t.for_me(s_card.node())) s_sink.transfer(t, s_now);
}
/** ms milliseconds, a frame a ms from whoever has the stream (close enough to 1,160/s). */
static void run(int ms) {
  while (ms--) {
    s_now++;
    for (Peer *p : {&s_a, &s_b}) {
      p->ch.poll(s_now);
      p->src.poll(p->ch, s_now);
      if (!p->src.open()) continue;
      int16_t pcm[14] = {0};
      ElcCanFrame f;
      p->enc.frame(p->ch.node(), pcm, f);
      put(f, nullptr);
    }
    s_card.poll(s_now);
    s_sink.tick(s_now);
    while (!s_bus.empty()) {
      const ElcCanFrame f = s_bus.front();
      s_bus.pop_front();
      s_a.ch.feed(f, s_now);
      s_b.ch.feed(f, s_now);
      if (s_cut) continue;
      s_card.feed(f, s_now);
      s_sink.frame(f, s_now);
    }
  }
}

static void test_agreement() {
  std::printf("open, renew, refuse, take over, close\n");
  ElcNetAnnounce me;
  me.type = ELC_TYPE_DISPLAY;
  s_a.ch.begin(1, me, put, nullptr);
  s_b.ch.begin(9, me, put, nullptr);
  s_a.ch.onTransfer(hear, &s_a);
  s_b.ch.onTransfer(hear, &s_b);
  me.type = ELC_TYPE_AUDIO_SINK;
  s_card.begin(0x14, me, put, nullptr);
  s_card.onTransfer(card_hear, nullptr);
  s_sink.begin(&s_card, &s_out);

  run(500);
  CHECK(s_sink.owner() == 0 && !s_a.src.open());
  s_a.src.want(true, ELC_STREAM_16K, 1, 80);
  run(100);
  CHECK(s_sink.owner() == 1 && s_a.src.open() && s_out.playing && s_out.hz == 16000 && s_out.level == 80);
  CHECK(s_out.samples > 80 * 13);
  run(70000);  // well past the 30 s limit: renewed all along, as one stream
  CHECK(s_sink.owner() == 1 && s_a.src.open() && s_out.starts == 1 && s_out.stops == 0);

  s_b.src.want(true, ELC_STREAM_8K, 1);  // same priority: the first keeps it
  run(3000);
  CHECK(s_sink.owner() == 1 && s_a.src.open() && !s_b.src.open() && s_out.starts == 1);
  s_b.src.want(false);
  run(50);
  CHECK(s_sink.owner() == 1 && s_a.src.open());  // closing what it never had does not close ours
  s_b.src.want(true, ELC_STREAM_8K, 2);  // a higher one takes it
  run(100);
  CHECK(s_sink.owner() == 9 && s_b.src.open() && !s_a.src.open() && s_out.hz == 8000);
  s_b.src.want(false);
  run(1200);
  CHECK(s_sink.owner() == 1 && s_a.src.open());  // and ours comes back by itself

  s_out.ok = false;  // a call
  run(50);
  CHECK(s_sink.owner() == 0 && !s_a.src.open() && s_out.why == "a call");
  run(3000);
  CHECK(!s_a.src.open());
  s_out.ok = true;
  run(1200);
  CHECK(s_a.src.open());

  s_cut = true;  // the card is gone for a while
  run(300);
  CHECK(s_sink.owner() == 0 && s_out.why == "no frames" && !s_out.playing);
  s_cut = false;
  run(6000);
  CHECK(s_sink.owner() == 1 && s_out.playing);

  s_a.src.want(false);
  CHECK(!s_a.src.open());
  run(50);
  CHECK(s_sink.owner() == 0 && s_out.why == "closed" && !s_out.playing);
}

int main() {
  test_codec();
  test_loss();
  test_agreement();
  std::printf(s_fail ? "FAILED (%d)\n" : "all ok\n", s_fail);
  return s_fail ? 1 : 0;
}
