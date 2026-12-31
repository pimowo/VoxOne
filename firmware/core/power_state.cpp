#include "core/power_state.h"

namespace voxone::core {

const char* powerModeId(PowerMode m) { return m == PowerMode::Standby ? "standby" : "on"; }

const char* powerCauseId(PowerCause c) {
  switch (c) {
    case PowerCause::None:
      return "none";
    case PowerCause::Button:
      return "button";
    case PowerCause::Api:
      return "api";
    case PowerCause::Play:
      return "play";
  }
  return "?";
}

bool PowerState::enter(PowerCause why, uint32_t nowMs) {
  if (mode_ == PowerMode::Standby) return false;
  cause_ = why;  // the hooks log it
  if (hooks_.enter) hooks_.enter(nowMs);
  mode_ = PowerMode::Standby;
  sinceMs_ = nowMs;
  ++entries_;
  return true;
}

bool PowerState::wake(PowerCause why, uint32_t nowMs) {
  if (mode_ == PowerMode::On) return false;
  mode_ = PowerMode::On;
  cause_ = why;
  if (hooks_.wake) hooks_.wake(nowMs);
  sinceMs_ = nowMs;
  ++wakes_;
  return true;
}

}  // namespace voxone::core
