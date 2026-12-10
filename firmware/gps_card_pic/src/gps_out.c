#include "gps_out.h"

#include <string.h>

#include "nmea.h"

static bool recent(uint32_t at, uint32_t now, uint32_t ms) { return at && now - at < ms; }
static uint32_t nz(uint32_t t) { return t ? t : 1; }  // 0 means "never" in the timestamps

// ---- frames

static void start(elc_frame *f, uint16_t id) {
  memset(f, 0, sizeof(*f));
  f->id = id;
  f->len = 8;
}

static uint16_t sat16(uint32_t v) { return v > 0xFFFFu ? 0xFFFFu : (uint16_t)v; }

void gps_pack_position(const gps_fix *f, bool valid, elc_frame *o) {
  start(o, GPS_ID_POSITION);
  elc_put32(o->data, (uint32_t)(valid ? f->lat_e7 : 0));
  elc_put32(o->data + 4, (uint32_t)(valid ? f->lon_e7 : 0));
}

void gps_pack_motion(const gps_fix *f, bool valid, elc_frame *o) {
  int32_t m;
  start(o, GPS_ID_MOTION);
  if (valid) {
    elc_put16(o->data, sat16((f->speed_mm_s + 5u) / 10u));  // cm/s
    elc_put16(o->data + 2, f->heading_valid ? (uint16_t)((f->heading_e5 / 1000u) % 36000u) : 0);  // 0.01 deg
    m = f->alt_mm >= 0 ? (f->alt_mm + 500) / 1000 : -((-f->alt_mm + 500) / 1000);  // m
    if (m > 32767) m = 32767;
    if (m < -32768L) m = -32768L;
    elc_put16(o->data + 4, (uint16_t)(int16_t)m);
    o->data[6] = f->fix_type >= 3 ? 3 : 2;
  }
  o->data[7] = f->sats_used;
}

void gps_pack_quality(const gps_fix *f, bool valid, bool time_ok, elc_frame *o) {
  uint8_t pdop = 255, fl = 0;
  uint16_t x10;
  start(o, GPS_ID_QUALITY);
  elc_put16(o->data, 0xFFFF);  // hAcc, vAcc, sAcc: not known from NMEA
  elc_put16(o->data + 2, 0xFFFF);
  elc_put16(o->data + 4, 0xFFFF);
  if (valid && f->pdop_x100 != 0xFFFF) {
    x10 = (uint16_t)((f->pdop_x100 + 5u) / 10u);
    pdop = x10 > 254 ? 255 : (uint8_t)x10;
  }
  o->data[6] = pdop;
  if (valid) fl |= GPS_Q_FIX_VALID;
  if (time_ok && f->time_valid) fl |= GPS_Q_TIME_VALID;
  if (time_ok && f->date_valid) fl |= GPS_Q_DATE_VALID;
  o->data[7] = fl;
}

void gps_pack_time(const gps_fix *f, bool time_ok, uint8_t seq, elc_frame *o) {
  start(o, GPS_ID_TIME);
  if (time_ok && gps_has_time(f)) {
    elc_put32(o->data, f->unix_s);
    elc_put16(o->data + 4, f->ms > 999 ? 999 : f->ms);
    o->data[6] = GPS_T_VALID;  // leap seconds known: never from NMEA
  }
  o->data[7] = seq;
}

void gps_pack_status(const gps_sky *sky, uint16_t since_fix_s, uint8_t puck, uint16_t fw, uint8_t slot,
                     elc_frame *o) {
  start(o, GPS_ID_STATUS);
  o->data[0] = sky->seen;
  o->data[1] = sky->used_mask;
  elc_put16(o->data + 2, since_fix_s);
  o->data[4] = puck;
  elc_put16(o->data + 5, fw);
  o->data[7] = slot;
}

// ---- the puck

static const uint32_t k_bauds[3] = {9600, 38400, 115200};
static struct {
  void (*set_baud)(uint32_t);
  nmea_parser nmea;
  uint8_t probe;     // index into k_bauds
  bool running;      // the rate is found
  uint8_t good;      // sentences heard at this rate while probing
  uint32_t at;       // when this rate was tried
  uint32_t heard_at;
} pk;

static void probe_at(uint8_t i, uint32_t now) {
  pk.probe = (uint8_t)(i % 3);
  pk.running = false;
  pk.good = 0;
  pk.at = now;
  pk.nmea.in = false;
  if (pk.set_baud) pk.set_baud(k_bauds[pk.probe]);
}

void puck_init(void (*set_baud)(uint32_t), uint32_t now) {
  memset(&pk, 0, sizeof(pk));
  pk.set_baud = set_baud;
  nmea_epoch_init();
  probe_at(0, now);
}

void puck_rx(uint8_t b, uint32_t now) {
  gps_fix f;
  if (!nmea_feed(&pk.nmea, b)) return;
  pk.heard_at = nz(now);
  if (!pk.running && pk.good < 255) pk.good++;
  if (nmea_epoch_apply(pk.nmea.buf, now, &f)) gps_out_fix(&f, now);
}

void puck_poll(uint32_t now) {
  if (!pk.running) {
    if (pk.good >= 2) pk.running = true;
    else if (now - pk.at >= PUCK_PROBE_MS) probe_at((uint8_t)(pk.probe + 1), now);
  } else if (!recent(pk.heard_at, now, PUCK_SILENT_MS)) {
    probe_at(0, now);  // unplugged: search again
  }
}

bool puck_heard(uint32_t now) { return recent(pk.heard_at, now, PUCK_SILENT_MS); }
uint32_t puck_baud(void) { return k_bauds[pk.probe]; }

// ---- the output

#define SECOND_MS 1000u
#define SECOND_LATE_MS 1500u  // while the puck's own seconds come in, the timer waits this long for one
#define TIME_SOURCE_MS 3000u

static struct {
  uint16_t fw;
  elc_tx_fn tx;
  uint8_t slot;
  gps_fix fix;
  uint32_t fix_at, good_at;
  bool ever;
  uint32_t last_sec, time_src_at;
  uint32_t pos_at, hz_at;
  uint8_t seq;
  uint8_t desc;  // next SENSOR DEFINE to send; GPS_SENSORS = none pending
} o;

void gps_out_init(uint16_t fw, elc_tx_fn tx, uint32_t now) {
  (void)now;
  memset(&o, 0, sizeof(o));
  o.fw = fw;
  o.tx = tx;
  o.desc = GPS_SENSORS;
}

void gps_out_set_slot(uint8_t slot) { o.slot = slot; }
const gps_fix *gps_out_last(void) { return &o.fix; }

bool gps_out_fix_valid(uint32_t now) { return gps_has_fix(&o.fix) && recent(o.fix_at, now, GPS_FRESH_MS); }
static bool time_valid(uint32_t now) { return o.fix.time_valid && recent(o.fix_at, now, GPS_FRESH_MS); }
uint8_t gps_out_fix_type(uint32_t now) { return gps_out_fix_valid(now) ? (o.fix.fix_type >= 3 ? 3 : 2) : 0; }

static uint16_t since_fix_s(uint32_t now) {
  uint32_t s;
  if (gps_out_fix_valid(now)) return 0;
  if (!o.ever) return 0xFFFF;
  s = (now - o.good_at) / 1000u;
  return s > 0xFFFE ? 0xFFFE : (uint16_t)s;
}

static int32_t speed_kmh_x10(uint32_t mm_s) {
  if (mm_s > 10000000UL) mm_s = 10000000UL;
  return (int32_t)((mm_s * 36u + 500u) / 1000u);
}

static void sensor(uint8_t n, int32_t v, uint8_t status) {
  elc_writer w;
  elc_w_init(&w);
  elc_sensor_encode_value(n, v, status, &w);
  elc_net_send(ELC_CH_SENSOR, &w);
}

static void send_pos_motion(uint32_t now) {
  const bool valid = gps_out_fix_valid(now);
  gps_fix f = o.fix;
  elc_frame fr;
  if (!recent(o.fix_at, now, GPS_FRESH_MS)) f.sats_used = 0;  // the puck went quiet
  gps_pack_position(&f, valid, &fr);
  o.tx(&fr);
  gps_pack_motion(&f, valid, &fr);
  o.tx(&fr);
  sensor(GPS_S_SPEED, valid ? speed_kmh_x10(f.speed_mm_s) : 0, valid ? ELC_SENSOR_OK : ELC_SENSOR_NOT_READY);
  o.pos_at = nz(now);
}

static void send_second(uint32_t now) {
  const bool valid = gps_out_fix_valid(now), time_ok = time_valid(now);
  const bool fresh = recent(o.fix_at, now, GPS_FRESH_MS);
  const bool alt_ok = valid && o.fix.fix_type >= 3;
  const uint8_t st = valid ? ELC_SENSOR_OK : ELC_SENSOR_NOT_READY;
  gps_sky sky = nmea_sky(now);
  elc_frame fr;
  int32_t alt;
  gps_pack_time(&o.fix, time_ok, o.seq++, &fr);
  o.tx(&fr);
  gps_pack_quality(&o.fix, valid, time_ok, &fr);
  o.tx(&fr);
  gps_pack_status(&sky, since_fix_s(now), puck_heard(now) ? 2 : 0, o.fw, o.slot, &fr);
  o.tx(&fr);
  sensor(GPS_S_HEADING, valid && o.fix.heading_valid ? (int32_t)((o.fix.heading_e5 / 100000UL) % 360u) : 0, st);
  alt = o.fix.alt_mm >= 0 ? (o.fix.alt_mm + 500) / 1000 : -((-o.fix.alt_mm + 500) / 1000);
  sensor(GPS_S_ALTITUDE, alt_ok ? alt : 0, alt_ok ? ELC_SENSOR_OK : ELC_SENSOR_NOT_READY);
  sensor(GPS_S_SATS, fresh ? o.fix.sats_used : 0, ELC_SENSOR_OK);
  o.hz_at = nz(now);
}

void gps_out_fix(const gps_fix *f, uint32_t now) {
  o.fix = *f;
  o.fix_at = nz(now);
  if (gps_has_fix(f)) {
    o.good_at = nz(now);
    o.ever = true;
    if (o.slot) send_pos_motion(now);
  }
  if (gps_has_time(f) && f->unix_s != o.last_sec) {
    o.last_sec = f->unix_s;
    o.time_src_at = nz(now);
    if (o.slot) send_second(now);
  }
}

void gps_out_describe(uint8_t what) {
  if (what & ELC_NET_Q_SENSORS) o.desc = 0;
}

static bool describe_next(void) {
  static const elc_sensor_define defs[GPS_SENSORS] = {
      {GPS_S_SPEED, ELC_Q_SPEED, -1, ELC_SENSOR_F_LOG | ELC_SENSOR_F_GAUGE, 200, 0, 2000, "GPS speed"},
      {GPS_S_HEADING, ELC_Q_ANGLE, 0, ELC_SENSOR_F_LOG, 1000, 0, 359, "GPS heading"},
      {GPS_S_ALTITUDE, ELC_Q_DISTANCE, 0, ELC_SENSOR_F_LOG, 1000, -100, 3000, "GPS altitude"},
      {GPS_S_SATS, ELC_Q_COUNT, 0, ELC_SENSOR_F_LOG, 1000, 0, 24, "GPS satellites"},
  };
  elc_writer w;
  elc_w_init(&w);
  elc_sensor_encode_define(&defs[o.desc], &w);
  if (!elc_net_send(ELC_CH_SENSOR, &w)) return false;  // the queue is full: again next pass
  o.desc++;
  return true;
}

void gps_out_poll(uint32_t now) {
  uint32_t gap;
  if (!o.slot) return;
  // the frames' own timers: once a second whatever the puck does
  if (!o.pos_at || now - o.pos_at >= SECOND_MS) send_pos_motion(now);
  gap = recent(o.time_src_at, now, TIME_SOURCE_MS) ? SECOND_LATE_MS : SECOND_MS;
  if (!o.hz_at || now - o.hz_at >= gap) send_second(now);
  if (o.desc < GPS_SENSORS) describe_next();  // one a pass
}

bool gps_led(bool heard, bool fix3d, bool identify, uint32_t now) {
  if (identify) return (now / 62u) & 1u;
  if (!heard) return false;
  if (fix3d) return true;
  return (now / 250u) & 1u;
}
