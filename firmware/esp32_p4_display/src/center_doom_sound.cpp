#include "center_doom_sound.h"

#if defined(ELC_DOOM) && ELC_DOOM

#include <Arduino.h>
#include <esp_heap_caps.h>
#include <esp_timer.h>
#include <freertos/FreeRTOS.h>
#include <freertos/idf_additions.h>
#include <freertos/semphr.h>
#include <freertos/task.h>

#include <chan_screen.h>
#include <elc_audio_stream.h>

#include "center_can.h"
#include "doom_sound.h"

namespace {

// The loop task stands still for a whole game tic (28 ms), and the driver's queue holds 14 ms of sound, so the frames are
// made and sent from a task of their own, every 5 ms.
constexpr uint32_t kPeriodMs = 5;
constexpr uint32_t kMaxLagSamples = DOOM_SOUND_RATE / 10;  // further behind than 100 ms: skip, do not burst
constexpr uint32_t kTaskStack = 6 * 1024;                  // in PSRAM, as the engine's
constexpr UBaseType_t kTaskPrio = 10;

SemaphoreHandle_t s_mu = nullptr;
TaskHandle_t s_task = nullptr;
volatile bool s_on = false;
volatile uint32_t s_sent = 0, s_refused = 0;

/** The agreement with the audio card, run with the center's channels. */
class Source : public ElcChService {
 public:
  void chTransfer(const ElcChTransfer &t, uint32_t now_ms) override {
    if (ElcChannels *ch = chan_screen()) stream.transfer(t, ch->node(), now_ms);
  }
  void chPoll(uint32_t now_ms) override {
    if (ElcChannels *ch = chan_screen()) stream.poll(*ch, now_ms);
  }
  ElcStreamSource stream;
};
Source s_source;
bool s_added = false;

void task(void *) {
  ElcStreamEncoder enc;
  int16_t pcm[ELC_STREAM_FRAME_SAMPLES];
  bool was_open = false;
  for (;;) {
    if (!s_on) {
      was_open = false;
      ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
      continue;
    }
    const uint8_t node = chan_screen()->node();
    const int64_t t0 = esp_timer_get_time();
    uint64_t made = 0;
    while (s_on) {
      vTaskDelay(pdMS_TO_TICKS(kPeriodMs));
      const bool open = s_source.stream.open();
      if (open && !was_open) enc.reset();
      was_open = open;
      const uint64_t due = (uint64_t)(esp_timer_get_time() - t0) * DOOM_SOUND_RATE / 1000000u;
      if (due - made > kMaxLagSamples) made = due - DOOM_SOUND_RATE * kPeriodMs / 1000;
      // Mixed whether or not anyone listens: the engine waits for its sounds to end.
      for (;;) {
        const int n = enc.need();
        if (made + n > due) break;
        doom_sound_mix(pcm, (size_t)n);
        made += n;
        if (!open) continue;
        ElcCanFrame f;
        enc.frame(node, pcm, f);
        if (center_can_stream_frame(f, 10)) s_sent = s_sent + 1;
        else s_refused = s_refused + 1;  // a gap: the card plays silence until the next sync frame
      }
    }
  }
}

}  // namespace

extern "C" void doom_sound_lock(void) {
  if (s_mu) xSemaphoreTake(s_mu, portMAX_DELAY);
}
extern "C" void doom_sound_unlock(void) {
  if (s_mu) xSemaphoreGive(s_mu);
}

void center_doom_sound_start() {
  ElcChannels *ch = chan_screen();
  if (!ch) return;
  if (!s_mu) s_mu = xSemaphoreCreateMutex();
  if (!s_added) s_added = ch->addService(&s_source);
  if (!s_mu || !s_added ||
      (!s_task && xTaskCreatePinnedToCoreWithCaps(task, "doom snd", kTaskStack, nullptr, kTaskPrio, &s_task, tskNO_AFFINITY,
                                                  MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT) != pdPASS)) {
    Serial.println("[doom] no sound: out of memory");
    return;
  }
  s_sent = s_refused = 0;
  s_source.stream.want(true, ELC_STREAM_16K, 1, 100);  // priority 1: over the music, without turning it down
  s_on = true;
  xTaskNotifyGive(s_task);
}

void center_doom_sound_stop() {
  s_on = false;
  s_source.stream.want(false);
  doom_sound_silence();
}

void center_doom_sound_describe(char *out, size_t n) {
  snprintf(out, n, "sound %s, %d effects, %u played, %u frames sent, %u not", !s_on ? "off" : s_source.stream.open() ? "on" : "waiting for the audio card",
           doom_sound_cached(), doom_sound_started(), (unsigned)s_sent, (unsigned)s_refused);
}

#endif
