#include "input/input_esp.h"

#include <Arduino.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

#include <atomic>

namespace voxone::input::esp {

namespace {

constexpr uint32_t kStack = 3072;
constexpr UBaseType_t kPriority = 3;  // above loopTask (1) and http (1); 1 ms of work per tick at most

LocalInputPins gPins{};
Kind gRequested = Kind::None;
Kind gActive = Kind::None;
ProbeResult gProbe;
InputEngine* gEngine = nullptr;
TaskHandle_t gTask = nullptr;

Script* gScript = nullptr;  // filled by the loop while gInjecting is false
std::atomic<bool> gInjecting{false};
std::atomic<uint32_t> gInjected{0};

bool lineHigh(int8_t pin) { return pin >= 0 && digitalRead(pin) == HIGH; }

// Lines of an absent module are fed as idle (released) levels: the engine keeps the configured
// kind, so the bench injection runs the full logic, while open pins never reach it.
Levels readPins() {
  Levels l;
  const bool live = gActive != Kind::None;
  const bool idle = gPins.activeLow;
  l.a = live ? lineHigh(gPins.a) : idle;
  l.b = live ? lineHigh(gPins.b) : idle;
  l.key = live ? lineHigh(gPins.key) : idle;
  l.power = gPins.power >= 0 ? lineHigh(gPins.power) : gPins.powerActiveLow;
  return l;
}

bool probeLine(int8_t pin) {
  if (pin < 0) return false;
  pinMode(pin, INPUT_PULLDOWN);
  delayMicroseconds(200);
  const bool high = digitalRead(pin) == HIGH;
  pinMode(pin, INPUT);  // plain input: the module has its own pull-ups and filtering
  return high;
}

void inputTask(void*) {
  TickType_t wake = xTaskGetTickCount();
  for (;;) {
    vTaskDelayUntil(&wake, 1);
    if (gInjecting.load(std::memory_order_acquire)) {
      const Script& s = *gScript;
      for (size_t i = 0; i < s.size(); ++i) {
        for (uint16_t m = 0; m < s.at(i).ms; ++m) {
          gEngine->sample(s.at(i).levels, millis());
          vTaskDelayUntil(&wake, 1);
        }
      }
      gInjected.fetch_add(1, std::memory_order_relaxed);
      gInjecting.store(false, std::memory_order_release);
      continue;
    }
    gEngine->sample(readPins(), millis());
  }
}

}  // namespace

bool start(const LocalInputPins& pins, Kind kind) {
  if (gTask != nullptr) return true;
  gPins = pins;
  gRequested = kind;
  if (kind != Kind::None && pins.activeLow) {
    gProbe.a = probeLine(pins.a);
    gProbe.b = probeLine(pins.b);
    gProbe.key = probeLine(pins.key);
  }
  if (pins.power >= 0) {
    pinMode(pins.power, pins.powerPullup ? INPUT_PULLUP : INPUT);
    delayMicroseconds(200);
    gProbe.power = (digitalRead(pins.power) == HIGH) == pins.powerActiveLow;
  }
  gActive = (kind != Kind::None && (gProbe.present() || !pins.activeLow)) ? kind : Kind::None;

  EngineConfig cfg;
  cfg.kind = kind;
  cfg.reverse = pins.encoderReverse;
  cfg.restBoth = pins.encoderRestBoth;
  cfg.activeLow = pins.activeLow;
  cfg.powerActiveLow = pins.powerActiveLow;
  cfg.power = pins.power >= 0;
  static InputEngine engine(cfg);
  static Script script(cfg);
  gEngine = &engine;
  gScript = &script;
  engine.begin(readPins(), millis());
  return xTaskCreatePinnedToCore(inputTask, "input", kStack, nullptr, kPriority, &gTask, 1) == pdPASS;
}

bool running() { return gTask != nullptr; }
InputEngine* engine() { return gEngine; }
const ProbeResult& probe() { return gProbe; }
Kind requestedKind() { return gRequested; }
Kind activeKind() { return gActive; }

bool inject(const Script& s) {
  if (gEngine == nullptr || gInjecting.load(std::memory_order_acquire)) return false;
  *gScript = s;
  gInjecting.store(true, std::memory_order_release);
  return true;
}

bool injecting() { return gInjecting.load(std::memory_order_acquire); }
uint32_t injected() { return gInjected.load(std::memory_order_relaxed); }

}  // namespace voxone::input::esp
