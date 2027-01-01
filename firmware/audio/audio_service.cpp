#include "audio/audio_service.h"

#include <Arduino.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

#include <atomic>
#include <cstdio>
#include <cstring>
#include <utility>

#include "audio/audio_control.h"
#include "audio/audioi2s_backend.h"

namespace voxone::audio {

namespace {

AudioI2sBackend gBackend;
Controller* gCtl = nullptr;
TaskHandle_t gTask = nullptr;
ServiceConfig gCfg;
std::function<bool()> gNetworkUp;
Printer gPrint = nullptr;
std::atomic<uint32_t> gAudioStackFree{0};
std::atomic<uint32_t> gTickGapMax{0};

void print(const char* line) {
  if (gPrint == nullptr) return;
  char buf[224];
  std::snprintf(buf, sizeof(buf), "AUDIO %s", line);
  gPrint(buf);
}

void task(void*) {
  uint32_t lastTick = millis();
  uint32_t lastErrorSeq = 0;
  for (;;) {
    gCtl->step(millis(), false);  // requests first: a new PLAY replaces the session at once
    gBackend.loop();
    const uint32_t now = millis();
    if (now - lastTick >= gCfg.tickMs) {
      const uint32_t gap = now - lastTick;
      if (gap > gTickGapMax.load(std::memory_order_relaxed)) gTickGapMax.store(gap, std::memory_order_relaxed);
      lastTick = now;
      gCtl->step(now, true);
      gAudioStackFree = gBackend.audioTaskStackFree();
      char err[96];
      const uint32_t seq = gBackend.lastLibraryError(err, sizeof(err));
      if (seq != lastErrorSeq) {
        lastErrorSeq = seq;
        char line[128];
        std::snprintf(line, sizeof(line), "event=library_error text=\"%s\"", err);
        print(line);
      }
    }
    vTaskDelay(1);
  }
}

}  // namespace

bool begin(const I2sOut& pins, const ServiceConfig& cfg, std::function<bool()> networkUp, Printer printer) {
  if (gTask != nullptr) return false;
  gCfg = cfg;
  gNetworkUp = std::move(networkUp);
  gPrint = printer;
  if (!gBackend.begin(pins, cfg.audioTaskCore)) return false;
  static Engine engine(gBackend, cfg.watchdog, [] { return gNetworkUp && gNetworkUp(); }, print);
  engine.setVolume(cfg.initialVolume);
  static Controller ctl(engine);
  gCtl = &ctl;
  gAudioStackFree = gBackend.audioTaskStackFree();
  return xTaskCreatePinnedToCore(task, "audioCtl", cfg.controlStackBytes, nullptr, cfg.controlPriority, &gTask,
                                 cfg.controlTaskCore) == pdPASS;
}

bool started() { return gTask != nullptr; }

Error requestPlay(const char* url, uint32_t tag, uint32_t* ticket, PlayKind kind) {
  return gCtl ? gCtl->requestPlay(url, tag, ticket, kind) : Error::Busy;
}

Error requestStop(uint32_t* ticket) { return gCtl ? gCtl->requestStop(ticket) : Error::Busy; }

Error requestLevel(int percent, bool transition, uint32_t* ticket) {
  return gCtl ? gCtl->requestLevel(percent, transition, ticket) : Error::Busy;
}

Snapshot snapshot() { return gCtl ? gCtl->snapshot() : Snapshot{}; }

uint32_t audioTaskStackFree() { return gAudioStackFree; }

uint32_t controlTaskStackFree() { return gTask ? uxTaskGetStackHighWaterMark(gTask) : 0; }

uint32_t takeTickGapMaxMs() { return gTickGapMax.exchange(0); }

}  // namespace voxone::audio
