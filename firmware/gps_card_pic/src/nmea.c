#include "nmea.h"

#include <string.h>

#define RECENT_MS 2500u  // a sentence type not heard for this long is not waited for
#define SKY_MS 3000u     // GSV / GSA older than this no longer count
#define MAX_FIELDS 20

static bool recent(uint32_t at, uint32_t now, uint32_t ms) { return at && now - at < ms; }
static bool is_digit(char c) { return c >= '0' && c <= '9'; }

static int8_t hexval(char c) {
  if (c >= '0' && c <= '9') return (int8_t)(c - '0');
  if (c >= 'A' && c <= 'F') return (int8_t)(c - 'A' + 10);
  if (c >= 'a' && c <= 'f') return (int8_t)(c - 'a' + 10);
  return -1;
}

/** v * 10 + d, false on overflow past 32 bits. */
static bool mul10(uint32_t *v, uint8_t d) {
  if (*v > 429496729UL || (*v == 429496729UL && d > 5)) return false;
  *v = *v * 10u + d;
  return true;
}

/** Unsigned decimal with an optional fraction, scaled by 10^decimals (the fraction cut or zero-padded). */
static bool parse_fixed(const char *s, uint8_t decimals, uint32_t *out) {
  uint32_t v = 0;
  bool any = false;
  uint8_t d = 0;
  if (!s || !*s) return false;
  while (is_digit(*s)) {
    if (!mul10(&v, (uint8_t)(*s++ - '0'))) return false;
    any = true;
  }
  if (*s == '.') {
    s++;
    while (is_digit(*s)) {
      if (d < decimals) {
        if (!mul10(&v, (uint8_t)(*s - '0'))) return false;
        d++;
      }
      s++;
      any = true;
    }
  }
  if (*s || !any) return false;
  for (; d < decimals; d++) {
    if (!mul10(&v, 0)) return false;
  }
  *out = v;
  return true;
}

static bool parse_signed_fixed(const char *s, uint8_t decimals, int32_t *out) {
  bool neg = false;
  uint32_t v;
  if (s && *s == '-') {
    neg = true;
    s++;
  }
  if (!parse_fixed(s, decimals, &v) || v > 0x7FFFFFFFUL) return false;
  *out = neg ? -(int32_t)v : (int32_t)v;
  return true;
}

static bool parse_uint(const char *s, uint32_t *out) {
  uint32_t v = 0;
  if (!s || !*s) return false;
  while (*s) {
    if (!is_digit(*s)) return false;
    v = v * 10u + (uint32_t)(*s++ - '0');
    if (v > 100000UL) return false;
  }
  *out = v;
  return true;
}

/** The constellation of a satellite number in a GSA: by the NMEA 4.10 system ID where given, else the talker, else
 *  the number range (NMEA 2.3 / 4.0, u-blox extended ranges included). */
static uint8_t sat_bit(const char *talker, uint8_t system_id, uint32_t prn) {
  switch (system_id) {
    case 1: return (prn >= 33 && prn <= 64) ? GPS_C_SBAS : GPS_C_GPS;
    case 2: return GPS_C_GLONASS;
    case 3: return GPS_C_GALILEO;
    case 4: return GPS_C_BEIDOU;
    case 5: return GPS_C_QZSS;
    default: break;
  }
  if (!strncmp(talker, "GL", 2)) return GPS_C_GLONASS;
  if (!strncmp(talker, "GA", 2)) return GPS_C_GALILEO;
  if (!strncmp(talker, "GB", 2) || !strncmp(talker, "BD", 2)) return GPS_C_BEIDOU;
  if (!strncmp(talker, "GQ", 2) || !strncmp(talker, "QZ", 2)) return GPS_C_QZSS;
  if (prn >= 1 && prn <= 32) return GPS_C_GPS;
  if ((prn >= 33 && prn <= 64) || (prn >= 120 && prn <= 158)) return GPS_C_SBAS;
  if (prn >= 65 && prn <= 96) return GPS_C_GLONASS;
  if (prn >= 193 && prn <= 200) return GPS_C_QZSS;
  if ((prn >= 201 && prn <= 263) || (prn >= 401 && prn <= 437)) return GPS_C_BEIDOU;
  if (prn >= 301 && prn <= 336) return GPS_C_GALILEO;
  return 0;
}

static int8_t talker_index(const char *s) {
  if (!strncmp(s, "GP", 2)) return 0;
  if (!strncmp(s, "GL", 2)) return 1;
  if (!strncmp(s, "GA", 2)) return 2;
  if (!strncmp(s, "GB", 2) || !strncmp(s, "BD", 2)) return 3;
  if (!strncmp(s, "GQ", 2) || !strncmp(s, "QZ", 2)) return 4;
  return -1;
}

// ---- sentence parser

void nmea_parser_init(nmea_parser *p) { memset(p, 0, sizeof(*p)); }

bool nmea_feed(nmea_parser *p, uint8_t b) {
  int8_t h, l;
  uint8_t sum = 0, i;
  if (b == '$') {
    if (p->in) p->bad++;  // the last one never ended
    p->in = true;
    p->n = 0;
    return false;
  }
  if (!p->in) return false;
  if (b == '\r' || b == '\n') {
    p->in = false;
    p->buf[p->n] = 0;
    if (p->n < 4 || p->buf[p->n - 3] != '*') {  // body*HH
      p->bad++;
      return false;
    }
    h = hexval(p->buf[p->n - 2]);
    l = hexval(p->buf[p->n - 1]);
    for (i = 0; i + 3 < p->n; i++) sum ^= (uint8_t)p->buf[i];
    if (h < 0 || l < 0 || sum != (uint8_t)(h * 16 + l)) {
      p->bad++;
      return false;
    }
    p->buf[p->n - 3] = 0;
    p->good++;
    return true;
  }
  if (b < 0x20 || b > 0x7E || p->n >= NMEA_MAX) {  // binary (the wrong baud rate) or far too long
    p->in = false;
    p->bad++;
    return false;
  }
  p->buf[p->n++] = (char)b;
  return false;
}

// ---- fields

bool nmea_coord_e7(const char *field, char hemi, int32_t *out) {
  // ddmm.mmmm or dddmm.mmmm: the minutes are the two digits before the point
  const char *dot;
  uint8_t int_len, i;
  uint32_t deg = 0, min_e7, v;
  if (!field || !*field) return false;
  dot = strchr(field, '.');
  int_len = (uint8_t)(dot ? (uint8_t)(dot - field) : strlen(field));
  if (int_len < 3 || int_len > 5) return false;
  for (i = 0; i + 2 < int_len; i++) {
    if (!is_digit(field[i])) return false;
    deg = deg * 10u + (uint32_t)(field[i] - '0');
  }
  if (!parse_fixed(field + int_len - 2, 7, &min_e7)) return false;  // minutes x 1e7
  if (min_e7 >= 600000000UL || deg > 180) return false;
  v = deg * 10000000UL + (min_e7 + 30u) / 60u;  // at most 1.81e9: fits
  if (hemi == 'S' || hemi == 'W') *out = -(int32_t)v;
  else if (hemi == 'N' || hemi == 'E') *out = (int32_t)v;
  else return false;
  return true;
}

int32_t nmea_time_ms(const char *f) {
  int32_t h, m, s;
  uint32_t ms = 0;
  uint8_t i;
  if (!f || strlen(f) < 6) return -1;
  for (i = 0; i < 6; i++) {
    if (!is_digit(f[i])) return -1;
  }
  h = (f[0] - '0') * 10 + (f[1] - '0');
  m = (f[2] - '0') * 10 + (f[3] - '0');
  s = (f[4] - '0') * 10 + (f[5] - '0');
  if (h > 23 || m > 59 || s > 60) return -1;
  if (f[6] == '.') {
    if (!parse_fixed(f + 6, 3, &ms) || ms > 999) return -1;  // ".25" -> 250
  } else if (f[6]) {
    return -1;
  }
  return ((h * 60 + m) * 60 + s) * 1000L + (int32_t)ms;
}

// ---- epochs

static struct {
  int32_t tod;  // the epoch's time of day, ms
  bool rmc, gga, done;
  uint32_t rmc_at, gga_at, gsa_at, first_at;
  bool rmc_ok;
  uint8_t gga_quality, gga_sats;
  bool have_pos, have_alt, have_date, have_course;
  int32_t lat, lon, alt_mm;
  uint32_t speed, course;
  uint8_t day, month;
  uint16_t year;
  // GSA, kept across epochs (it usually follows RMC / GGA)
  uint8_t nav_mode;
  uint16_t pdop;
  uint8_t mask_build, mask_last;
  // GSV: satellites in view per talker (GP, GL, GA, GB, GQ)
  uint8_t gsv[5];
  uint32_t gsv_at[5];
} e;

void nmea_epoch_init(void) {
  memset(&e, 0, sizeof(e));
  e.tod = -1;
  e.pdop = 0xFFFF;
}

static void begin(int32_t tod) {
  if (tod == e.tod) return;
  e.tod = tod;
  e.rmc = e.gga = e.done = false;
  e.rmc_ok = false;
  e.gga_quality = e.gga_sats = 0;
  e.have_pos = e.have_alt = e.have_date = e.have_course = false;
  e.speed = 0;
  if (e.mask_build) {  // the GSA of the epoch before
    e.mask_last = e.mask_build;
    e.mask_build = 0;
  }
}

static void finish(uint32_t now, gps_fix *f) {
  int32_t t;
  memset(f, 0, sizeof(*f));
  f->fix_ok = e.rmc ? e.rmc_ok : e.gga_quality > 0;
  if (e.rmc && e.gga && e.gga_quality == 0) f->fix_ok = false;
  if (f->fix_ok && e.have_pos) {
    if (recent(e.gsa_at, now, SKY_MS) && (e.nav_mode == 2 || e.nav_mode == 3)) f->fix_type = e.nav_mode;
    else f->fix_type = (e.gga && e.have_alt) ? 3 : 2;  // RMC alone has no altitude: call it 2D
  } else {
    f->fix_ok = false;
  }
  if (e.have_pos) {
    f->lat_e7 = e.lat;
    f->lon_e7 = e.lon;
  }
  f->alt_mm = e.have_alt ? e.alt_mm : 0;
  f->speed_mm_s = e.speed;
  f->heading_e5 = e.have_course ? e.course : 0;
  f->heading_valid = e.have_course && f->fix_ok;
  f->sats_used = e.gga_sats;
  f->pdop_x100 = recent(e.gsa_at, now, SKY_MS) ? e.pdop : 0xFFFF;
  t = e.tod / 1000;
  f->hour = (uint8_t)(t / 3600);
  f->minute = (uint8_t)(t / 60 % 60);
  f->second = (uint8_t)(t % 60);
  f->ms = (uint16_t)(e.tod % 1000);
  f->time_valid = true;
  if (e.have_date) {
    f->unix_s = gps_unix_seconds(e.year, e.month, e.day, f->hour, f->minute, f->second);
    f->date_valid = f->unix_s != 0;
  }
}

bool nmea_epoch_apply(char *s, uint32_t now, gps_fix *out) {
  const char *f[MAX_FIELDS];
  uint8_t n = 0, i;
  char *p;
  const char *type, *d;
  int32_t t, la, lo, alt;
  uint32_t v, q, kn_e3, cog_e5, sys;
  int8_t ti;
  bool learnt, rmc_ok, gga_ok;
  if (!s || strlen(s) < 5) return false;
  // split into fields in place; missing fields read as ""
  f[n++] = s;
  for (p = s; *p && n < MAX_FIELDS; p++) {
    if (*p == ',') {
      *p = 0;
      f[n++] = p + 1;
    }
  }
  for (i = n; i < MAX_FIELDS; i++) f[i] = "";
  type = f[0] + 2;  // after the talker

  if (!strcmp(type, "RMC")) {
    t = nmea_time_ms(f[1]);
    if (t < 0) return false;  // no time yet: nothing to build an epoch on
    begin(t);
    e.rmc = true;
    e.rmc_at = now ? now : 1;
    e.rmc_ok = f[2][0] == 'A';
    if (nmea_coord_e7(f[3], f[4][0], &la) && nmea_coord_e7(f[5], f[6][0], &lo)) {
      e.lat = la;
      e.lon = lo;
      e.have_pos = true;
    }
    if (parse_fixed(f[7], 3, &kn_e3)) {  // knots -> mm/s: x 1852000 / 3600 = x 463 / 900
      if (kn_e3 > 9000000UL) kn_e3 = 9000000UL;
      e.speed = (kn_e3 * 463u + 450u) / 900u;
    }
    if (parse_fixed(f[8], 5, &cog_e5)) {
      e.course = cog_e5 % 36000000UL;
      e.have_course = true;
    }
    d = f[9];
    if (strlen(d) == 6 && is_digit(d[0]) && is_digit(d[5])) {
      uint8_t yy;
      e.day = (uint8_t)((d[0] - '0') * 10 + (d[1] - '0'));
      e.month = (uint8_t)((d[2] - '0') * 10 + (d[3] - '0'));
      yy = (uint8_t)((d[4] - '0') * 10 + (d[5] - '0'));
      e.year = (uint16_t)(yy >= 80 ? 1900 + yy : 2000 + yy);
      e.have_date = true;
    }
  } else if (!strcmp(type, "GGA")) {
    t = nmea_time_ms(f[1]);
    if (t < 0) return false;
    begin(t);
    e.gga = true;
    e.gga_at = now ? now : 1;
    q = 0;
    v = 0;
    parse_uint(f[6], &q);
    parse_uint(f[7], &v);
    e.gga_quality = (uint8_t)(q > 9 ? 9 : q);
    e.gga_sats = (uint8_t)(v > 255 ? 255 : v);
    if (!e.have_pos && nmea_coord_e7(f[2], f[3][0], &la) && nmea_coord_e7(f[4], f[5][0], &lo)) {
      e.lat = la;
      e.lon = lo;
      e.have_pos = true;
    }
    if (parse_signed_fixed(f[9], 3, &alt)) {
      e.alt_mm = alt;
      e.have_alt = true;
    }
  } else if (!strcmp(type, "GSA")) {
    e.gsa_at = now ? now : 1;
    v = 0;
    parse_uint(f[2], &v);
    e.nav_mode = (uint8_t)v;
    e.pdop = parse_fixed(f[15], 2, &v) ? (uint16_t)(v > 0xFFFE ? 0xFFFE : v) : 0xFFFF;
    sys = 0;
    parse_uint(f[18], &sys);
    for (i = 3; i <= 14; i++) {
      if (parse_uint(f[i], &v)) e.mask_build |= sat_bit(f[0], (uint8_t)sys, v);
    }
    return false;
  } else if (!strcmp(type, "GSV")) {
    ti = talker_index(f[0]);
    if (ti >= 0 && parse_uint(f[3], &v)) {
      // NMEA 4.11 sends one GSV group per signal: keep the largest count heard within half a second
      const uint8_t c = (uint8_t)(v > 255 ? 255 : v);
      if (e.gsv_at[ti] && now - e.gsv_at[ti] < 500u) {
        if (c > e.gsv[ti]) e.gsv[ti] = c;
      } else {
        e.gsv[ti] = c;
      }
      e.gsv_at[ti] = now ? now : 1;
    }
    return false;
  } else {
    return false;
  }
  if (e.done) return false;
  // complete when RMC and GGA are each in, or have not been heard lately (the puck does not send it). For the first
  // 2.5 s of the stream nothing is known to be missing yet: both are waited for
  if (!e.first_at) e.first_at = now ? now : 1;
  learnt = now - e.first_at >= RECENT_MS;
  rmc_ok = e.rmc || (learnt && !recent(e.rmc_at, now, RECENT_MS));
  gga_ok = e.gga || (learnt && !recent(e.gga_at, now, RECENT_MS));
  if (!rmc_ok || !gga_ok) return false;
  finish(now, out);
  e.done = true;
  return true;
}

gps_sky nmea_sky(uint32_t now) {
  gps_sky s;
  uint16_t seen = 0;
  uint8_t i;
  for (i = 0; i < 5; i++) {
    if (recent(e.gsv_at[i], now, SKY_MS)) seen += e.gsv[i];
  }
  s.seen = (uint8_t)(seen > 255 ? 255 : seen);
  s.used_mask = recent(e.gsa_at, now, SKY_MS) ? (uint8_t)(e.mask_last | e.mask_build) : 0;
  return s;
}

// ---- time

bool gps_has_fix(const gps_fix *f) { return f->fix_ok && f->fix_type >= 2; }
bool gps_has_time(const gps_fix *f) { return f->time_valid && f->date_valid && f->unix_s != 0; }

uint32_t gps_unix_seconds(uint16_t y, uint8_t mo, uint8_t d, uint8_t h, uint8_t mi, uint8_t s) {
  int32_t yy, era, yoe, m, doy, doe, days;
  if (y < 2000 || y > 2105 || mo < 1 || mo > 12 || d < 1 || d > 31 || h > 23 || mi > 59 || s > 60) return 0;
  // days from civil (H. Hinnant), March-based year
  yy = (int32_t)y - (mo <= 2 ? 1 : 0);
  era = yy / 400;
  yoe = yy - era * 400;
  m = mo;
  doy = (153L * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
  doe = yoe * 365L + yoe / 4 - yoe / 100 + doy;
  days = era * 146097L + doe - 719468L;
  return (uint32_t)days * 86400UL + (uint32_t)h * 3600UL + (uint32_t)mi * 60UL + s;
}
