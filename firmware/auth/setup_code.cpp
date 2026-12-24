#include "auth/setup_code.h"

namespace voxone::auth {

namespace {

constexpr char kAlphabet[] = "0123456789ABCDEFGHJKMNPQRSTVWXYZ";  // Crockford base32

// Canonical symbol for one input character, 0 = ignored, -1 = not a code symbol.
int canonical(char c) {
  if (c == '-' || c == ' ') return 0;
  if (c >= 'a' && c <= 'z') c = static_cast<char>(c - 'a' + 'A');
  if (c == 'O') c = '0';
  if (c == 'I' || c == 'L') c = '1';
  for (const char* p = kAlphabet; *p != '\0'; ++p) {
    if (*p == c) return c;
  }
  return -1;
}

}  // namespace

void SetupCode::issue(uint32_t now, const RandomFill& rng) {
  uint8_t raw[kSetupCodeSymbols];
  rng(raw, sizeof(raw));
  for (size_t i = 0; i < kSetupCodeSymbols; ++i) code_[i] = kAlphabet[raw[i] & 31];  // 256 % 32 == 0: uniform
  code_[kSetupCodeSymbols] = '\0';
  secureWipe(raw, sizeof(raw));
  issued_ = true;
  locked_ = false;
  attempts_ = 0;
  issuedMs_ = now;
}

void SetupCode::clear() {
  secureWipe(code_, sizeof(code_));
  issued_ = false;
  locked_ = false;
  attempts_ = 0;
}

uint32_t SetupCode::validLeftMs(uint32_t now) const {
  if (!issued_ || locked_) return 0;
  const uint32_t age = now - issuedMs_;
  return age >= cfg_.validMs ? 0 : cfg_.validMs - age;
}

bool SetupCode::active(uint32_t now) { return validLeftMs(now) > 0; }

SetupCheck SetupCode::verify(const std::string& input, uint32_t now) {
  if (!issued_) return SetupCheck::NoCode;
  if (locked_) return SetupCheck::Locked;
  if (validLeftMs(now) == 0) return SetupCheck::Expired;
  char given[kSetupCodeSymbols] = {};
  size_t n = 0;
  bool bad = input.size() > 32;
  for (char c : input) {
    if (bad) break;
    const int s = canonical(c);
    if (s < 0) {
      bad = true;
    } else if (s > 0) {
      if (n < kSetupCodeSymbols) given[n] = static_cast<char>(s);
      ++n;
    }
  }
  const bool ok = !bad && n == kSetupCodeSymbols && ctEqual(given, code_, kSetupCodeSymbols);
  secureWipe(given, sizeof(given));
  if (ok) return SetupCheck::Ok;
  if (++attempts_ >= cfg_.maxAttempts) {
    locked_ = true;
    secureWipe(code_, sizeof(code_));
    return SetupCheck::Locked;
  }
  return SetupCheck::Wrong;
}

std::string SetupCode::display() const {
  if (!issued_ || locked_) return {};
  std::string s(code_, 5);
  s += '-';
  s.append(code_ + 5, 5);
  return s;
}

}  // namespace voxone::auth
