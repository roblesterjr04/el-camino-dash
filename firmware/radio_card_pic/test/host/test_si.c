// The Si4737 driver's bytes on I2C against a fake chip (command and property numbers from AN332), and the RDS
// decoder.
#include <stdio.h>
#include <string.h>

#include "rds.h"
#include "si47xx.h"

static int g_fail = 0, g_checks = 0;
#define CHECK(c)                                          \
  do {                                                    \
    g_checks++;                                           \
    if (!(c)) {                                           \
      printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #c); \
      g_fail++;                                           \
    }                                                     \
  } while (0)
#define EQ(a, b)                                                                      \
  do {                                                                                \
    long long _a = (long long)(a), _b = (long long)(b);                               \
    g_checks++;                                                                       \
    if (_a != _b) {                                                                   \
      printf("FAIL %s:%d  %s = %lld, want %lld\n", __FILE__, __LINE__, #a, _a, _b);   \
      g_fail++;                                                                       \
    }                                                                                 \
  } while (0)

// ---- the fake chip

static struct {
  uint8_t w[64][8];
  uint8_t wn[64];
  int nw;
  bool hold;  // RST
  int resets;
  bool intr, dead;
  uint8_t last[8];
  uint16_t freq;  // tuned, chip units
  bool stc;
  int rds_left;
} C;

void si_hw_reset(bool hold) {
  if (C.hold && !hold) C.resets++;
  C.hold = hold;
}
bool si_hw_write(const uint8_t *b, uint8_t n) {
  if (C.dead || C.hold) return false;
  if (C.nw < 64) {
    memcpy(C.w[C.nw], b, n > 8 ? 8 : n);
    C.wn[C.nw++] = n;
  }
  memcpy(C.last, b, n > 8 ? 8 : n);
  if (b[0] == 0x20 || b[0] == 0x40 || b[0] == 0x50) {  // tune (FM, AM, WB)
    C.freq = (uint16_t)(b[2] << 8 | b[3]);
    C.stc = false;
  } else if (b[0] == 0x21 || b[0] == 0x41) {  // seek: lands on 98.3 / 680
    C.freq = b[0] == 0x21 ? 9830 : 680;
    C.stc = false;
  }
  return true;
}
bool si_hw_read(uint8_t *b, uint8_t n) {
  if (C.dead || C.hold) return false;
  memset(b, 0, n);
  b[0] = 0x80;  // CTS
  switch (C.last[0]) {
    case 0x14:  // GET_INT_STATUS
      if (C.stc) b[0] |= 0x01;
      break;
    case 0x22:
    case 0x42:
    case 0x52:  // like the chip: INTACK clears STCINT before the status byte, so it never shows STC here
      if (!C.stc) break;
      if (C.last[1] & 0x01) C.stc = false;
      else b[0] |= 0x01;
      if (n > 5) {
        b[1] = 0x01;  // valid
        b[2] = (uint8_t)(C.freq >> 8);
        b[3] = (uint8_t)C.freq;
        b[4] = 49;
        b[5] = 27;
      }
      break;
    case 0x53:  // WB_RSQ_STATUS: status + 5
      if (n > 6) b[0] |= 0x40;  // status + 5 is all WB answers: more is an ERR here, so a test sees it
      b[4] = 31;
      b[5] = 9;
      break;
    case 0x23:
      if (n > 5) {
        b[3] = 0x80;  // pilot
        b[4] = 47;
        b[5] = 25;
      }
      break;
    case 0x24:
      if (C.rds_left && n > 12) {
        b[1] = 0x01;
        b[3] = (uint8_t)C.rds_left;
        b[4] = 0x12;
        b[5] = 0x34;
        b[6] = 0x00;
        b[7] = 0x01;
        b[10] = 'C';
        b[11] = 'L';
        C.rds_left--;
      }
      break;
    default: break;
  }
  return true;
}
bool si_hw_int(void) { return C.intr; }
void si_hw_delay_us(uint16_t us) { (void)us; }

static void clear(void) {
  const bool hold = C.hold;
  memset(&C, 0, sizeof(C));
  C.hold = hold;
}
static bool wrote(int i, const uint8_t *b, uint8_t n) { return i < C.nw && C.wn[i] == n && !memcmp(C.w[i], b, n); }
static int find_prop(uint16_t p, uint16_t *v) {
  int i;
  for (i = 0; i < C.nw; i++)
    if (C.w[i][0] == 0x12 && C.wn[i] == 6 && (C.w[i][2] << 8 | C.w[i][3]) == p) {
      *v = (uint16_t)(C.w[i][4] << 8 | C.w[i][5]);
      return i;
    }
  return -1;
}

static void test_start_fm(void) {
  si_event ev;
  uint16_t v;
  int at_tune = -1, i;
  static const uint8_t power_up[3] = {0x01, 0x40, 0xB5}, tune[5] = {0x20, 0x00, 0x27, 0x7E, 0x00};
  clear();
  si_start(0, 0, 101100, 20, 3, true, 1000);
  EQ(C.resets, 1);
  CHECK(!C.hold);
  CHECK(wrote(0, power_up, 3));  // FM, GPO2 interrupt out, no crystal, digital audio
  EQ(si_state(), SI_POWERING);
  CHECK(!si_poll(1100, &ev));
  EQ(C.nw, 1);
  CHECK(!si_poll(1120, &ev));  // configured and tuning
  EQ(si_state(), SI_TUNING);
  CHECK(find_prop(0x0201, &v) >= 0 && v == 32000);
  CHECK(find_prop(0x0202, &v) >= 0 && v == 0x1060);
  CHECK(find_prop(0x0102, &v) >= 0 && v == 0);
  CHECK(find_prop(0x4001, &v) >= 0 && v == 3);  // starts muted
  CHECK(find_prop(0x1100, &v) >= 0 && v == 2);  // 75 us (US)
  CHECK(find_prop(0x1400, &v) >= 0 && v == 8790);
  CHECK(find_prop(0x1401, &v) >= 0 && v == 10790);
  CHECK(find_prop(0x1402, &v) >= 0 && v == 20);
  CHECK(find_prop(0x1502, &v) >= 0 && v == 0xAA01);
  CHECK(find_prop(0x0001, &v) >= 0 && v == 5);
  CHECK(find_prop(0x1403, &v) >= 0 && v == 3);
  CHECK(find_prop(0x1404, &v) >= 0 && v == 20);
  CHECK(find_prop(0x0104, &v) < 0);  // the sample rate only after the tune
  for (i = 0; i < C.nw; i++)
    if (wrote(i, tune, 5)) at_tune = i;
  CHECK(at_tune > find_prop(0x0202, &v));  // REFCLK before the tune
  // quiet bus while tuning: nothing asked until GPO2 says so (or 250 ms)
  i = C.nw;
  CHECK(!si_poll(1130, &ev));
  EQ(C.nw, i);
  C.stc = true;
  C.intr = true;
  CHECK(si_poll(1140, &ev));
  C.intr = false;
  EQ(ev.what, SI_EV_TUNED);
  EQ(ev.khz, 101100);
  CHECK(ev.valid);
  EQ(ev.rssi, 49);
  CHECK(C.w[i][0] == 0x14);                        // GET_INT_STATUS: STC
  CHECK(C.w[i + 1][0] == 0x22 && C.w[i + 1][1] == 0x01);  // then FM_TUNE_STATUS with INTACK
  CHECK(find_prop(0x0104, &v) > at_tune && v == 48000);
  EQ(si_state(), SI_READY);
}

static void test_ready(void) {
  si_event ev;
  uint16_t v;
  static const uint8_t seek_up[2] = {0x21, 0x0C}, seek_dn[2] = {0x21, 0x04};
  // unmute when the rail is granted
  clear();
  si_mute(false);
  si_poll(1150, &ev);
  CHECK(find_prop(0x4001, &v) >= 0 && v == 0);
  // RDS: a group out of the FIFO
  clear();
  C.rds_left = 1;
  C.intr = true;
  CHECK(si_poll(1160, &ev));
  C.intr = false;
  EQ(ev.what, SI_EV_RDS);
  EQ(ev.blocks[0], 0x1234);
  EQ(ev.blocks[1], 0x0001);
  EQ(ev.blocks[3], ('C' << 8) | 'L');
  CHECK(C.w[0][0] == 0x24 && C.w[0][1] == 0x01);
  // RSQ once a second: pilot = stereo
  clear();
  CHECK(si_poll(2200, &ev));
  EQ(ev.what, SI_EV_RSQ);
  CHECK(ev.stereo);
  EQ(ev.rssi, 47);
  EQ(ev.snr, 25);
  // seek: up with wrap, down with wrap
  clear();
  si_seek(true, 3000);
  CHECK(wrote(0, seek_up, 2));
  EQ(si_state(), SI_SEEKING);
  C.stc = true;
  C.intr = true;
  CHECK(si_poll(3300, &ev));
  C.intr = false;
  EQ(ev.what, SI_EV_TUNED);
  EQ(ev.khz, 98300);
  clear();
  si_seek(false, 4000);
  CHECK(wrote(0, seek_dn, 2));
  C.stc = true;
  CHECK(si_poll(4300, &ev));  // no interrupt: the 250 ms fallback asks
  EQ(ev.khz, 98300);
  // thresholds changed from the menu
  clear();
  si_thresholds(30, 8);
  si_poll(4400, &ev);
  CHECK(find_prop(0x1404, &v) >= 0 && v == 30);
  CHECK(find_prop(0x1403, &v) >= 0 && v == 8);
  // stop: sample rate 0 while the clocks run, then POWER_DOWN, reset held
  clear();
  si_stop(true);
  CHECK(find_prop(0x0104, &v) == 0 && v == 0);
  CHECK(C.w[1][0] == 0x11);
  CHECK(C.hold);
  EQ(si_state(), SI_OFF);
}

static void test_am_and_failure(void) {
  si_event ev;
  uint16_t v;
  static const uint8_t power_up[3] = {0x01, 0x41, 0xB5}, tune[6] = {0x40, 0x00, 0x04, 0x2E, 0x00, 0x00};
  static const uint8_t seek[6] = {0x41, 0x0C, 0, 0, 0, 0};
  int i, tuned = 0;
  clear();
  si_start(1, 1, 1071, 20, 3, false, 10000);  // AM, Europe
  CHECK(wrote(0, power_up, 3));
  si_poll(10120, &ev);
  CHECK(find_prop(0x3400, &v) >= 0 && v == 522);
  CHECK(find_prop(0x3402, &v) >= 0 && v == 9);
  CHECK(find_prop(0x1100, &v) < 0);  // no FM properties
  for (i = 0; i < C.nw; i++) tuned |= C.wn[i] == 6 && C.w[i][0] == 0x40 && C.w[i][2] == 0x04 && C.w[i][3] == 0x2F;
  CHECK(tuned);  // 1071
  C.stc = true;
  CHECK(si_poll(10400, &ev));
  EQ(ev.khz, 1071);
  si_tune(1070, 10500);
  CHECK(wrote(C.nw - 1, tune, 6));
  C.stc = true;
  CHECK(si_poll(10800, &ev));
  clear();
  si_seek(true, 11000);
  CHECK(wrote(0, seek, 6));
  C.stc = true;
  CHECK(si_poll(11300, &ev));
  EQ(ev.khz, 680);
  // the chip stops answering
  C.dead = true;
  CHECK(si_poll(12400, &ev));  // the RSQ goes unanswered
  EQ(ev.what, SI_EV_FAILED);
  EQ(si_state(), SI_FAILED);
  C.dead = false;
  si_stop(false);  // no clocks: no sample-rate write, no POWER_DOWN
  // a chip that never answers POWER_UP
  clear();
  C.dead = true;
  si_start(0, 0, 101100, 20, 3, true, 20000);
  EQ(si_state(), SI_FAILED);
  C.dead = false;
}

// ---- RDS

static void group(rds_state *r, uint16_t b, uint16_t c, uint16_t d, uint8_t ble) {
  const uint16_t blk[4] = {0x1234, b, c, d};
  rds_group(r, blk, ble);
}
static uint16_t two(const char *s) { return (uint16_t)((uint8_t)s[0] << 8 | (uint8_t)s[1]); }

static void test_rds(void) {
  rds_state r;
  rds_reset(&r);
  // PS: four 0A groups, published when all are in
  group(&r, 0x0000, 0, two("CL"), 0);
  group(&r, 0x0001, 0, two("AS"), 0);
  group(&r, 0x0002, 0, two("SI"), 0);
  CHECK(!r.ps[0]);
  group(&r, 0x0003, 0, two("C "), 0);
  CHECK(!strcmp(r.ps, "CLASSIC"));
  CHECK(rds_take_changed(&r));
  CHECK(!rds_take_changed(&r));
  // a block D with an uncorrectable error is ignored
  group(&r, 0x0000, 0, two("XX"), 0x03);
  group(&r, 0x0001, 0, two("AS"), 0);
  group(&r, 0x0002, 0, two("SI"), 0);
  group(&r, 0x0003, 0, two("C "), 0);
  CHECK(!r.ps[0] || !strcmp(r.ps, "CLASSIC"));
  // radiotext 2A: "Hello World" then the end mark
  group(&r, 0x2000, two("He"), two("ll"), 0);
  group(&r, 0x2001, two("o "), two("Wo"), 0);
  CHECK(!r.rt[0]);
  group(&r, 0x2002, two("rl"), (uint16_t)('d' << 8 | 0x0D), 0);
  CHECK(!strcmp(r.rt, "Hello World"));
  // the A/B flag flips: a new text, the old one stays until the new one is whole
  group(&r, 0x2010, two("Ne"), two("xt"), 0);
  CHECK(!strcmp(r.rt, "Hello World"));
  group(&r, 0x2011, (uint16_t)(0x0D << 8 | ' '), two("  "), 0);
  CHECK(!strcmp(r.rt, "Next"));
  // 2B: 2 characters a group
  group(&r, 0x2800, 0, two("Hi"), 0);
  group(&r, 0x2801, 0, (uint16_t)('!' << 8 | 0x0D), 0);
  CHECK(!strcmp(r.rt, "Hi!"));
  // 64 characters with no end mark
  {
    uint8_t s;
    rds_reset(&r);
    for (s = 0; s < 16; s++) group(&r, (uint16_t)(0x2000 | s), two("ab"), two("cd"), 0);
    EQ(strlen(r.rt), 64);
  }
  rds_reset(&r);
  CHECK(!r.ps[0] && !r.rt[0]);
}

// The weather band: POWER_UP in WB (FUNC 3), no seek properties, WB_TUNE_FREQ in 2.5 kHz steps, WB status and RSQ.
static void test_wb(void) {
  si_event ev;
  uint16_t v;
  int i;
  static const uint8_t power_up[3] = {0x01, 0x43, 0xB5}, tune[4] = {0x50, 0x00, 0xFD, 0xC0};  // 64960 = 162.400
  si_stop(false);
  clear();
  si_start(SI_WB, 0, 162400, 20, 3, false, 30000);
  CHECK(wrote(0, power_up, 3));
  CHECK(!si_poll(30120, &ev));
  EQ(si_state(), SI_TUNING);
  CHECK(find_prop(0x0202, &v) >= 0 && v == 0x1060);  // the reference from DCLK as in FM / AM
  CHECK(find_prop(0x0001, &v) >= 0 && v == 1);       // STC only
  CHECK(find_prop(0x1403, &v) < 0 && find_prop(0x3403, &v) < 0);
  for (i = 0; i < C.nw && !wrote(i, tune, 4); i++) {
  }
  CHECK(i < C.nw);
  i = C.nw;
  C.stc = true;
  C.intr = true;
  CHECK(si_poll(30140, &ev));
  C.intr = false;
  EQ(ev.what, SI_EV_TUNED);
  EQ(ev.khz, 162400);
  EQ(ev.rssi, 49);
  CHECK(C.w[i + 1][0] == 0x52 && C.w[i + 1][1] == 0x01);  // WB_TUNE_STATUS with INTACK
  EQ(si_state(), SI_READY);
  si_seek(true, 30200);  // no seek in WB
  EQ(si_state(), SI_READY);
  clear();
  CHECK(si_poll(31200, &ev));
  EQ(ev.what, SI_EV_RSQ);
  EQ(ev.rssi, 31);
  EQ(ev.snr, 9);
  CHECK(!ev.stereo);
  CHECK(C.w[0][0] == 0x53);
  si_tune(162550, 31300);  // WX1: 65020
  CHECK(C.last[0] == 0x50 && C.last[2] == 0xFD && C.last[3] == 0xFC);
}

int main(void) {
  test_start_fm();
  test_ready();
  test_am_and_failure();
  test_rds();
  test_wb();
  printf("%s: %d checks of the Si4737 driver and RDS, %d failed\n", g_fail ? "FAILED" : "ok", g_checks, g_fail);
  return g_fail ? 1 : 0;
}
