#include "boot_log.h"

#include <Arduino.h>
#include <Preferences.h>
#include <esp_attr.h>
#include <esp_heap_caps.h>
#include <esp_system.h>
#include <stdio.h>

namespace {

constexpr uint32_t kMagic = 0xB0071065;

// This run's record, read by the next boot. RTC_NOINIT: not cleared at boot, lost only when the power goes.
struct RunRecord {
  uint32_t magic;
  uint32_t uptime_s;
  uint32_t min_heap;
  uint32_t check;  // magic ^ uptime_s ^ min_heap: a half-written or random record reads as not kept
};
RTC_NOINIT_ATTR RunRecord s_run;

esp_reset_reason_t s_reason = ESP_RST_UNKNOWN;
bool s_prev_kept = false;
uint32_t s_prev_uptime_s = 0, s_prev_min_heap = 0;
uint32_t s_boots = 0, s_unplanned = 0;
uint32_t s_tick_s = 0xFFFFFFFF;

const char *reason_name(esp_reset_reason_t r) {
  switch (r) {
    case ESP_RST_POWERON: return "power-up";
    case ESP_RST_EXT: return "reset pin";
    case ESP_RST_SW: return "software restart";
    case ESP_RST_PANIC: return "crash (panic)";
    case ESP_RST_INT_WDT: return "interrupt watchdog";
    case ESP_RST_TASK_WDT: return "task watchdog";
    case ESP_RST_WDT: return "other watchdog";
    case ESP_RST_DEEPSLEEP: return "deep sleep wake";
    case ESP_RST_BROWNOUT: return "brownout (supply dipped)";
    case ESP_RST_SDIO: return "SDIO";
    default: return nullptr;
  }
}

bool unplanned(esp_reset_reason_t r) {
  return r == ESP_RST_BROWNOUT || r == ESP_RST_PANIC || r == ESP_RST_INT_WDT || r == ESP_RST_TASK_WDT ||
         r == ESP_RST_WDT || r == ESP_RST_UNKNOWN;
}

}  // namespace

void boot_log_begin() {
  s_reason = esp_reset_reason();
  s_prev_kept = s_reason != ESP_RST_POWERON && s_run.magic == kMagic &&
                s_run.check == (kMagic ^ s_run.uptime_s ^ s_run.min_heap);
  if (s_prev_kept) {
    s_prev_uptime_s = s_run.uptime_s;
    s_prev_min_heap = s_run.min_heap;
  }
  s_run.magic = 0;  // this run's record starts at its first tick

  Preferences p;
  p.begin("boots", false);
  s_boots = p.getUInt("n", 0) + 1;
  s_unplanned = p.getUInt("bad", 0) + (unplanned(s_reason) ? 1 : 0);
  p.putUInt("n", s_boots);
  if (unplanned(s_reason)) p.putUInt("bad", s_unplanned);
  p.end();
}

void boot_log_tick(uint32_t now_ms) {
  const uint32_t s = now_ms / 1000u;
  if (s == s_tick_s) return;
  s_tick_s = s;
  const uint32_t heap = (uint32_t)heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL);
  s_run.magic = 0;  // invalid while it changes
  s_run.uptime_s = s;
  s_run.min_heap = heap;
  s_run.check = kMagic ^ s ^ heap;
  s_run.magic = kMagic;
}

bool boot_log_unplanned() { return unplanned(s_reason); }

void boot_log_line(char *out, size_t n) {
  const char *why = reason_name(s_reason);
  char other[24];
  if (!why) {
    snprintf(other, sizeof(other), "reset reason %d", (int)s_reason);
    why = other;
  }
  int k = snprintf(out, n, "boot %lu: %s; unplanned %lu of %lu", (unsigned long)s_boots, why, (unsigned long)s_unplanned,
                   (unsigned long)s_boots);
  if (k < 0 || (size_t)k >= n) return;
  if (s_prev_kept) {
    const uint32_t t = s_prev_uptime_s;
    snprintf(out + k, n - k, "; last run %lu:%02lu:%02lu, min heap %lu B", (unsigned long)(t / 3600),
             (unsigned long)(t / 60 % 60), (unsigned long)(t % 60), (unsigned long)s_prev_min_heap);
  } else {
    snprintf(out + k, n - k, "; last run not kept");
  }
}
