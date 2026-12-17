// Other modules' firmware updates as the console overhears them (fw_watch.h).
#include "fw_watch.h"

#include <elc_bulk.h>

uint16_t FwWatch::Row::permille() const {
  if (state == State::Done) return 1000;
  if (!chunks) return 0;
  const uint64_t p = (uint64_t)done * 1000u / chunks;
  return (uint16_t)(p > 1000 ? 1000 : p);
}

FwWatch::Row *FwWatch::find(uint8_t node) {
  for (Row &r : _r)
    if (r.state != State::Free && r.node == node) return &r;
  return nullptr;
}

void FwWatch::transfer(const ElcChTransfer &t, uint32_t now_ms) {
  if (t.base != ELC_CH_BULK || !t.len) return;
  const uint8_t src = t.src & 0x1F;
  const uint8_t op = t.data[0];
  if (op == ELC_BULK_INFO) {
    ElcBulkInfo m;
    if (!elc_bulk_decode(t.data, t.len, m) || m.session == ELC_BULK_REFUSED || !m.size) return;
    Row *r = find(src);
    if (!r) {
      for (Row &x : _r)
        if (x.state == State::Free) {
          r = &x;
          break;
        }
      if (!r) {  // full: take the oldest finished one, else the one heard from longest ago
        r = &_r[0];
        for (Row &x : _r)
          if ((x.state != State::Receiving && r->state == State::Receiving) ||
              ((x.state == State::Receiving) == (r->state == State::Receiving) && x.heard_ms < r->heard_ms))
            r = &x;
      }
    }
    if (r->state != State::Receiving || r->session != m.session || r->node != src) r->done = 0;  // a new transfer
    r->state = State::Receiving;
    r->node = src;
    r->session = m.session;
    r->chunks = (m.size + ELC_BULK_CHUNK_BYTES - 1) / ELC_BULK_CHUNK_BYTES;
    r->heard_ms = now_ms;
  } else if (op == ELC_BULK_WANT) {
    ElcBulkWant m;
    Row *r = find(src);
    if (!r || r->state != State::Receiving || !elc_bulk_decode(t.data, t.len, m) || m.session != r->session) return;
    if (m.first > r->done) r->done = m.first > r->chunks ? r->chunks : m.first;  // a repair asks behind: not a step back
    r->heard_ms = now_ms;
  } else if (op == ELC_BULK_END) {
    ElcBulkEnd m;
    Row *r = find(src);
    if (!r || r->state != State::Receiving || !elc_bulk_decode(t.data, t.len, m) || m.session != r->session) return;
    r->state = m.result == ELC_BULK_OK ? State::Done : State::Failed;
    if (r->state == State::Done) r->done = r->chunks;
    r->heard_ms = now_ms;  // END is said three times: the later ones find the row no longer receiving
  }
}

void FwWatch::tick(uint32_t now_ms) {
  for (Row &r : _r) {
    if (r.state == State::Free) continue;
    const uint32_t quiet = now_ms - r.heard_ms;
    if ((r.state == State::Receiving && quiet >= kQuietMs) || (r.state != State::Receiving && quiet >= kShowEndMs))
      r.state = State::Free;
  }
}

bool FwWatch::active() const {
  for (const Row &r : _r)
    if (r.state != State::Free) return true;
  return false;
}

int FwWatch::rows(Row out[kMax]) const {
  int n = 0;
  for (int pass = 0; pass < 2; pass++)
    for (const Row &r : _r)
      if (r.state != State::Free && (r.state == State::Receiving) == (pass == 0)) out[n++] = r;
  return n;
}
