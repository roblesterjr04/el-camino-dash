// Host tests for fw_watch: following other modules' firmware updates from their INFO / WANT / END.
#include <cstdio>

#include <elc_bulk.h>

#include "fw_watch.h"

static int g_failures = 0;
#define CHECK(cond)                                                 \
  do {                                                              \
    if (!(cond)) {                                                  \
      std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);   \
      g_failures++;                                                 \
    }                                                               \
  } while (0)

static uint8_t g_buf[64];

static ElcChTransfer tr(uint8_t src, size_t n) {
  ElcChTransfer t;
  t.base = ELC_CH_BULK;
  t.src = src;
  t.data = g_buf;
  t.len = n;
  return t;
}
static void info(FwWatch &w, uint8_t src, uint8_t session, uint32_t size, uint32_t now) {
  ElcBulkInfo m;
  m.to = 0x1F;
  m.tag = 0x41;
  m.session = session;
  m.size = size;
  m.crc = 0x12345678;
  w.transfer(tr(src, elc_bulk_encode(m, g_buf, sizeof(g_buf))), now);
}
static void refuse(FwWatch &w, uint8_t src, uint32_t now) {
  ElcBulkInfo m;
  m.to = 0x1F;
  m.session = ELC_BULK_REFUSED;
  m.size = 1000;
  m.why = ELC_BULK_WHY_TARGET;
  w.transfer(tr(src, elc_bulk_encode(m, g_buf, sizeof(g_buf))), now);
}
static void want(FwWatch &w, uint8_t src, uint8_t session, uint32_t first, uint8_t credit, uint32_t now) {
  ElcBulkWant m;
  m.dest = 0x1F;
  m.session = session;
  m.first = first;
  m.credit = credit;
  w.transfer(tr(src, elc_bulk_encode(m, g_buf, sizeof(g_buf))), now);
}
static void end(FwWatch &w, uint8_t src, uint8_t session, uint8_t result, uint32_t now) {
  ElcBulkEnd m;
  m.dest = 0x1F;
  m.session = session;
  m.result = result;
  w.transfer(tr(src, elc_bulk_encode(m, g_buf, sizeof(g_buf))), now);
}

// One card: INFO gives the size, WANTs move it on (a repair behind is not a step back), END ok shows 100 % a while.
static void test_one() {
  FwWatch w;
  FwWatch::Row r[FwWatch::kMax];
  CHECK(!w.active());
  info(w, 0x15, 3, 49216, 1000);  // 9844 chunks
  CHECK(w.active());
  CHECK(w.rows(r) == 1 && r[0].node == 0x15 && r[0].chunks == 9844 && r[0].permille() == 0);
  want(w, 0x15, 3, 4922, 52, 2000);
  w.rows(r);
  CHECK(r[0].permille() == 500);
  want(w, 0x15, 3, 100, 1, 2010);  // a lost frame asked for again
  w.rows(r);
  CHECK(r[0].permille() == 500);
  want(w, 0x15, 2, 9000, 52, 2020);  // another session: not this transfer
  w.rows(r);
  CHECK(r[0].permille() == 500);
  end(w, 0x15, 3, ELC_BULK_OK, 3000);
  end(w, 0x15, 3, ELC_BULK_OK, 3100);  // said three times
  w.tick(3200);
  CHECK(w.rows(r) == 1 && r[0].state == FwWatch::State::Done && r[0].permille() == 1000);
  w.tick(3100 + FwWatch::kShowEndMs);
  CHECK(!w.active());
}

// Two screens at once, a third that refuses (another build) stays out of it; one fails, one goes quiet.
static void test_many() {
  FwWatch w;
  FwWatch::Row r[FwWatch::kMax];
  info(w, 0x02, 1, 4000000, 0);
  info(w, 0x03, 1, 4000000, 5);
  refuse(w, 0x01, 6);
  CHECK(w.rows(r) == 2);
  want(w, 0x02, 1, 400000, 96, 1000);
  end(w, 0x03, 1, ELC_BULK_CRC, 1000);
  CHECK(w.rows(r) == 2 && r[0].node == 0x02 && r[0].state == FwWatch::State::Receiving && r[0].permille() == 500 &&
        r[1].node == 0x03 && r[1].state == FwWatch::State::Failed);
  w.tick(1000 + FwWatch::kShowEndMs);
  CHECK(w.rows(r) == 1 && r[0].node == 0x02);
  w.tick(1000 + FwWatch::kQuietMs);  // the writer gave up on it, or it lost power
  CHECK(!w.active());
}

// A card's app hears the WRITE and resets; its bootloader answers INFO with a new session: one row, from 0.
static void test_restart() {
  FwWatch w;
  FwWatch::Row r[FwWatch::kMax];
  info(w, 0x04, 5, 100000, 0);
  want(w, 0x04, 5, 10000, 52, 500);
  info(w, 0x04, 6, 100000, 2000);
  CHECK(w.rows(r) == 1 && r[0].session == 6 && r[0].permille() == 0);
  // other channels and non-BULK messages are ignored
  ElcChTransfer t = tr(0x04, 1);
  t.base = ELC_CH_UI;
  g_buf[0] = ELC_BULK_END;
  w.transfer(t, 2100);
  CHECK(w.rows(r) == 1 && r[0].state == FwWatch::State::Receiving);
}

int main() {
  test_one();
  test_many();
  test_restart();
  if (g_failures) {
    std::printf("fw_watch: %d failures\n", g_failures);
    return 1;
  }
  std::printf("fw_watch: all tests passed\n");
  return 0;
}
