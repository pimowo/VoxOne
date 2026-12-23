#pragma once
#include <atomic>
#include <stdint.h>

// Publish the deadline before making it visible to loopTask. Repeated requests
// must not postpone a successful provisioning restart.
class SystemRestartDeadline {
 public:
  bool request(uint32_t now) {
    uint8_t expected = Idle;
    if (!state_.compare_exchange_strong(expected, Arming)) return false;
    deadline_ = now + 1500U;
    state_.store(Waiting, std::memory_order_release);
    return true;
  }
  bool due(uint32_t now) const {
    return state_.load(std::memory_order_acquire) == Waiting &&
           static_cast<int32_t>(now - deadline_) >= 0;
  }
 private:
  enum : uint8_t { Idle, Arming, Waiting };
  std::atomic<uint8_t> state_{Idle};
  uint32_t deadline_ = 0;
};
