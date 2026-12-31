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
std::atomic<bool> gProbing{false};  // bench pull probe: the pins are not in their run mode

bool lineHigh(int8_t pin) { return pin >= 0 && digitalRead(pin) == HIGH; }

// Lines of an absent module are fed as idle (released) levels: the engine keeps the configured
// kind, so the bench injection runs the full logic, while open pins never reach it.
Levels readPins() {
  Levels l;
  const bool probing = gProbing.load(std::memory_order_acquire);
  const bool live = gActive != Kind::None && !probing;
  const bool idle = gPins.activeLow;
  l.a = live ? lineHigh(gPins.a) : idle;
  l.b = live ? lineHigh(gPins.b) : idle;
  l.key = live ? lineHigh(gPins.key) : idle;
  l.power = gPins.power >= 0 && !probing ? lineHigh(gPins.power) : gPins.powerActiveLow;
  return l;
}

LineProbe probePin(int8_t pin) {
  if (pin < 0) return LineProbe::Open;
  pinMode(pin, INPUT_PULLDOWN);
  delayMicroseconds(200);
  const bool down = digitalRead(pin) == HIGH;
  pinMode(pin, INPUT_PULLUP);
  delayMicroseconds(200);
  const bool up = digitalRead(pin) == HIGH;
  pinMode(pin, INPUT);  // plain input: the module has its own pull-ups and filtering
  return probeLine(down, up);
}

#if VOXONE_BENCH_PROVISIONING
// Bench watch (VXIN1 watch): written by the input task only while gWatchState == 1.
Watch gWatch;
std::atomic<uint8_t> gWatchState{0};  // 0 idle, 1 running, 2 result ready
uint32_t gWatchStart = 0, gWatchEnd = 0, gLastEdge[4] = {};
uint8_t gWatchPrev = 0, gWatchAb = 0;
uint32_t gWatchAbSince = 0;

uint8_t rawBits() {
  return static_cast<uint8_t>((lineHigh(gPins.a) ? 1 : 0) | (lineHigh(gPins.b) ? 2 : 0) |
                              (lineHigh(gPins.key) ? 4 : 0) | (lineHigh(gPins.power) ? 8 : 0));
}
uint8_t abState(uint8_t bits) { return static_cast<uint8_t>(((bits & 1) << 1) | ((bits >> 1) & 1)); }

void watchSample(uint32_t now) {
  const uint8_t bits = rawBits();
  const uint32_t t = now - gWatchStart;
  ++gWatch.samples;
  const uint8_t diff = bits ^ gWatchPrev;
  for (uint8_t line = 0; line < 4; ++line) {
    if ((diff & (1u << line)) == 0) continue;
    if (gWatch.transitions[line] > 0) {
      const uint32_t run = t - gLastEdge[line];
      if (gWatch.shortestRunMs[line] == 0 || run < gWatch.shortestRunMs[line]) gWatch.shortestRunMs[line] = run;
    }
    gLastEdge[line] = t;
    ++gWatch.transitions[line];
    if (gWatch.edgeCount < Watch::kMaxEdges)
      gWatch.edges[gWatch.edgeCount++] = Edge{t, line, static_cast<uint8_t>((bits >> line) & 1)};
  }
  const uint8_t ab = abState(bits);
  if (ab != gWatchAb) {
    gWatch.stateMs[gWatchAb] += now - gWatchAbSince;
    gWatchAb = ab;
    gWatchAbSince = now;
  }
  gWatchPrev = bits;
  if (static_cast<int32_t>(now - gWatchEnd) >= 0) {
    gWatch.stateMs[gWatchAb] += now - gWatchAbSince;
    gWatch.endLevels = bits;
    const EngineStats st = gEngine->stats();
    gWatch.eventsAfter = st.events;
    gWatch.invalidAfter = st.invalid;
    gWatchState.store(2, std::memory_order_release);
  }
}
#endif

void inputTask(void*) {
  TickType_t wake = xTaskGetTickCount();
  for (;;) {
    vTaskDelayUntil(&wake, 1);
#if VOXONE_BENCH_PROVISIONING
    if (gWatchState.load(std::memory_order_acquire) == 1) watchSample(millis());
#endif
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
    gProbe.a = probePin(pins.a);
    gProbe.b = probePin(pins.b);
    gProbe.key = probePin(pins.key);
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

#if VOXONE_BENCH_PROVISIONING
namespace {
PullRead readPulls(int8_t pin, uint8_t runMode) {
  PullRead r;
  if (pin < 0) return r;
  const uint8_t modes[3] = {INPUT_PULLDOWN, INPUT_PULLUP, INPUT};
  uint8_t* out[3] = {&r.down, &r.up, &r.plain};
  for (int m = 0; m < 3; ++m) {
    pinMode(pin, modes[m]);
    delayMicroseconds(300);
    for (uint8_t i = 0; i < kPullSamples; ++i) {
      if (digitalRead(pin) == HIGH) ++*out[m];
      delayMicroseconds(50);
    }
  }
  pinMode(pin, runMode);
  return r;
}
}  // namespace

PinMatrix pullMatrix() {
  PinMatrix m;
  gProbing.store(true, std::memory_order_release);
  delay(2);  // the sampling task sees idle lines from now on
  m.a = readPulls(gPins.a, INPUT);
  m.b = readPulls(gPins.b, INPUT);
  m.key = readPulls(gPins.key, INPUT);
  m.power = readPulls(gPins.power, gPins.powerPullup ? INPUT_PULLUP : INPUT);
  delay(2);
  gProbing.store(false, std::memory_order_release);
  return m;
}

bool watchStart(uint32_t ms) {
  if (gEngine == nullptr || gWatchState.load(std::memory_order_acquire) != 0 ||
      gInjecting.load(std::memory_order_acquire))
    return false;
  gWatch = Watch{};
  const uint32_t now = millis();
  gWatch.durationMs = ms;
  gWatchStart = now;
  gWatchEnd = now + ms;
  gWatchPrev = rawBits();
  gWatch.startLevels = gWatchPrev;
  gWatchAb = abState(gWatchPrev);
  gWatchAbSince = now;
  for (uint32_t& e : gLastEdge) e = 0;
  const EngineStats st = gEngine->stats();
  gWatch.eventsBefore = st.events;
  gWatch.invalidBefore = st.invalid;
  gWatchState.store(1, std::memory_order_release);
  return true;
}

bool watchRunning() { return gWatchState.load(std::memory_order_acquire) == 1; }

bool watchTakeResult(Watch& out) {
  if (gWatchState.load(std::memory_order_acquire) != 2) return false;
  out = gWatch;
  gWatchState.store(0, std::memory_order_release);
  return true;
}
#endif

}  // namespace voxone::input::esp
