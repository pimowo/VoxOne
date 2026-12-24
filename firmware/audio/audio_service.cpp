#include "audio/audio_service.h"

#include <Arduino.h>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>
#include <freertos/semphr.h>
#include <freertos/task.h>

#include <atomic>
#include <cstdio>
#include <cstring>
#include <utility>

#include "audio/audioi2s_backend.h"

namespace voxone::audio {

namespace {

enum class CmdKind : uint8_t { Play, Stop, Volume };

struct Cmd {
  CmdKind kind;
  int volume;
  char url[kUrlMax + 1];
};

AudioI2sBackend gBackend;
Engine* gEngine = nullptr;
QueueHandle_t gQueue = nullptr;
SemaphoreHandle_t gSnapLock = nullptr;
TaskHandle_t gTask = nullptr;
Snapshot gSnap;
ServiceConfig gCfg;
std::function<bool()> gNetworkUp;
Printer gPrint = nullptr;
std::atomic<uint32_t> gAudioStackFree{0};

void print(const char* line) {
  if (gPrint == nullptr) return;
  char buf[224];
  std::snprintf(buf, sizeof(buf), "AUDIO %s", line);
  gPrint(buf);
}

void publish() {
  xSemaphoreTake(gSnapLock, portMAX_DELAY);
  gSnap = gEngine->snapshot();
  xSemaphoreGive(gSnapLock);
}

void task(void*) {
  uint32_t lastTick = millis();
  uint32_t lastErrorSeq = 0;
  Cmd c;
  for (;;) {
    while (xQueueReceive(gQueue, &c, 0) == pdTRUE) {
      switch (c.kind) {
        case CmdKind::Play:
          gEngine->play(c.url, millis());
          break;
        case CmdKind::Stop:
          gEngine->stop();
          break;
        case CmdKind::Volume:
          gEngine->setVolume(c.volume);
          break;
      }
      std::memset(c.url, 0, sizeof(c.url));
      publish();
    }
    gBackend.loop();
    const uint32_t now = millis();
    if (now - lastTick >= gCfg.tickMs) {
      lastTick = now;
      gEngine->tick(now);
      publish();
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

bool send(const Cmd& c) { return gQueue != nullptr && xQueueSend(gQueue, &c, 0) == pdTRUE; }

}  // namespace

bool begin(const I2sOut& pins, const ServiceConfig& cfg, std::function<bool()> networkUp, Printer printer) {
  if (gTask != nullptr) return false;
  gCfg = cfg;
  gNetworkUp = std::move(networkUp);
  gPrint = printer;
  if (!gBackend.begin(pins, cfg.audioTaskCore)) return false;
  static Engine engine(gBackend, cfg.watchdog, [] { return gNetworkUp && gNetworkUp(); }, print);
  gEngine = &engine;
  engine.setVolume(cfg.initialVolume);
  gSnap = engine.snapshot();
  gSnapLock = xSemaphoreCreateMutex();
  gQueue = xQueueCreate(4, sizeof(Cmd));
  if (gSnapLock == nullptr || gQueue == nullptr) return false;
  gAudioStackFree = gBackend.audioTaskStackFree();
  return xTaskCreatePinnedToCore(task, "audioCtl", cfg.controlStackBytes, nullptr, cfg.controlPriority, &gTask,
                                 cfg.controlTaskCore) == pdPASS;
}

bool started() { return gTask != nullptr; }

Error requestPlay(const char* url) {
  if (!validUrl(url)) return Error::BadUrl;
  if (!gNetworkUp || !gNetworkUp()) return Error::NoNetwork;
  Cmd c{};
  c.kind = CmdKind::Play;
  std::snprintf(c.url, sizeof(c.url), "%s", url);
  const bool ok = send(c);
  std::memset(c.url, 0, sizeof(c.url));
  return ok ? Error::None : Error::Busy;
}

Error requestStop() {
  Cmd c{};
  c.kind = CmdKind::Stop;
  return send(c) ? Error::None : Error::Busy;
}

Error requestVolume(int percent) {
  if (percent < 0 || percent > 100) return Error::BadVolume;
  Cmd c{};
  c.kind = CmdKind::Volume;
  c.volume = percent;
  return send(c) ? Error::None : Error::Busy;
}

Snapshot snapshot() {
  if (gSnapLock == nullptr) return Snapshot{};
  xSemaphoreTake(gSnapLock, portMAX_DELAY);
  Snapshot s = gSnap;
  xSemaphoreGive(gSnapLock);
  return s;
}

uint32_t audioTaskStackFree() { return gAudioStackFree; }

uint32_t controlTaskStackFree() { return gTask ? uxTaskGetStackHighWaterMark(gTask) : 0; }

}  // namespace voxone::audio
