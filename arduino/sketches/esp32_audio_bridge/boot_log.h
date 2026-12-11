#pragma once

/*
 * Why the card last restarted, kept so a drop in the car can be told apart from a Bluetooth link loss.
 *
 * At boot: the reset reason (power-up, brownout, crash, watchdog...), the boot count and the count of unplanned
 * restarts (NVS), and what the previous run left in RTC memory: how long it ran and the lowest free internal heap it
 * reached. That memory survives a crash and a watchdog; after a power-up (and possibly a brownout, which may reset
 * the RTC domain too) the record reads as "not kept". The reason itself is always there.
 *
 * The line goes to Serial at boot and on `boot`, and once over CAN as a LOG line (the center prints LOG lines on its
 * serial console as "[log 0x14 Audio card] ..."), a warning for an unplanned restart.
 */

#include <stddef.h>
#include <stdint.h>

/** Once, first thing in setup(): reads the reason and the previous run's record, counts the boot. */
void boot_log_begin();
/** Every loop pass: keeps this run's uptime and lowest free internal heap in RTC memory (cheap; writes once a second). */
void boot_log_tick(uint32_t now_ms);
/** The boot line: "boot 12: brownout (supply dipped); unplanned 3 of 12; last run 0:41:07, min heap 18432 B"
 *  (fits a LOG line, 120 bytes). */
void boot_log_line(char *out, size_t n);
/** The restart was not a power-up or a planned one: a brownout, a crash or a watchdog. */
bool boot_log_unplanned();
