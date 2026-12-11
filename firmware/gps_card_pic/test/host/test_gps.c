// Host tests for the PIC GPS card's logic: NMEA (parser, fields, epochs), Unix time, the frames 0x222-0x226, the
// puck's baud search, what is sent when (frames, SENSOR values and DEFINEs, ANNOUNCE, queries), and the LED. The NMEA
// cases and expected values are the STM32 card's (gps_card_stm32/test/host/test_gps.cpp).
#include <stdio.h>
#include <string.h>

#include "elc_can.h"
#include "gps_out.h"
#include "nmea.h"

static int g_fail = 0, g_checks = 0;
#define CHECK(c)                                                  \
  do {                                                            \
    g_checks++;                                                   \
    if (!(c)) {                                                   \
      printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #c);         \
      g_fail++;                                                   \
    }                                                             \
  } while (0)
#define EQ(a, b)                                                                            \
  do {                                                                                      \
    long long _a = (long long)(a), _b = (long long)(b);                                     \
    g_checks++;                                                                             \
    if (_a != _b) {                                                                         \
      printf("FAIL %s:%d  %s = %lld, want %lld\n", __FILE__, __LINE__, #a, _a, _b);         \
      g_fail++;                                                                             \
    }                                                                                       \
  } while (0)

static uint16_t rd16(const uint8_t *p) { return (uint16_t)(p[0] | (p[1] << 8)); }
static uint32_t rd32(const uint8_t *p) {
  return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

/** "GPRMC,..." -> "$GPRMC,...*hh\r\n" */
static const char *nmea(const char *body) {
  static char b[200];
  uint8_t x = 0;
  const char *p;
  for (p = body; *p; p++) x ^= (uint8_t)*p;
  snprintf(b, sizeof(b), "$%s*%02X\r\n", body, x);
  return b;
}

static int feed_str(nmea_parser *p, const char *s) {
  int n = 0;
  for (; *s; s++) n += nmea_feed(p, (uint8_t)*s);
  return n;
}

// ---- NMEA

static void test_nmea_parser(void) {
  nmea_parser p;
  int32_t v;
  char buf[200];
  nmea_parser_init(&p);
  EQ(feed_str(&p, "$GPRMC,123519,A,4807.038,N,01131.000,E,022.4,084.4,230394,003.1,W*6A\r\n"), 1);
  CHECK(!strcmp(p.buf, "GPRMC,123519,A,4807.038,N,01131.000,E,022.4,084.4,230394,003.1,W"));
  EQ(feed_str(&p, "$GPRMC,123519,A,4807.038,N,01131.000,E,022.4,084.4,230394,003.1,W*6B\r\n"), 0);  // checksum
  EQ(feed_str(&p, "$GPRMC,123519,A,4807.038,N\r\n"), 0);                                          // no checksum
  EQ(feed_str(&p, "$GPGG\xB5\x62" "A,1*00\r\n"), 0);                                              // binary
  EQ(p.bad, 3);
  EQ(feed_str(&p, nmea("GNGSA,A,3,01,02,,,,,,,,,,,1.5,0.9,1.2,1")), 1);
  snprintf(buf, sizeof(buf), "garbage%s$GPx", nmea("GPGSV,1,1,00"));
  EQ(feed_str(&p, buf), 1);  // a $ after garbage restarts
  CHECK(nmea_coord_e7("4807.038", 'N', &v));
  EQ(v, 481173000);
  CHECK(nmea_coord_e7("01131.000", 'W', &v));
  EQ(v, -115166667);
  CHECK(nmea_coord_e7("3027.07407", 'N', &v));
  EQ(v, 304512345);
  CHECK(nmea_coord_e7("17959.99999", 'E', &v));
  EQ(v, 1799999998);
  CHECK(!nmea_coord_e7("", 'N', &v));
  CHECK(!nmea_coord_e7("4807.038", 'X', &v));
  CHECK(!nmea_coord_e7("4860.000", 'N', &v));  // 60 minutes
  EQ(nmea_time_ms("123519"), ((12 * 60 + 35) * 60 + 19) * 1000);
  EQ(nmea_time_ms("235959.999"), 86399999);
  EQ(nmea_time_ms("123519.25"), ((12 * 60 + 35) * 60 + 19) * 1000 + 250);
  EQ(nmea_time_ms("123519.2"), ((12 * 60 + 35) * 60 + 19) * 1000 + 200);
  EQ(nmea_time_ms("246000"), -1);
  EQ(nmea_time_ms(""), -1);
}

static bool apply(const char *body, uint32_t now, gps_fix *f) {
  nmea_parser p;
  const char *s = nmea(body);
  nmea_parser_init(&p);
  for (; *s; s++)
    if (nmea_feed(&p, (uint8_t)*s)) return nmea_epoch_apply(p.buf, now, f);
  return false;
}

static void test_nmea_epochs(void) {
  gps_fix f;
  gps_sky s;
  uint32_t t = 1000, u = 50000;
  nmea_epoch_init();
  // a u-blox M8's 1 Hz burst: RMC, VTG, GGA, GSA x2, GSV
  CHECK(!apply("GNRMC,183015.00,A,3027.07407,N,09746.59259,W,54.000,72.12,131126,,,A", t, &f));
  CHECK(!apply("GNVTG,72.12,T,,M,54.000,N,100.008,K,A", t, &f));
  CHECK(apply("GNGGA,183015.00,3027.07407,N,09746.59259,W,1,09,0.95,165.4,M,-23.1,M,,", t + 20, &f));
  CHECK(gps_has_fix(&f));
  EQ(f.fix_type, 3);
  EQ(f.lat_e7, 304512345);
  EQ(f.lon_e7, -977765432);
  EQ(f.alt_mm, 165400);
  EQ(f.speed_mm_s, 27780);  // 54 kn
  EQ(f.heading_e5, 7212000);
  EQ(f.sats_used, 9);
  EQ(f.pdop_x100, 0xFFFF);  // no GSA yet
  CHECK(gps_has_time(&f));
  EQ(f.unix_s, gps_unix_seconds(2026, 11, 13, 18, 30, 15));
  CHECK(!apply("GNGSA,A,3,05,13,15,18,24,,,,,,,,1.62,0.95,1.31", t + 30, &f));  // GPS by number
  CHECK(!apply("GNGSA,A,3,67,68,77,,,,,,,,,,1.62,0.95,1.31", t + 30, &f));     // GLONASS by number
  CHECK(!apply("GPGSV,3,1,11,05,40,083,46,13,32,286,40,15,57,040,44,18,72,329,45", t + 40, &f));
  CHECK(!apply("GLGSV,2,1,06,67,30,072,30,68,45,140,35,77,22,300,28,78,10,200,", t + 40, &f));
  s = nmea_sky(t + 50);
  EQ(s.seen, 17);
  EQ(s.used_mask, GPS_C_GPS | GPS_C_GLONASS);
  t += 1000;  // the next second: GSA's PDOP and mode now count
  CHECK(!apply("GNRMC,183016.00,A,3027.07500,N,09746.59000,W,54.000,72.12,131126,,,A", t, &f));
  CHECK(apply("GNGGA,183016.00,3027.07500,N,09746.59000,W,1,09,0.95,165.4,M,-23.1,M,,", t + 20, &f));
  EQ(f.pdop_x100, 162);
  EQ(f.fix_type, 3);
  // NMEA 4.10 system IDs: Galileo and BeiDou
  CHECK(!apply("GNGSA,A,3,07,12,,,,,,,,,,,1.30,0.80,1.00,3", t + 30, &f));
  CHECK(!apply("GNGSA,A,3,21,22,,,,,,,,,,,1.30,0.80,1.00,4", t + 30, &f));
  t += 1000;
  CHECK(!apply("GNRMC,183017.00,A,3027.07500,N,09746.59000,W,0.010,,131126,,,A", t, &f));
  CHECK(apply("GNGGA,183017.00,3027.07500,N,09746.59000,W,1,09,0.95,165.4,M,-23.1,M,,", t + 20, &f));
  CHECK(!f.heading_valid);  // no course while stopped
  EQ(nmea_sky(t + 30).used_mask, GPS_C_GALILEO | GPS_C_BEIDOU);
  t += 1000;  // searching: status V, quality 0, empty position
  CHECK(!apply("GNRMC,183018.00,V,,,,,,,131126,,,N", t, &f));
  CHECK(apply("GNGGA,183018.00,,,,,0,03,99.99,,,,,,", t + 20, &f));
  CHECK(!gps_has_fix(&f));
  EQ(f.fix_type, 0);
  EQ(f.sats_used, 3);
  CHECK(gps_has_time(&f));  // the receiver's clock is still worth a time frame
  CHECK(!apply("GPRMC,,V,,,,,,,,,,N", t + 100, &f));  // no time at all yet: nothing
  CHECK(!apply("GPGGA,,,,,,0,00,99.99,,,,,,", t + 100, &f));

  // a puck that sends only RMC: each RMC is an epoch once GGA has been missing for a while
  nmea_epoch_init();
  CHECK(!apply("GPRMC,120000,A,4807.038,N,01131.000,E,022.4,084.4,230324,003.1,W", u, &f));
  CHECK(!apply("GPRMC,120001,A,4807.038,N,01131.000,E,022.4,084.4,230324,003.1,W", u + 1000, &f));
  CHECK(!apply("GPRMC,120002,A,4807.038,N,01131.000,E,022.4,084.4,230324,003.1,W", u + 2000, &f));
  CHECK(apply("GPRMC,120003,A,4807.038,N,01131.000,E,022.4,084.4,230324,003.1,W", u + 3000, &f));
  EQ(f.fix_type, 2);  // no altitude without GGA: 2D
  EQ(f.speed_mm_s, 11524);  // 22.4 kn
  CHECK(apply("GPRMC,120004,A,4807.038,N,01131.000,E,022.4,084.4,230324,003.1,W", u + 4000, &f));
  // a puck that sends only GGA: no date, so no Unix time, but the position
  nmea_epoch_init();
  CHECK(!apply("GPGGA,120000,4807.038,N,01131.000,E,1,08,0.9,545.4,M,46.9,M,,", u, &f));
  CHECK(apply("GPGGA,120003,4807.038,N,01131.000,E,1,08,0.9,545.4,M,46.9,M,,", u + 3000, &f));
  CHECK(gps_has_fix(&f) && f.time_valid && !f.date_valid && !gps_has_time(&f));
  EQ(f.fix_type, 3);
  // 5 Hz: epochs a fifth of a second apart; a repeated GGA makes no second epoch
  nmea_epoch_init();
  CHECK(!apply("GPRMC,120000.20,A,4807.038,N,01131.000,E,022.4,084.4,230324,003.1,W", u, &f));
  CHECK(apply("GPGGA,120000.20,4807.038,N,01131.000,E,1,08,0.9,545.4,M,46.9,M,,", u, &f));
  EQ(f.ms, 200);
  CHECK(!apply("GPRMC,120000.40,A,4807.038,N,01131.000,E,022.4,084.4,230324,003.1,W", u + 200, &f));
  CHECK(apply("GPGGA,120000.40,4807.038,N,01131.000,E,1,08,0.9,545.4,M,46.9,M,,", u + 200, &f));
  EQ(f.ms, 400);
  CHECK(!apply("GPGGA,120000.40,4807.038,N,01131.000,E,1,08,0.9,545.4,M,46.9,M,,", u + 210, &f));
}

static void test_unix_time(void) {
  EQ(gps_unix_seconds(2000, 1, 1, 0, 0, 0), 946684800);
  EQ(gps_unix_seconds(2024, 2, 29, 12, 0, 0), 1709208000);
  EQ(gps_unix_seconds(2026, 11, 13, 18, 30, 15), 1794594615);
  EQ(gps_unix_seconds(2038, 1, 19, 3, 14, 8), 2147483648u);
  EQ(gps_unix_seconds(1999, 12, 31, 23, 59, 59), 0);
  EQ(gps_unix_seconds(2026, 13, 1, 0, 0, 0), 0);
}

// ---- frames

static gps_fix sample_fix(void) {
  gps_fix f;
  memset(&f, 0, sizeof(f));
  f.fix_type = 3;
  f.fix_ok = true;
  f.lat_e7 = 304512345;
  f.lon_e7 = -977654321;
  f.alt_mm = 165400;
  f.speed_mm_s = 27778;
  f.heading_e5 = 7212345;
  f.heading_valid = true;
  f.sats_used = 11;
  f.pdop_x100 = 132;
  f.time_valid = f.date_valid = true;
  f.hour = 18;
  f.minute = 30;
  f.second = 15;
  f.unix_s = gps_unix_seconds(2026, 11, 13, 18, 30, 15);
  return f;
}

static void test_frames(void) {
  gps_fix f = sample_fix();
  gps_sky s;
  elc_frame fr;
  gps_pack_position(&f, true, &fr);
  EQ(fr.id, 0x222);
  EQ(fr.len, 8);
  EQ((int32_t)rd32(fr.data), 304512345);
  EQ((int32_t)rd32(fr.data + 4), -977654321);
  gps_pack_position(&f, false, &fr);
  EQ(rd32(fr.data), 0);
  gps_pack_motion(&f, true, &fr);
  EQ(fr.id, 0x223);
  EQ(rd16(fr.data), 2778);      // cm/s
  EQ(rd16(fr.data + 2), 7212);  // 0.01 deg
  EQ((int16_t)rd16(fr.data + 4), 165);
  EQ(fr.data[6], 3);
  EQ(fr.data[7], 11);
  f.alt_mm = -12600;  // below sea level, and a speed that saturates
  f.speed_mm_s = 700000;
  gps_pack_motion(&f, true, &fr);
  EQ((int16_t)rd16(fr.data + 4), -13);
  EQ(rd16(fr.data), 65535);
  gps_pack_motion(&f, false, &fr);
  EQ(rd16(fr.data), 0);
  EQ(fr.data[6], 0);
  EQ(fr.data[7], 11);
  gps_pack_quality(&f, true, true, &fr);
  EQ(fr.id, 0x224);
  EQ(rd16(fr.data), 0xFFFF);  // no accuracies from NMEA
  EQ(rd16(fr.data + 4), 0xFFFF);
  EQ(fr.data[6], 13);
  EQ(fr.data[7], GPS_Q_FIX_VALID | GPS_Q_TIME_VALID | GPS_Q_DATE_VALID);
  f.pdop_x100 = 9999;
  gps_pack_quality(&f, true, true, &fr);
  EQ(fr.data[6], 255);
  gps_pack_quality(&f, false, false, &fr);
  EQ(fr.data[6], 255);
  EQ(fr.data[7], 0);
  gps_pack_time(&f, true, 7, &fr);
  EQ(fr.id, 0x225);
  EQ(rd32(fr.data), 1794594615);
  EQ(rd16(fr.data + 4), 0);
  EQ(fr.data[6], GPS_T_VALID);
  EQ(fr.data[7], 7);
  gps_pack_time(&f, false, 8, &fr);
  EQ(rd32(fr.data), 0);
  EQ(fr.data[6], 0);
  EQ(fr.data[7], 8);
  s.seen = 23;
  s.used_mask = GPS_C_GPS | GPS_C_GALILEO;
  gps_pack_status(&s, 0xFFFF, 2, 0x0102, 3, &fr);
  EQ(fr.id, 0x226);
  EQ(fr.data[0], 23);
  EQ(fr.data[1], 3);
  EQ(rd16(fr.data + 2), 0xFFFF);
  EQ(fr.data[4], 2);
  EQ(rd16(fr.data + 5), 0x0102);
  EQ(fr.data[7], 3);
}

// ---- the card on a fake bus

static elc_frame g_tx[512];
static int g_ntx = 0;
static uint8_t g_free = 255;
static uint32_t g_baud = 0;
static int g_bauds_set = 0;
static uint8_t g_net_op = 0, g_net_arg = 0;

static bool tx(const elc_frame *f) {
  if (g_ntx < 512) g_tx[g_ntx++] = *f;
  return true;
}
static uint8_t tx_free(void) { return g_free; }
static void set_baud(uint32_t b) {
  g_baud = b;
  g_bauds_set++;
}
static void net_cmd(uint8_t op, uint8_t arg) {
  g_net_op = op;
  g_net_arg = arg;
}
static int count(uint16_t id) {
  int i, n = 0;
  for (i = 0; i < g_ntx; i++) n += g_tx[i].id == id;
  return n;
}
/** Frames of multi-frame transfers on an ID (SENSOR DEFINEs; the VALUEs are single frames). */
static int count_multi(uint16_t id) {
  int i, n = 0;
  for (i = 0; i < g_ntx; i++) n += g_tx[i].id == id && (g_tx[i].data[g_tx[i].len - 1] & 0xC0) != 0xC0;
  return n;
}
static const elc_frame *last(uint16_t id) {
  int i;
  for (i = g_ntx - 1; i >= 0; i--)
    if (g_tx[i].id == id) return &g_tx[i];
  return NULL;
}
/** SENSOR VALUE single frames for sensor n from node 0x16 (slot 3). */
static int sensor_values(uint8_t n) {
  int i, c = 0;
  for (i = 0; i < g_ntx; i++)
    c += g_tx[i].id == ELC_CH_SENSOR + 0x16 && g_tx[i].len == 8 && g_tx[i].data[0] == ELC_SENSOR_VALUE &&
         g_tx[i].data[1] == n;
  return c;
}

static void puck_say(const char *body, uint32_t now) {
  const char *s = nmea(body);
  for (; *s; s++) puck_rx((uint8_t)*s, now);
}

static void join(uint8_t slot, uint32_t now) {
  elc_net_cfg c;
  memset(&c, 0, sizeof(c));
  c.type = ELC_TYPE_SENSOR;
  c.product = ELC_PRODUCT_GPS;
  c.fw = 1;
  c.uid = 0x12345678;
  c.produces = ELC_CH_BIT(ELC_CH_SENSOR);
  c.slot = slot;
  c.name = "GPS card";
  c.tx = tx;
  c.tx_free = tx_free;
  c.describe = gps_out_describe;
  c.net_cmd = net_cmd;
  elc_net_begin(elc_node_for_slot(slot), &c);
  gps_out_set_slot(slot);
  (void)now;
}

static void test_card(void) {
  uint32_t t = 0;
  int i;
  char rmc[120], gga[120];
  elc_frame q;
  const elc_frame *fr;
  g_ntx = 0;
  gps_out_init(1, tx, 0);
  puck_init(set_baud, 0);
  EQ(g_baud, 9600);
  // no puck: the baud search goes round, nothing is sent while off the bus
  for (t = 0; t < 7000; t += 10) {
    puck_poll(t);
    gps_out_poll(t);
  }
  EQ(g_ntx, 0);
  CHECK(g_bauds_set >= 4);
  EQ(g_baud, 9600);  // 9600 at 0, 38400 at 2.2 s, 115200 at 4.4 s, 9600 again at 6.6 s
  // restart cleanly and find a 9600 puck straight away
  puck_init(set_baud, 10000);
  EQ(g_baud, 9600);
  // on the bus as slot 3 (node 0x16): ANNOUNCE and the DEFINEs, then the 1 Hz frames with no fix
  join(3, 10000);
  for (t = 10000; t < 12500; t += 10) {
    elc_net_poll(t);
    puck_poll(t);
    gps_out_poll(t);
  }
  EQ(elc_net_node(), 0x16);
  fr = last(ELC_CH_NET + 0x16);
  CHECK(fr != NULL);
  EQ(count(ELC_CH_NET + 0x16), 5);  // ANNOUNCE: 29 bytes -> 5 frames
  CHECK((g_tx[0].data[g_tx[0].len - 1] & 0x80) != 0);  // starts a transfer
  EQ(count_multi(ELC_CH_SENSOR + 0x16), 27);           // the 4 DEFINEs: 6 + 7 + 7 + 7 frames
  EQ(count(0x222), 3);                                   // at 10.0, 11.0, 12.0 s
  EQ(count(0x225), 3);
  fr = last(0x223);
  EQ(fr->data[6], 0);  // no fix
  fr = last(0x226);
  EQ(rd16(fr->data + 2), 0xFFFF);  // never had a fix
  EQ(fr->data[4], 0);              // no puck heard
  EQ(fr->data[7], 3);              // slot
  EQ(sensor_values(GPS_S_SPEED), 3);
  CHECK(g_baud == 38400 || g_baud == 9600);
  // the puck at 9600: restart the search there and talk
  puck_init(set_baud, 20000);
  g_ntx = 0;
  for (i = 0; i < 5; i++) {
    t = 20000 + (uint32_t)i * 1000;
    snprintf(rmc, sizeof(rmc), "GNRMC,18301%d.00,A,3027.07407,N,09746.59259,W,54.000,72.12,131126,,,A", 5 + i);
    snprintf(gga, sizeof(gga), "GNGGA,18301%d.00,3027.07407,N,09746.59259,W,1,09,0.95,165.4,M,-23.1,M,,", 5 + i);
    puck_say(rmc, t);
    puck_say(gga, t + 20);
    puck_poll(t + 20);
    gps_out_poll(t + 20);
    elc_net_poll(t + 20);
    puck_poll(t + 500);
    gps_out_poll(t + 500);
  }
  EQ(g_baud, 9600);  // found, stays
  CHECK(puck_heard(t + 500));
  EQ(gps_out_fix_type(t + 500), 3);
  EQ(count(0x222), 5);  // one per solution; the 1 s timer is reset by each
  EQ(count(0x225), 5);  // one per new UTC second
  fr = last(0x222);
  EQ((int32_t)rd32(fr->data), 304512345);
  fr = last(0x225);
  EQ(rd32(fr->data), gps_unix_seconds(2026, 11, 13, 18, 30, 19));
  EQ(fr->data[6], GPS_T_VALID);
  fr = last(0x226);
  EQ(fr->data[4], 2);  // NMEA
  EQ(rd16(fr->data + 2), 0);
  fr = last(0x223);
  EQ(rd16(fr->data), 2778);
  EQ(fr->data[6], 3);
  CHECK(gps_led(puck_heard(t + 500), gps_out_fix_type(t + 500) == 3, false, t + 500));
  // unplugged: after 3 s the search starts again, the frames go on at 1 Hz with fix type 0
  g_ntx = 0;
  for (t = 25000; t < 30000; t += 10) {
    puck_poll(t);
    gps_out_poll(t);
  }
  CHECK(!puck_heard(t));
  EQ(gps_out_fix_type(t), 0);
  fr = last(0x223);
  EQ(fr->data[6], 0);
  fr = last(0x226);
  CHECK(rd16(fr->data + 2) >= 4);  // seconds since the fix
  EQ(count(0x222), 5);
  // a QUERY for this node: ANNOUNCE + DEFINEs again, after node x 8 ms; one for another node is ignored
  g_ntx = 0;
  q.id = ELC_CH_NET + 0x01;
  q.len = 4;
  q.data[0] = ELC_NET_QUERY;
  q.data[1] = 0x17;
  q.data[2] = 0x0F;
  q.data[3] = 0xC0 | 3;
  elc_net_feed(&q, 31000);
  elc_net_poll(31000 + 200);
  EQ(count(ELC_CH_NET + 0x16), 0);
  q.data[1] = 0x16;
  elc_net_feed(&q, 31000);
  elc_net_poll(31000 + 100);
  EQ(count(ELC_CH_NET + 0x16), 0);  // not before 0x16 x 8 = 176 ms
  elc_net_poll(31000 + 176);
  EQ(count(ELC_CH_NET + 0x16), 5);
  for (t = 31200; t < 31300; t += 10) gps_out_poll(t);
  EQ(count_multi(ELC_CH_SENSOR + 0x16), 27);
  // a full transmit queue: a DEFINE waits, nothing is half-sent
  g_ntx = 0;
  g_free = 3;
  gps_out_describe(ELC_NET_Q_SENSORS);
  gps_out_poll(31300);
  EQ(count_multi(ELC_CH_SENSOR + 0x16), 0);
  g_free = 255;
  gps_out_poll(31310);
  EQ(count_multi(ELC_CH_SENSOR + 0x16), 6);
  // IDENTIFY and RESTART reach the hook; a frame from this node itself is ignored
  q.data[0] = ELC_NET_IDENTIFY;
  q.data[2] = 10;
  elc_net_feed(&q, 32000);
  EQ(g_net_op, ELC_NET_IDENTIFY);
  EQ(g_net_arg, 10);
  q.data[0] = ELC_NET_RESTART;
  q.data[2] = ELC_NET_RESTART_MAGIC;
  q.id = ELC_CH_NET + 0x16;
  g_net_op = 0;
  elc_net_feed(&q, 32000);
  EQ(g_net_op, 0);
  q.id = ELC_CH_NET + 0x01;
  elc_net_feed(&q, 32000);
  EQ(g_net_op, ELC_NET_RESTART);
}

static void test_baud_search(void) {
  uint32_t t;
  g_bauds_set = 0;
  puck_init(set_baud, 0);
  EQ(g_baud, 9600);
  for (t = 0; t <= 2200; t += 10) puck_poll(t);
  EQ(g_baud, 38400);
  for (; t <= 4400; t += 10) puck_poll(t);
  EQ(g_baud, 115200);
  for (; t <= 6600; t += 10) puck_poll(t);
  EQ(g_baud, 9600);
  // one good sentence is not enough, two are
  for (; t <= 8800; t += 10) puck_poll(t);
  EQ(g_baud, 38400);
  puck_say("GPGSV,1,1,00", t);
  puck_poll(t);
  puck_say("GPGSV,1,1,00", t + 100);
  puck_poll(t + 100);
  for (t += 100; t < 15000; t += 100) {
    puck_say("GPGSV,1,1,00", t);
    puck_poll(t);
  }
  EQ(g_baud, 38400);
  EQ(puck_baud(), 38400);
}

static void test_led(void) {
  CHECK(!gps_led(false, false, false, 0));
  CHECK(gps_led(true, true, false, 0));
  CHECK(!gps_led(true, false, false, 100) && gps_led(true, false, false, 300));
  CHECK(gps_led(false, false, true, 62) && !gps_led(false, false, true, 124));
}

static void test_slots(void) {
  EQ(elc_slot_from_mv(300), 1);
  EQ(elc_slot_from_mv(1336), 3);
  EQ(elc_slot_from_mv(2717), 6);
  EQ(elc_slot_from_mv(3300), 0);
  EQ(elc_node_for_slot(1), 0x14);
  EQ(elc_node_for_slot(6), 0x19);
  EQ(elc_node_for_slot(0), 0);
  EQ(elc_node_for_slot(7), 0);
}

int main(void) {
  test_nmea_parser();
  test_nmea_epochs();
  test_unix_time();
  test_frames();
  test_slots();
  test_led();
  test_baud_search();
  test_card();
  printf("%s: %d checks, %d failed\n", g_fail ? "FAILED" : "ok", g_checks, g_fail);
  return g_fail ? 1 : 0;
}
