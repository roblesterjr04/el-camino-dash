// The Si4737 driver (AN332). Command and property numbers are AN332's; the start-up order is radio_card.md's
// (Settled by the documents): POWER_UP digital, REFCLK from DCLK, output format, tune, then the sample rate.
#include "si47xx.h"

#include <string.h>

// commands
#define CMD_POWER_UP 0x01u
#define CMD_POWER_DOWN 0x11u
#define CMD_SET_PROPERTY 0x12u
#define CMD_GET_INT_STATUS 0x14u
#define CMD_FM_TUNE_FREQ 0x20u
#define CMD_FM_SEEK_START 0x21u
#define CMD_FM_TUNE_STATUS 0x22u
#define CMD_FM_RSQ_STATUS 0x23u
#define CMD_FM_RDS_STATUS 0x24u
#define CMD_AM_TUNE_FREQ 0x40u
#define CMD_AM_SEEK_START 0x41u
#define CMD_AM_TUNE_STATUS 0x42u
#define CMD_AM_RSQ_STATUS 0x43u
#define CMD_WB_TUNE_FREQ 0x50u
#define CMD_WB_TUNE_STATUS 0x52u
#define CMD_WB_RSQ_STATUS 0x53u
// properties
#define P_GPO_IEN 0x0001u
#define P_DIGITAL_OUTPUT_FORMAT 0x0102u
#define P_DIGITAL_OUTPUT_SAMPLE_RATE 0x0104u
#define P_REFCLK_FREQ 0x0201u
#define P_REFCLK_PRESCALE 0x0202u
#define P_FM_DEEMPHASIS 0x1100u
#define P_FM_SEEK_BAND_BOTTOM 0x1400u
#define P_FM_SEEK_BAND_TOP 0x1401u
#define P_FM_SEEK_FREQ_SPACING 0x1402u
#define P_FM_SEEK_SNR 0x1403u
#define P_FM_SEEK_RSSI 0x1404u
#define P_RDS_INT_SOURCE 0x1500u
#define P_RDS_INT_FIFO_COUNT 0x1501u
#define P_RDS_CONFIG 0x1502u
#define P_AM_SEEK_BAND_BOTTOM 0x3400u
#define P_AM_SEEK_BAND_TOP 0x3401u
#define P_AM_SEEK_FREQ_SPACING 0x3402u
#define P_AM_SEEK_SNR 0x3403u
#define P_AM_SEEK_RSSI 0x3404u
#define P_RX_HARD_MUTE 0x4001u
// status bits
#define ST_CTS 0x80u
#define ST_ERR 0x40u
#define ST_STC 0x01u

#define POWER_UP_MS 120u
#define TUNE_MS 500u
#define SEEK_MS 20000u
#define RSQ_MS 1000u
#define RDS_POLL_MS 40u

static struct {
  uint8_t state;
  uint8_t band, region;
  uint8_t rssi_min, snr_min;
  bool muted;
  uint32_t khz;  // asked for
  uint32_t at;   // the state's start
  uint32_t rsq_at, rds_at, check_at;
  bool first_tune;  // the start-up's tune: the sample rate comes after it
  bool mute_dirty, thr_dirty;
} s;

/** A command, then its answer: wait for CTS (a few ms at most), read status + rn bytes. */
static bool cmd(const uint8_t *b, uint8_t n, uint8_t *resp, uint8_t rn) {
  uint8_t r[16];
  uint8_t i;
  if (rn > 15) rn = 15;
  if (!si_hw_write(b, n)) return false;
  for (i = 0; i < 100; i++) {
    if (!si_hw_read(r, (uint8_t)(rn + 1))) return false;
    if (r[0] & ST_CTS) {
      if (resp) memcpy(resp, r, (size_t)rn + 1);
      return !(r[0] & ST_ERR);
    }
    si_hw_delay_us(100);
  }
  return false;
}

static bool prop(uint16_t p, uint16_t v) {
  uint8_t b[6];
  b[0] = CMD_SET_PROPERTY;
  b[1] = 0;
  b[2] = (uint8_t)(p >> 8);
  b[3] = (uint8_t)p;
  b[4] = (uint8_t)(v >> 8);
  b[5] = (uint8_t)v;
  return cmd(b, 6, NULL, 0);
}

static void fail(void) {
  s.state = SI_FAILED;
  si_hw_reset(true);
}

static uint16_t fm_lo(void) { return s.region == SI_EU ? 8750u : 8790u; }  // 10 kHz units
static uint16_t fm_hi(void) { return s.region == SI_EU ? 10800u : 10790u; }

static bool thresholds(void) {
  if (s.band == SI_WB) return true;  // nothing to seek: radio.c compares RSSI / SNR itself
  if (s.band == SI_FM) return prop(P_FM_SEEK_SNR, s.snr_min) && prop(P_FM_SEEK_RSSI, s.rssi_min);
  return prop(P_AM_SEEK_SNR, s.snr_min) && prop(P_AM_SEEK_RSSI, s.rssi_min);
}

static bool configure(void) {
  bool ok = prop(P_REFCLK_FREQ, 32000u) &&  // DCLK 3.072 MHz / 96 = 32 kHz
            prop(P_REFCLK_PRESCALE, 0x1060u) &&  // bit 12: the reference is DCLK; prescale 96
            prop(P_DIGITAL_OUTPUT_FORMAT, 0) &&  // I2S, 16-bit, stereo, rising edge
            prop(P_RX_HARD_MUTE, s.muted ? 3u : 0u);
  if (!ok) return false;
  if (s.band == SI_FM) {
    ok = prop(P_FM_DEEMPHASIS, s.region == SI_EU ? 1u : 2u) &&  // 50 / 75 us
         prop(P_FM_SEEK_BAND_BOTTOM, fm_lo()) && prop(P_FM_SEEK_BAND_TOP, fm_hi()) &&
         prop(P_FM_SEEK_FREQ_SPACING, s.region == SI_EU ? 10u : 20u) &&
         prop(P_RDS_INT_SOURCE, 0x0001u) &&    // RDSRECV: groups in the FIFO
         prop(P_RDS_INT_FIFO_COUNT, 1u) &&
         prop(P_RDS_CONFIG, 0xAA01u) &&        // accept up to 2 corrected bits per block, RDS on
         prop(P_GPO_IEN, 0x0005u);             // STC and RDS interrupts on GPO2
  } else if (s.band == SI_WB) {
    ok = prop(P_GPO_IEN, 0x0001u);  // STC on GPO2
  } else {
    ok = prop(P_AM_SEEK_BAND_BOTTOM, s.region == SI_EU ? 522u : 520u) && prop(P_AM_SEEK_BAND_TOP, 1710u) &&
         prop(P_AM_SEEK_FREQ_SPACING, s.region == SI_EU ? 9u : 10u) && prop(P_GPO_IEN, 0x0001u);
  }
  return ok && thresholds();
}

static bool send_tune(void) {
  uint8_t b[6];
  uint16_t f;
  if (s.band == SI_FM) {
    f = (uint16_t)(s.khz / 10u);
    b[0] = CMD_FM_TUNE_FREQ;
    b[1] = 0;
    b[2] = (uint8_t)(f >> 8);
    b[3] = (uint8_t)f;
    b[4] = 0;  // antenna capacitor: automatic
    return cmd(b, 5, NULL, 0);
  }
  if (s.band == SI_WB) {
    f = (uint16_t)(s.khz * 2u / 5u);  // 2.5 kHz units: 162.400 MHz = 64960
    b[0] = CMD_WB_TUNE_FREQ;
    b[1] = 0;
    b[2] = (uint8_t)(f >> 8);
    b[3] = (uint8_t)f;
    return cmd(b, 4, NULL, 0);
  }
  f = (uint16_t)s.khz;
  b[0] = CMD_AM_TUNE_FREQ;
  b[1] = 0;
  b[2] = (uint8_t)(f >> 8);
  b[3] = (uint8_t)f;
  b[4] = 0;
  b[5] = 0;
  return cmd(b, 6, NULL, 0);
}

void si_start(uint8_t band, uint8_t region, uint32_t khz, uint8_t rssi_min, uint8_t snr_min, bool muted,
              uint32_t now) {
  uint8_t b[3];
  memset(&s, 0, sizeof(s));
  s.band = band;
  s.region = region;
  s.khz = khz;
  s.rssi_min = rssi_min;
  s.snr_min = snr_min;
  s.muted = muted;
  // reset: RST low at least 100 us, then high with SCLK high (2-wire mode; GPO1 / GPO2 at their own pulls)
  si_hw_reset(true);
  si_hw_delay_us(250);
  si_hw_reset(false);
  si_hw_delay_us(250);
  b[0] = CMD_POWER_UP;
  b[1] = (uint8_t)(0x40u | (band == SI_AM ? 1u : band == SI_WB ? 3u : 0u));  // FUNC: FM 0, AM 1, WB 3; GPO2 as the
                                                                             // interrupt output; XOSCEN 0: no crystal
  b[2] = 0xB5;  // analog (LOUT / ROUT) + digital on DCLK / DFS / DOUT; 0xB0 puts digital on LOUT / ROUT
  if (!si_hw_write(b, 3)) {
    fail();
    return;
  }
  s.state = SI_POWERING;
  s.at = now;
}

void si_stop(bool clocks) {
  uint8_t b[1];
  if (s.state != SI_OFF && s.state != SI_FAILED) {
    if (clocks) prop(P_DIGITAL_OUTPUT_SAMPLE_RATE, 0);  // before the clocks stop, or the chip hangs
    b[0] = CMD_POWER_DOWN;
    cmd(b, 1, NULL, 0);
  }
  si_hw_reset(true);
  s.state = SI_OFF;
}

void si_tune(uint32_t khz, uint32_t now) {
  s.khz = khz;
  if (s.state != SI_READY && s.state != SI_SEEKING && s.state != SI_TUNING) return;  // used at the next start
  if (!send_tune()) {
    fail();
    return;
  }
  s.state = SI_TUNING;
  s.at = now;
  s.check_at = now;
}

void si_seek(bool up, uint32_t now) {
  uint8_t b[6];
  uint8_t n = 2;
  if (s.state != SI_READY || s.band == SI_WB) return;
  b[0] = s.band == SI_FM ? CMD_FM_SEEK_START : CMD_AM_SEEK_START;
  b[1] = (uint8_t)((up ? 0x08u : 0) | 0x04u);  // SEEKUP, WRAP
  if (s.band == SI_AM) {
    b[2] = b[3] = b[4] = b[5] = 0;
    n = 6;
  }
  if (!cmd(b, n, NULL, 0)) {
    fail();
    return;
  }
  s.state = SI_SEEKING;
  s.at = now;
  s.check_at = now;
}

void si_mute(bool muted) {
  if (muted == s.muted) return;
  s.muted = muted;
  s.mute_dirty = true;
}

void si_thresholds(uint8_t rssi_min, uint8_t snr_min) {
  if (rssi_min == s.rssi_min && snr_min == s.snr_min) return;
  s.rssi_min = rssi_min;
  s.snr_min = snr_min;
  s.thr_dirty = true;
}

uint8_t si_state(void) { return s.state; }

/** STC: the tune or seek is done (read with INTACK). */
static bool tune_done(uint32_t now, si_event *ev) {
  uint8_t b[2], r[8];
  // GET_INT_STATUS first: TUNE_STATUS with INTACK clears STCINT before its status byte is sent, so its own
  // status never shows STC (seen in the cluster 2026-12-12: status 0x80, the tune "timed out")
  b[0] = CMD_GET_INT_STATUS;
  if (!cmd(b, 1, r, 1)) {
    fail();
    ev->what = SI_EV_FAILED;
    return true;
  }
  if (!(r[0] & ST_STC)) return false;
  b[0] = s.band == SI_FM ? CMD_FM_TUNE_STATUS : s.band == SI_WB ? CMD_WB_TUNE_STATUS : CMD_AM_TUNE_STATUS;
  b[1] = 0x01;  // INTACK
  if (!cmd(b, 2, r, s.band == SI_WB ? 5u : 7u)) {  // WB: status + 5 (valid, frequency, RSSI, SNR)
    fail();
    ev->what = SI_EV_FAILED;
    return true;
  }
  s.khz = (uint32_t)r[2] << 8 | r[3];
  s.khz = s.band == SI_FM ? s.khz * 10u : s.band == SI_WB ? s.khz * 5u / 2u : s.khz;
  ev->what = SI_EV_TUNED;
  ev->khz = s.khz;
  ev->valid = (r[1] & 0x01) != 0;
  ev->rssi = r[4];
  ev->snr = r[5];
  s.state = SI_READY;
  s.rsq_at = now;
  s.rds_at = now;
  if (s.first_tune) {  // the clocks run (the rail's), now the sample rate
    s.first_tune = false;
    if (!prop(P_DIGITAL_OUTPUT_SAMPLE_RATE, 48000u)) {
      fail();
      ev->what = SI_EV_FAILED;
    }
  }
  return true;
}

bool si_poll(uint32_t now, si_event *ev) {
  uint8_t b[2], r[16];
  memset(ev, 0, sizeof(*ev));
  switch (s.state) {
    case SI_POWERING:
      if (now - s.at < POWER_UP_MS) return false;
      if (!si_hw_read(r, 1) || !(r[0] & ST_CTS)) {
        if (now - s.at > 4u * POWER_UP_MS) {
          fail();
          ev->what = SI_EV_FAILED;
          return true;
        }
        return false;
      }
      if (!configure() || !send_tune()) {
        fail();
        ev->what = SI_EV_FAILED;
        return true;
      }
      s.first_tune = true;
      s.state = SI_TUNING;
      s.at = s.check_at = now;
      return false;

    case SI_TUNING:
    case SI_SEEKING: {
      // a quiet bus while it tunes (the data sheet): ask only when GPO2 says so, or now and then as a fallback
      const uint32_t limit = s.state == SI_TUNING ? TUNE_MS : SEEK_MS;
      if (!si_hw_int() && now - s.check_at < 250u && now - s.at < limit) return false;
      s.check_at = now;
      if (tune_done(now, ev)) return true;
      if (now - s.at >= limit) {
        fail();
        ev->what = SI_EV_FAILED;
        return true;
      }
      return false;
    }

    case SI_READY:
      if (s.mute_dirty) {
        s.mute_dirty = false;
        if (!prop(P_RX_HARD_MUTE, s.muted ? 3u : 0u)) break;
      }
      if (s.thr_dirty) {
        s.thr_dirty = false;
        if (!thresholds()) break;
      }
      if (s.band == SI_FM && (si_hw_int() || now - s.rds_at >= RDS_POLL_MS)) {
        s.rds_at = now;
        b[0] = CMD_FM_RDS_STATUS;
        b[1] = 0x01;  // INTACK; takes the oldest group out of the FIFO
        if (!cmd(b, 2, r, 13)) break;  // 13 bytes: BLE is the last
        // a group came with this answer: RDSFIFOUSED, or RDSRECV for the last one out (AN332 is unclear which;
        // a group seen twice does no harm)
        if (r[3] || (r[1] & 0x01)) {
          ev->what = SI_EV_RDS;
          ev->blocks[0] = (uint16_t)(r[4] << 8 | r[5]);
          ev->blocks[1] = (uint16_t)(r[6] << 8 | r[7]);
          ev->blocks[2] = (uint16_t)(r[8] << 8 | r[9]);
          ev->blocks[3] = (uint16_t)(r[10] << 8 | r[11]);
          ev->ble = r[12];
          if (r[3] > 1) s.rds_at = now - RDS_POLL_MS;  // more waiting: again next pass
          return true;
        }
      }
      if (now - s.rsq_at >= RSQ_MS) {
        s.rsq_at = now;
        b[0] = s.band == SI_FM ? CMD_FM_RSQ_STATUS : s.band == SI_WB ? CMD_WB_RSQ_STATUS : CMD_AM_RSQ_STATUS;
        b[1] = 0x01;
        if (!cmd(b, 2, r, s.band == SI_WB ? 5u : 7u)) break;
        ev->what = SI_EV_RSQ;
        ev->khz = s.khz;
        ev->stereo = s.band == SI_FM && (r[3] & 0x80) != 0;  // PILOT
        ev->rssi = r[4];
        ev->snr = r[5];
        return true;
      }
      return false;

    default:
      return false;
  }
  fail();  // a command in READY went unanswered
  ev->what = SI_EV_FAILED;
  return true;
}
