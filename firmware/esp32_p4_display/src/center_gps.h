#pragma once

#include <Arduino.h>
#include <Preferences.h>
#include <stdint.h>

#include <elc_can_codec.h>

/** Secondary UART for NMEA from an external GPS (GPS TX → this RX). Often called “soft serial” in wiring
 *  guides; on ESP32 this is a hardware UART, not bit-banged SoftwareSerial. */
void center_gps_begin(Preferences &prefs);

/** Drain GPS UART and parse RMC/ZDA (UTC) into settimeofday. Non-blocking; call from main loop. */
void center_gps_loop();

/** A frame from the bus: the GPS card's position, fix and time (0x222, 0x223, 0x225) set the clock and the fix like the
 *  UART's NMEA does, and win over it while they arrive. True when the frame was one of them. */
bool center_gps_can_frame(const ElcCanFrame &f);

/** The GPS card was heard on CAN in the last 3 s (with a fix or not). */
bool center_gps_card_heard();

/** GPS is setting the clock: a UART fix, or a valid time from the GPS card in the last 3 s. */
bool center_gps_sets_clock();

/** millis() of last byte read from the GPS UART (0 if none yet). Use to confirm wiring/baud (NEO‑6M default 9600). */
uint32_t center_gps_last_uart_byte_ms();

/** True once we have lat/lon from RMC (status A) or GGA (fix quality 1–9), or while the GPS card reports a fix. */
bool center_gps_have_position_fix();

uint32_t center_gps_uart_baud();

/** If a fix is stored, writes lat/lon and returns true. */
bool center_gps_last_fix_coords(double *out_lat, double *out_lon);

/** Current incomplete NMEA line (between sentence starts and CR/LF); not necessarily null-terminated internally. */
void center_gps_diag_copy_partial(char *out, size_t cap);

#ifndef CENTER_GPS_DIAG_RECENT_LINES
#define CENTER_GPS_DIAG_RECENT_LINES 15
#endif

/** Last `CENTER_GPS_DIAG_RECENT_LINES` complete `$` sentences, oldest at [0], newest at [N-1]. */
void center_gps_diag_copy_recent(char out_rows[CENTER_GPS_DIAG_RECENT_LINES][128]);
