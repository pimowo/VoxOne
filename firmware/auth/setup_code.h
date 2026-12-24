// One-time local setup code (M2c). While no admin account exists, the device issues a random
// code and shows it only on its physical outputs (TFT and the native USB console). Creating the
// account over the network requires this code: proof of physical access. The code is valid for
// `validMs`, dies after `maxAttempts` wrong entries or after one successful use, and is never
// stored. A new code needs a restart (or a factory reset).
// Format: 10 symbols of Crockford base32 (50 bits), shown as XXXXX-XXXXX; input is
// case-insensitive, '-' and spaces are ignored, O->0 and I/L->1.
#pragma once

#include <cstdint>
#include <string>

#include "auth/crypto.h"

namespace voxone::auth {

constexpr size_t kSetupCodeSymbols = 10;

struct SetupCodeConfig {
  uint32_t validMs = 15u * 60u * 1000u;
  uint8_t maxAttempts = 5;
};

enum class SetupCheck : uint8_t { Ok, Wrong, Expired, Locked, NoCode };

class SetupCode {
 public:
  explicit SetupCode(SetupCodeConfig cfg) : cfg_(cfg) {}
  ~SetupCode() { clear(); }

  void issue(uint32_t nowMs, const RandomFill& rng);
  // Wrong attempts count towards the limit; Ok does not consume the code (call consume()).
  SetupCheck verify(const std::string& input, uint32_t nowMs);
  void consume() { clear(); }
  void clear();

  bool active(uint32_t nowMs);
  uint32_t validLeftMs(uint32_t nowMs) const;
  std::string display() const;  // "XXXXX-XXXXX", "" when no code
  uint8_t attempts() const { return attempts_; }

 private:
  SetupCodeConfig cfg_;
  char code_[kSetupCodeSymbols + 1] = {};
  bool issued_ = false;
  bool locked_ = false;
  uint8_t attempts_ = 0;
  uint32_t issuedMs_ = 0;
};

}  // namespace voxone::auth
