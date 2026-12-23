#ifndef VOXONE_POWER_MANAGER_H
#define VOXONE_POWER_MANAGER_H

#include <atomic>
#include <stdint.h>

#include "button_handler.h"

class PowerManager {
 public:
  enum class BtStandbyOutcome : uint8_t {
    NotRequired, Pending, Confirmed, Timeout, Unavailable
  };
  void begin();
  void loop();
  bool standby() const { return standby_.load(std::memory_order_acquire); }
  bool controlCommandsAllowed() const {
    return normalReady_.load(std::memory_order_acquire) && !standby() &&
           !shutdownNotice_.load(std::memory_order_acquire);
  }
  void setNormalReady(bool ready) {
    normalReady_.store(ready, std::memory_order_release);
  }
  void beginShutdown();
  bool requestWake();
  void wakeup();
  BtStandbyOutcome btStandbyOutcome() const {
    return btStandbyOutcome_.load(std::memory_order_acquire);
  }
  static const char* btStandbyOutcomeName(BtStandbyOutcome value) {
    switch (value) {
      case BtStandbyOutcome::NotRequired: return "not_required";
      case BtStandbyOutcome::Pending: return "pending";
      case BtStandbyOutcome::Confirmed: return "confirmed";
      case BtStandbyOutcome::Timeout: return "timeout";
      case BtStandbyOutcome::Unavailable: return "unavailable";
    }
    return "unavailable";
  }

 private:
  void enterStandby();

  voxone::power::ButtonHandler button_;
#if defined(VOXONE_PROFILE_S0) && VOXONE_PROFILE_S0
  voxone::power::StandbyWakeGuard standbyWake_;
  bool wakeReleasePending_ = false;
#endif
  std::atomic<bool> standby_{false};
  std::atomic<bool> normalReady_{false};
  std::atomic<bool> wakeRequested_{false};
  std::atomic<bool> shutdownNotice_{false};
  std::atomic<BtStandbyOutcome> btStandbyOutcome_{BtStandbyOutcome::NotRequired};
  uint32_t btStandbyStartedMs_ = 0;
  uint32_t btStandbyPreviousRequest_ = 0;
};

extern PowerManager powerManager;

#endif
