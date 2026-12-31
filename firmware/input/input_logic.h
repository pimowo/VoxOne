// Local input logic (VOX-GEN2-21, M5b): EC11 quadrature, debounce, the click/double/long
// recognizer shared by KEY and POWER, Buttons3 (A = left, B = right, KEY) and the bounded event
// queue to UI Core. Pure logic, host-tested with an injected clock (test/test_input); the device
// adapter (input_esp.cpp) only samples the pins every millisecond and calls InputEngine::sample.
//
// Independent of UI Core: it reports physical gestures; their meaning on a screen is UI Core's
// gesture table (UX_CONTRACT §3). Direction comes from the board (reverse), never from the UI.
#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>

namespace voxone::input {

enum class Event : uint8_t { Left, Right, KeyClick, KeyDouble, KeyLong, PowerClick, PowerDouble, PowerLong };
const char* eventId(Event e);

struct TimedEvent {
  Event event;
  uint32_t ms;
};

// Electrical levels of the four lines (true = high), as read from the pins.
struct Levels {
  bool a = true;
  bool b = true;
  bool key = true;
  bool power = true;
};

// EC11 quadrature: one event per detent. Every valid Gray-code transition moves a counter by one
// quarter step; an event is reported only when the lines come back to a rest state with the
// counter at least two quarter steps away from it, so contact bounce (a transition and its way
// back) cancels and a half turn returned is no event. A jump over two states (a sample missed on a
// very fast turn) is counted as invalid and ignored.
class Quadrature {
 public:
  // restBoth: the encoder rests on both 00 and 11 (two transitions per detent); default EC11
  // variant rests on 11 only (four transitions per detent, pull-ups idle high).
  explicit Quadrature(bool reverse = false, bool restBoth = false) : reverse_(reverse), restBoth_(restBoth) {}
  int feed(bool a, bool b);  // -1 left, +1 right, 0 nothing
  void reset(bool a, bool b);
  uint32_t invalid() const { return invalid_; }

 private:
  bool reverse_;
  bool restBoth_;
  uint8_t prev_ = 3;
  int8_t acc_ = 0;
  uint32_t invalid_ = 0;
};

// A level is accepted after it stayed unchanged for `ms`.
class Debounce {
 public:
  explicit Debounce(uint32_t ms = 20) : ms_(ms) {}
  bool feed(bool raw, uint32_t nowMs);  // true when the stable level changed
  bool stable() const { return stable_; }
  void reset(bool level, uint32_t nowMs);

 private:
  uint32_t ms_;
  bool stable_ = false;
  bool candidate_ = false;
  uint32_t since_ = 0;
};

enum class Gesture : uint8_t { None, Click, Double, Long };

struct GestureConfig {
  uint32_t longMs;
  uint32_t doubleMs;
};
constexpr GestureConfig kKeyGestures{500, 300};     // UXD-043 start values
constexpr GestureConfig kPowerGestures{3000, 400};  // UXD-043 start values

// Click / double / long on a debounced "pressed" signal. A long press fires once, while held,
// and its release gives nothing. A release waits for a second click only when a double has an
// action on the current screen (doubleHasAction); otherwise the click is reported at once.
// A second press held to the long time reports the waiting click, then the long press.
class GestureRecognizer {
 public:
  explicit GestureRecognizer(GestureConfig cfg) : cfg_(cfg) {}
  // Returns the number of gestures written to out (0..2).
  int update(bool pressed, uint32_t nowMs, bool doubleHasAction, Gesture out[2]);
  void reset();  // drops a waiting click and the press in progress (it must be released first)

 private:
  GestureConfig cfg_;
  bool down_ = false;
  bool second_ = false;      // the press in progress is the second of a possible double
  bool longFired_ = false;
  bool clickWaiting_ = false;
  bool ignoreHeld_ = false;  // after reset(): the press in progress is ignored until released
  uint32_t pressMs_ = 0;
  uint32_t releaseMs_ = 0;
};

// Single-producer single-consumer ring: the input task pushes, the UI loop pops. Bounded; when
// full the event is dropped and counted (the UI reports it), never blocking the producer.
class EventQueue {
 public:
  static constexpr size_t kCapacity = 32;
  bool push(const TimedEvent& e);
  bool pop(TimedEvent& e);
  uint32_t dropped() const { return dropped_.load(std::memory_order_relaxed); }

 private:
  TimedEvent ring_[kCapacity] = {};
  std::atomic<uint32_t> head_{0};  // next write (producer)
  std::atomic<uint32_t> tail_{0};  // next read (consumer)
  std::atomic<uint32_t> dropped_{0};
};

enum class Kind : uint8_t { None, Ec11, Buttons3 };
const char* kindId(Kind k);

// Presence probe of one A/B/KEY line at start (G2-INPUT-L0): the pin is read once with the
// internal pull-down and once with the internal pull-up. A line held by the module (its external
// pull-up, or a contact closed to GND, e.g. an EC11 resting with one contact closed) reads the same
// both times; an open line follows the internal pull. The level itself says nothing about presence.
enum class LineProbe : uint8_t { Open, High, Low };
LineProbe probeLine(bool readWithPullDown, bool readWithPullUp);
const char* lineProbeId(LineProbe p);
// The module counts as present when all three lines are held; otherwise A/B/KEY are not read
// (open lines would give phantom turns and presses) and only POWER works.
bool modulePresent(LineProbe a, LineProbe b, LineProbe key);

struct EngineConfig {
  Kind kind = Kind::None;
  bool reverse = false;           // board: swap the encoder direction (A/B wiring)
  bool restBoth = false;          // board: encoder with two transitions per detent
  bool activeLow = true;          // A/B/KEY: NO contact to GND, pull-up (HARDWARE_TARGETS)
  bool powerActiveLow = true;     // POWER: NO contact to GND
  bool power = true;              // POWER line present
  uint32_t keyDebounceMs = 20;    // KEY / Buttons3 A,B
  uint32_t powerDebounceMs = 50;  // UXD-043
  GestureConfig key = kKeyGestures;
  GestureConfig powerGestures = kPowerGestures;
  uint32_t repeatDelayMs = 400;   // Buttons3: held A/B repeats (adaptive volume step applies)
  uint32_t repeatMs = 100;
  uint32_t wakeGuardMs = 300;     // POWER after standby entry: ignored until released this long
};

struct EngineStats {
  uint32_t events = 0;
  uint32_t invalid = 0;   // quadrature jumps
  uint32_t masked = 0;    // gestures ignored by the power-only mask / wake guard
};

// The whole local input: fed with the raw levels every sample (1 ms on the device), emits events
// to the queue. The UI sets which doubles have an action and the power-only mode (standby,
// display NONE); both are atomics because the producer runs in another task.
class InputEngine {
 public:
  explicit InputEngine(const EngineConfig& cfg);
  void begin(const Levels& idle, uint32_t nowMs);
  void sample(const Levels& raw, uint32_t nowMs);
  EventQueue& queue() { return queue_; }
  const EngineConfig& config() const { return cfg_; }
  EngineStats stats() const;

  void setDoubleActions(bool key, bool power) {
    keyDouble_.store(key, std::memory_order_relaxed);
    powerDouble_.store(power, std::memory_order_relaxed);
  }
  // POWER only (SOFT_STANDBY, display NONE): every other line is ignored and its state dropped.
  void setPowerOnly(bool on) { powerOnly_.store(on, std::memory_order_relaxed); }
  // Standby entry with POWER still held: no gesture until POWER was released for wakeGuardMs.
  void armWakeGuard() { guardRequest_.store(true, std::memory_order_relaxed); }

 private:
  void emit(Event e, uint32_t nowMs);
  void gestures(const Gesture* g, int n, Event click, Event dbl, Event lng, uint32_t nowMs, bool power);

  EngineConfig cfg_;
  Quadrature quad_;
  Debounce keyDb_, aDb_, bDb_, powerDb_;
  GestureRecognizer keyG_, powerG_;
  EventQueue queue_;
  std::atomic<bool> keyDouble_{false}, powerDouble_{false}, powerOnly_{false}, guardRequest_{false};
  bool guard_ = false;
  uint32_t guardReleasedMs_ = 0;
  bool guardReleased_ = false;
  bool wasPowerOnly_ = false;
  int repeatDir_ = 0;
  uint32_t repeatNextMs_ = 0;
  std::atomic<uint32_t> events_{0}, masked_{0};
};

// Synthetic signals for host tests and the bench injection (VXIN1): sequences of raw levels with
// durations, contact bounce included, fed through the same InputEngine as the pins.
struct Step {
  Levels levels;
  uint16_t ms;
};
class Script {
 public:
  static constexpr size_t kMax = 256;
  explicit Script(const EngineConfig& cfg) : cfg_(cfg) {}
  void hold(uint16_t ms);                                        // idle lines
  bool detents(int count, int dir, uint16_t msPerStep = 3, bool bounce = true);
  bool press(char line, uint16_t holdMs, bool bounce = true);    // line: 'k' KEY, 'p' POWER, 'a', 'b'
  size_t size() const { return n_; }
  const Step& at(size_t i) const { return steps_[i]; }
  void clear() { n_ = 0; }

 private:
  bool add(const Levels& l, uint16_t ms);
  Levels idle() const;
  EngineConfig cfg_;
  Step steps_[kMax] = {};
  size_t n_ = 0;
  uint8_t q_ = 0;  // encoder position in the Gray sequence (0 = rest 11)
};

}  // namespace voxone::input
