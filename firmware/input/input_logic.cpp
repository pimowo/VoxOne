#include "input/input_logic.h"

namespace voxone::input {

const char* eventId(Event e) {
  switch (e) {
    case Event::Left:
      return "left";
    case Event::Right:
      return "right";
    case Event::KeyClick:
      return "click";
    case Event::KeyDouble:
      return "double";
    case Event::KeyLong:
      return "long";
    case Event::PowerClick:
      return "pclick";
    case Event::PowerDouble:
      return "pdouble";
    case Event::PowerLong:
      return "plong";
  }
  return "?";
}

const char* kindId(Kind k) {
  switch (k) {
    case Kind::None:
      return "none";
    case Kind::Ec11:
      return "ec11";
    case Kind::Buttons3:
      return "buttons3";
  }
  return "?";
}

LineProbe probeLine(bool readWithPullDown, bool readWithPullUp) {
  if (readWithPullDown != readWithPullUp) return LineProbe::Open;
  return readWithPullUp ? LineProbe::High : LineProbe::Low;
}

const char* lineProbeId(LineProbe p) {
  switch (p) {
    case LineProbe::Open:
      return "open";
    case LineProbe::High:
      return "high";
    case LineProbe::Low:
      return "low";
  }
  return "?";
}

bool modulePresent(LineProbe a, LineProbe b, LineProbe key) {
  return a != LineProbe::Open && b != LineProbe::Open && key != LineProbe::Open;
}

// ---- Quadrature ----
// State = A<<1 | B. Rotation "right" walks 11 -> 01 -> 00 -> 10 -> 11 (A leads).
namespace {
constexpr int8_t kDelta[16] = {
    // cur:  00  01  10  11      prev
    0, -1, +1, 2,   // 00
    +1, 0, 2, -1,   // 01
    -1, 2, 0, +1,   // 10
    2, +1, -1, 0,   // 11
};  // 2 = invalid (both lines changed)
}  // namespace

void Quadrature::reset(bool a, bool b) {
  prev_ = static_cast<uint8_t>((a ? 2 : 0) | (b ? 1 : 0));
  acc_ = 0;
}

int Quadrature::feed(bool a, bool b) {
  const uint8_t cur = static_cast<uint8_t>((a ? 2 : 0) | (b ? 1 : 0));
  if (cur == prev_) return 0;
  const int8_t d = kDelta[prev_ * 4 + cur];
  prev_ = cur;
  if (d == 2) {
    ++invalid_;
    return 0;
  }
  if (acc_ > -8 && acc_ < 8) acc_ = static_cast<int8_t>(acc_ + d);
  const bool rest = cur == 3 || (restBoth_ && cur == 0);
  if (!rest) return 0;
  int out = 0;
  if (acc_ >= 2) out = 1;
  if (acc_ <= -2) out = -1;
  acc_ = 0;
  return reverse_ ? -out : out;
}

// ---- Debounce ----
void Debounce::reset(bool level, uint32_t nowMs) {
  stable_ = candidate_ = level;
  since_ = nowMs;
}

bool Debounce::feed(bool raw, uint32_t nowMs) {
  if (raw != candidate_) {
    candidate_ = raw;
    since_ = nowMs;
  }
  if (candidate_ != stable_ && nowMs - since_ >= ms_) {
    stable_ = candidate_;
    return true;
  }
  return false;
}

// ---- GestureRecognizer ----
void GestureRecognizer::reset() {
  clickWaiting_ = false;
  second_ = false;
  if (down_) ignoreHeld_ = true;
}

int GestureRecognizer::update(bool pressed, uint32_t nowMs, bool doubleHasAction, Gesture out[2]) {
  int n = 0;
  if (ignoreHeld_) {
    if (!pressed) {
      ignoreHeld_ = false;
      down_ = false;
    }
    return 0;
  }
  if (pressed && !down_) {
    down_ = true;
    pressMs_ = nowMs;
    longFired_ = false;
    second_ = false;
    if (clickWaiting_) {
      clickWaiting_ = false;
      if (nowMs - releaseMs_ <= cfg_.doubleMs) {
        second_ = true;
      } else {
        out[n++] = Gesture::Click;  // the window passed between two samples
      }
    }
  } else if (pressed && down_) {
    if (!longFired_ && nowMs - pressMs_ >= cfg_.longMs) {
      longFired_ = true;
      if (second_) out[n++] = Gesture::Click;  // the first click of the pair stands alone
      second_ = false;
      out[n++] = Gesture::Long;
    }
  } else if (!pressed && down_) {
    down_ = false;
    if (longFired_) {
      // long already reported: the release gives nothing
    } else if (second_) {
      second_ = false;
      out[n++] = Gesture::Double;
    } else if (doubleHasAction) {
      clickWaiting_ = true;
      releaseMs_ = nowMs;
    } else {
      out[n++] = Gesture::Click;
    }
  } else if (clickWaiting_ && nowMs - releaseMs_ > cfg_.doubleMs) {
    clickWaiting_ = false;
    out[n++] = Gesture::Click;
  }
  return n;
}

// ---- EventQueue ----
bool EventQueue::push(const TimedEvent& e) {
  const uint32_t h = head_.load(std::memory_order_relaxed);
  if (h - tail_.load(std::memory_order_acquire) >= kCapacity) {
    dropped_.fetch_add(1, std::memory_order_relaxed);
    return false;
  }
  ring_[h % kCapacity] = e;
  head_.store(h + 1, std::memory_order_release);
  return true;
}

bool EventQueue::pop(TimedEvent& e) {
  const uint32_t t = tail_.load(std::memory_order_relaxed);
  if (t == head_.load(std::memory_order_acquire)) return false;
  e = ring_[t % kCapacity];
  tail_.store(t + 1, std::memory_order_release);
  return true;
}

// ---- InputEngine ----
InputEngine::InputEngine(const EngineConfig& cfg)
    : cfg_(cfg),
      quad_(cfg.reverse, cfg.restBoth),
      keyDb_(cfg.keyDebounceMs),
      aDb_(cfg.keyDebounceMs),
      bDb_(cfg.keyDebounceMs),
      powerDb_(cfg.powerDebounceMs),
      keyG_(cfg.key),
      powerG_(cfg.powerGestures) {}

void InputEngine::begin(const Levels& idle, uint32_t nowMs) {
  quad_.reset(idle.a, idle.b);
  keyDb_.reset(cfg_.activeLow ? !idle.key : idle.key, nowMs);
  aDb_.reset(cfg_.activeLow ? !idle.a : idle.a, nowMs);
  bDb_.reset(cfg_.activeLow ? !idle.b : idle.b, nowMs);
  powerDb_.reset(cfg_.powerActiveLow ? !idle.power : idle.power, nowMs);
  // a button held at boot is ignored until it is released
  if (keyDb_.stable()) {
    Gesture g[2];
    keyG_.update(true, nowMs, false, g);
    keyG_.reset();
  }
  if (powerDb_.stable()) {
    Gesture g[2];
    powerG_.update(true, nowMs, false, g);
    powerG_.reset();
  }
}

EngineStats InputEngine::stats() const {
  EngineStats s;
  s.events = events_.load(std::memory_order_relaxed);
  s.invalid = quad_.invalid();
  s.masked = masked_.load(std::memory_order_relaxed);
  return s;
}

void InputEngine::emit(Event e, uint32_t nowMs) {
  const bool power = e == Event::PowerClick || e == Event::PowerDouble || e == Event::PowerLong;
  if (!power && powerOnly_.load(std::memory_order_relaxed)) {
    masked_.fetch_add(1, std::memory_order_relaxed);
    return;
  }
  events_.fetch_add(1, std::memory_order_relaxed);
  queue_.push(TimedEvent{e, nowMs});
}

void InputEngine::gestures(const Gesture* g, int n, Event click, Event dbl, Event lng, uint32_t nowMs, bool) {
  for (int i = 0; i < n; ++i) {
    if (g[i] == Gesture::Click) emit(click, nowMs);
    if (g[i] == Gesture::Double) emit(dbl, nowMs);
    if (g[i] == Gesture::Long) emit(lng, nowMs);
  }
}

void InputEngine::sample(const Levels& raw, uint32_t nowMs) {
  Gesture g[2];
  const bool powerOnly = powerOnly_.load(std::memory_order_relaxed);
  if (powerOnly != wasPowerOnly_) {
    // Entering or leaving the power-only mode drops the half-done local gestures: a KEY held
    // across the change is ignored until released, a waiting click is gone.
    keyG_.reset();
    repeatDir_ = 0;
    quad_.reset(raw.a, raw.b);
    wasPowerOnly_ = powerOnly;
  }

  if (cfg_.power) {
    powerDb_.feed(cfg_.powerActiveLow ? !raw.power : raw.power, nowMs);
    if (guardRequest_.exchange(false, std::memory_order_relaxed)) {
      guard_ = true;
      guardReleased_ = false;
      powerG_.reset();
    }
    if (guard_) {
      if (powerDb_.stable()) {
        guardReleased_ = false;
      } else if (!guardReleased_) {
        guardReleased_ = true;
        guardReleasedMs_ = nowMs;
      } else if (nowMs - guardReleasedMs_ >= cfg_.wakeGuardMs) {
        guard_ = false;
      }
      if (guard_) powerG_.update(powerDb_.stable(), nowMs, false, g);  // keeps the held state
    } else {
      const int n = powerG_.update(powerDb_.stable(), nowMs, powerDouble_.load(std::memory_order_relaxed), g);
      gestures(g, n, Event::PowerClick, Event::PowerDouble, Event::PowerLong, nowMs, true);
    }
  }

  if (cfg_.kind == Kind::None) return;
  if (cfg_.kind == Kind::Ec11) {
    const int d = quad_.feed(raw.a, raw.b);
    if (d > 0) emit(Event::Right, nowMs);
    if (d < 0) emit(Event::Left, nowMs);
  } else {
    const bool aEdge = aDb_.feed(cfg_.activeLow ? !raw.a : raw.a, nowMs);
    const bool bEdge = bDb_.feed(cfg_.activeLow ? !raw.b : raw.b, nowMs);
    if (aEdge && aDb_.stable()) {
      emit(Event::Left, nowMs);
      repeatDir_ = -1;
      repeatNextMs_ = nowMs + cfg_.repeatDelayMs;
    }
    if (bEdge && bDb_.stable()) {
      emit(Event::Right, nowMs);
      repeatDir_ = 1;
      repeatNextMs_ = nowMs + cfg_.repeatDelayMs;
    }
    if ((repeatDir_ < 0 && !aDb_.stable()) || (repeatDir_ > 0 && !bDb_.stable())) repeatDir_ = 0;
    if (repeatDir_ != 0 && static_cast<int32_t>(nowMs - repeatNextMs_) >= 0) {
      emit(repeatDir_ < 0 ? Event::Left : Event::Right, nowMs);
      repeatNextMs_ += cfg_.repeatMs;
    }
  }
  keyDb_.feed(cfg_.activeLow ? !raw.key : raw.key, nowMs);
  const int n = keyG_.update(keyDb_.stable(), nowMs, keyDouble_.load(std::memory_order_relaxed), g);
  gestures(g, n, Event::KeyClick, Event::KeyDouble, Event::KeyLong, nowMs, false);
}

// ---- Script ----
Levels Script::idle() const {
  Levels l;
  l.a = l.b = l.key = cfg_.activeLow;
  l.power = cfg_.powerActiveLow;
  if (cfg_.kind == Kind::Ec11) {
    static constexpr uint8_t kSeq[4] = {3, 1, 0, 2};
    const uint8_t s = kSeq[q_ & 3];
    l.a = (s & 2) != 0;
    l.b = (s & 1) != 0;
  }
  return l;
}

bool Script::add(const Levels& l, uint16_t ms) {
  if (n_ >= kMax) return false;
  steps_[n_++] = Step{l, ms};
  return true;
}

void Script::hold(uint16_t ms) { add(idle(), ms); }

bool Script::detents(int count, int dir, uint16_t msPerStep, bool bounce) {
  const int physical = cfg_.reverse ? -dir : dir;
  const int perDetent = cfg_.restBoth ? 2 : 4;
  for (int d = 0; d < count; ++d) {
    for (int s = 0; s < perDetent; ++s) {
      const Levels before = idle();
      q_ = static_cast<uint8_t>((q_ + (physical > 0 ? 1 : 3)) & 3);
      const Levels after = idle();
      if (bounce && !add(after, 1)) return false;
      if (bounce && !add(before, 1)) return false;
      if (!add(after, msPerStep)) return false;
    }
  }
  return true;
}

bool Script::press(char line, uint16_t holdMs, bool bounce) {
  Levels down = idle();
  switch (line) {
    case 'k':
      down.key = !cfg_.activeLow;
      break;
    case 'a':
      down.a = !cfg_.activeLow;
      break;
    case 'b':
      down.b = !cfg_.activeLow;
      break;
    case 'p':
      down.power = !cfg_.powerActiveLow;
      break;
    default:
      return false;
  }
  const Levels up = idle();
  if (bounce && !(add(down, 1) && add(up, 1) && add(down, 2) && add(up, 1))) return false;
  if (!add(down, holdMs)) return false;
  if (bounce && !(add(up, 1) && add(down, 1))) return false;
  return add(up, 1);
}

}  // namespace voxone::input
