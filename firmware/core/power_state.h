// SOFT_STANDBY state (VOX-GEN2-21, M5b; UX_CONTRACT §9). One owner of "on / standby" for the
// local POWER, the UI and the API: entering stops the audio and saves the last volume (owner's
// hook), waking restores the level rule without autoplay. The display side (goodbye, panel and
// backlight off, full redraw on wake) follows this state in the UI loop.
// Not thread-safe: called under the API lock, like the other CORE services.
#pragma once

#include <cstdint>
#include <functional>

namespace voxone::core {

enum class PowerMode : uint8_t { On, Standby };
const char* powerModeId(PowerMode m);

// Why the state changed (console log, API).
enum class PowerCause : uint8_t { None, Button, Api, Play };
const char* powerCauseId(PowerCause c);

class PowerState {
 public:
  struct Hooks {
    std::function<void(uint32_t nowMs)> enter;  // stop audio, save last volume, MUTE off
    std::function<void(uint32_t nowMs)> wake;   // level rule (start / last), MUTE off, no autoplay
  };
  explicit PowerState(Hooks h = {}) : hooks_(std::move(h)) {}
  void setHooks(Hooks h) { hooks_ = std::move(h); }

  PowerMode mode() const { return mode_; }
  bool standby() const { return mode_ == PowerMode::Standby; }
  bool enter(PowerCause why, uint32_t nowMs);  // false: already in standby
  bool wake(PowerCause why, uint32_t nowMs);   // false: already on
  uint32_t entries() const { return entries_; }
  uint32_t wakes() const { return wakes_; }
  PowerCause lastCause() const { return cause_; }
  uint32_t sinceMs() const { return sinceMs_; }

 private:
  Hooks hooks_;
  PowerMode mode_ = PowerMode::On;
  PowerCause cause_ = PowerCause::None;
  uint32_t entries_ = 0;
  uint32_t wakes_ = 0;
  uint32_t sinceMs_ = 0;
};

}  // namespace voxone::core
