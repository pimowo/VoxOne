// Login / setup attempt limiter (M2c), RAM only, injected clock.
//  - per client address: `freeAttempts` failures are free, then each further failure locks that
//    address for base * 2^(n-1), capped at maxLock; a success clears the address;
//  - device-wide: `globalFailures` failures within `globalWindowMs` (from any addresses) start a
//    short cooldown for everyone. It bounds KDF work and guessing from many addresses, and it
//    ends by itself (no permanent lockout caused by somebody else).
// The table is bounded: the least recently active address is forgotten first.
#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

namespace voxone::auth {

struct LimiterConfig {
  uint8_t freeAttempts = 5;
  uint32_t baseLockMs = 30u * 1000u;
  uint32_t maxLockMs = 15u * 60u * 1000u;
  size_t addresses = 8;
  uint32_t forgetMs = 60u * 60u * 1000u;  // quiet address entries are dropped after this
  uint8_t globalFailures = 20;
  uint32_t globalWindowMs = 60u * 1000u;
  uint32_t globalCooldownMs = 30u * 1000u;
};

class LoginLimiter {
 public:
  explicit LoginLimiter(LimiterConfig cfg) : cfg_(cfg) {}

  // 0 = attempt allowed now; otherwise milliseconds until the next allowed attempt.
  uint32_t check(uint32_t address, uint32_t nowMs);
  void failure(uint32_t address, uint32_t nowMs);
  void success(uint32_t address, uint32_t nowMs);
  void clear();

  uint32_t failures(uint32_t address) const;  // current consecutive failures (tests, logs)

 private:
  struct Entry {
    uint32_t address = 0;
    uint32_t fails = 0;
    uint32_t lastMs = 0;
    uint32_t lockedUntilMs = 0;
    bool locked = false;
  };
  Entry* find(uint32_t address);
  Entry& get(uint32_t address, uint32_t nowMs);
  void forget(uint32_t nowMs);

  LimiterConfig cfg_;
  std::vector<Entry> entries_;
  uint32_t windowStartMs_ = 0;
  uint32_t windowFails_ = 0;
  uint32_t globalUntilMs_ = 0;
  bool globalLocked_ = false;
};

}  // namespace voxone::auth
