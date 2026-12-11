#include "boot_log.h"

#include <Arduino.h>
#include <Preferences.h>
#include <esp_attr.h>
#include <esp_heap_caps.h>
#include <esp_system.h>
#include <stdio.h>
#include <string.h>

#include "phone.h"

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

// ---- the event history (NVS "boots"/"ev"); read into a stack copy only to change or print it, no heap kept ----

enum : uint8_t { kEvBoot = 1, kEvLinkDown = 2 };
enum : uint8_t { kFlagPrevKept = 1 };
constexpr uint8_t kEventsVersion = 1;

struct Event {
  uint8_t kind;      // kEvBoot / kEvLinkDown
  uint8_t code;      // the reset reason / the HCI reason
  uint8_t flags;     // kFlagPrevKept: a boot with the last run's record
  uint8_t repeat;    // a boot: how many in a row like it; a drop: 1 + drops merged into it
  uint32_t boot;     // the boot number it happened in
  uint32_t t_s;      // a boot: the last run's uptime; a drop: this run's uptime
  uint32_t link_s;   // a drop: how long the link had been up (0 = not known)
  uint32_t heap;     // a drop: free internal heap then
  uint32_t min_heap; // a boot: the last run's lowest; a drop: this run's lowest so far
};
struct Events {
  uint8_t version, head, count, reserved;  // head = where the next one goes
  Event ev[kBootLogEvents];
};

void events_load(Preferences &p, Events &e) {
  if (p.getBytes("ev", &e, sizeof(e)) != sizeof(e) || e.version != kEventsVersion || e.head >= kBootLogEvents ||
      e.count > kBootLogEvents) {
    memset(&e, 0, sizeof(e));
    e.version = kEventsVersion;
  }
}

Event *events_last(Events &e) {
  return e.count ? &e.ev[(e.head + kBootLogEvents - 1) % kBootLogEvents] : nullptr;
}

void events_push(Events &e, const Event &ev) {
  e.ev[e.head] = ev;
  e.head = (e.head + 1) % kBootLogEvents;
  if (e.count < kBootLogEvents) e.count++;
}

int hms(char *out, size_t n, uint32_t t) {
  return snprintf(out, n, "%lu:%02lu:%02lu", (unsigned long)(t / 3600), (unsigned long)(t / 60 % 60),
                  (unsigned long)(t % 60));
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

  Events e;
  events_load(p, e);
  Event ev = {};
  ev.kind = kEvBoot;
  ev.code = (uint8_t)s_reason;
  ev.flags = s_prev_kept ? kFlagPrevKept : 0;
  ev.repeat = 1;
  ev.boot = s_boots;
  ev.t_s = s_prev_kept ? s_prev_uptime_s : 0;
  ev.min_heap = s_prev_kept ? s_prev_min_heap : 0;
  Event *last = events_last(e);
  if (last && last->kind == kEvBoot && last->code == ev.code && last->flags == ev.flags) {
    // the same again with nothing between: count it, keep the latest numbers, push no drops out
    ev.repeat = last->repeat < 255 ? last->repeat + 1 : 255;
    *last = ev;
  } else {
    events_push(e, ev);
  }
  p.putBytes("ev", &e, sizeof(e));
  p.end();
}

void boot_log_link_down(uint8_t reason, uint32_t link_up_s, uint8_t missed) {
  Event ev = {};
  ev.kind = kEvLinkDown;
  ev.code = reason;
  ev.repeat = missed < 254 ? missed + 1 : 255;
  ev.boot = s_boots;
  ev.t_s = millis() / 1000u;
  ev.link_s = link_up_s;
  ev.heap = (uint32_t)heap_caps_get_free_size(MALLOC_CAP_INTERNAL);
  ev.min_heap = (uint32_t)heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL);
  Preferences p;
  if (!p.begin("boots", false)) return;
  Events e;
  events_load(p, e);
  events_push(e, ev);
  p.putBytes("ev", &e, sizeof(e));
  p.end();
}

void boot_log_print_events() {
  Preferences p;
  if (!p.begin("boots", true)) {
    Serial.println("events: none saved");
    return;
  }
  Events e;
  events_load(p, e);
  p.end();
  if (!e.count) {
    Serial.println("events: none saved");
    return;
  }
  Serial.printf("events, oldest first (%u kept, up to %d; `events clear` forgets them):\n", (unsigned)e.count,
                kBootLogEvents);
  for (int i = 0; i < e.count; i++) {
    const Event &ev = e.ev[(e.head + kBootLogEvents - e.count + i) % kBootLogEvents];
    char line[200], t[16];
    int k = snprintf(line, sizeof(line), "  boot %lu", (unsigned long)ev.boot);
    if (ev.kind == kEvBoot) {
      const char *why = reason_name((esp_reset_reason_t)ev.code);
      char other[24];
      if (!why) {
        snprintf(other, sizeof(other), "reset reason %d", (int)ev.code);
        why = other;
      }
      k += snprintf(line + k, sizeof(line) - k, ": %s%s", unplanned((esp_reset_reason_t)ev.code) ? "UNPLANNED " : "",
                    why);
      if (ev.repeat > 1 && k < (int)sizeof(line))
        k += snprintf(line + k, sizeof(line) - k, " x%u (boots %lu-%lu)", (unsigned)ev.repeat,
                      (unsigned long)(ev.boot - ev.repeat + 1), (unsigned long)ev.boot);
      if (k < (int)sizeof(line)) {
        if (ev.flags & kFlagPrevKept) {
          hms(t, sizeof(t), ev.t_s);
          snprintf(line + k, sizeof(line) - k, "; last run %s, min heap %lu B", t, (unsigned long)ev.min_heap);
        } else {
          snprintf(line + k, sizeof(line) - k, "; last run not kept");
        }
      }
    } else {
      hms(t, sizeof(t), ev.t_s);
      const char *why = phone_link_reason_name(ev.code);
      k += snprintf(line + k, sizeof(line) - k, ", up %s: link down 0x%02X %s", t, (unsigned)ev.code, why ? why : "");
      if (k < (int)sizeof(line)) {
        if (ev.link_s) {
          hms(t, sizeof(t), ev.link_s);
        } else {
          snprintf(t, sizeof(t), "?");
        }
        k += snprintf(line + k, sizeof(line) - k, "; link was up %s; heap %lu free, %lu lowest", t,
                      (unsigned long)ev.heap, (unsigned long)ev.min_heap);
      }
      if (ev.repeat > 1 && k < (int)sizeof(line))
        snprintf(line + k, sizeof(line) - k, "; +%u earlier drop(s) not kept", (unsigned)(ev.repeat - 1));
    }
    Serial.println(line);
  }
}

void boot_log_clear_events() {
  Preferences p;
  if (!p.begin("boots", false)) return;
  p.remove("ev");
  p.end();
  Serial.println("events: cleared");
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
