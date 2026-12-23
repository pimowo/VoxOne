#ifndef VOXONE_BUTTON_HANDLER_H
#define VOXONE_BUTTON_HANDLER_H

#include <stdint.h>

namespace voxone {
namespace power {

enum class ButtonEvent : uint8_t {
  BUTTON_NONE,
  BUTTON_CLICK,
  BUTTON_DOUBLE_CLICK,
  BUTTON_LONG_PRESS,
};

class ButtonHandler {
 public:
  static constexpr uint32_t kDebounceMs = 50;
  static constexpr uint32_t kClickMaximumMs = 400;
  static constexpr uint32_t kDoubleClickIntervalMs = 400;
  static constexpr uint32_t kLongPressMs = 3000;

  void reset(bool pressed, uint32_t nowMs);
  ButtonEvent update(bool pressed, uint32_t nowMs);

 private:
  bool candidatePressed_ = false;
  bool stablePressed_ = false;
  bool longPressReported_ = false;
  bool clickPending_ = false;
  bool secondClickEligible_ = false;
  uint32_t candidateSinceMs_ = 0;
  uint32_t pressStartedMs_ = 0;
  uint32_t firstClickReleasedMs_ = 0;
};

// Standby has a separate wake gesture so the press that requested shutdown,
// a delayed click, or a brief low pulse cannot immediately wake the unit.
class StandbyWakeGuard {
 public:
  static constexpr uint32_t kReleasedMs = 300;
  static constexpr uint32_t kPressedMs = 180;

  void reset(uint32_t nowMs) {
    armed_ = false;
    pressed_ = false;
    sinceMs_ = nowMs;
  }

  bool update(bool pressed, uint32_t nowMs) {
    if (!armed_) {
      if (pressed) sinceMs_ = nowMs;
      else if (nowMs - sinceMs_ >= kReleasedMs) {
        armed_ = true;
        sinceMs_ = nowMs;
      }
      return false;
    }
    if (pressed != pressed_) {
      pressed_ = pressed;
      sinceMs_ = nowMs;
    }
    if (pressed_ && nowMs - sinceMs_ >= kPressedMs) {
      armed_ = false;
      return true;
    }
    return false;
  }

 private:
  bool armed_ = false;
  bool pressed_ = false;
  uint32_t sinceMs_ = 0;
};

}  // namespace power
}  // namespace voxone

#endif
