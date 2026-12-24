#include "auth/crypto.h"

#include <vector>

namespace voxone::auth {

bool ctEqual(const void* a, const void* b, size_t n) {
  const volatile uint8_t* x = static_cast<const volatile uint8_t*>(a);
  const volatile uint8_t* y = static_cast<const volatile uint8_t*>(b);
  uint8_t diff = 0;
  for (size_t i = 0; i < n; ++i) diff = static_cast<uint8_t>(diff | (x[i] ^ y[i]));
  return diff == 0;
}

bool ctEqual(const std::string& a, const std::string& b) {
  if (a.size() != b.size()) return false;
  return ctEqual(a.data(), b.data(), a.size());
}

void secureWipe(void* p, size_t n) {
  volatile uint8_t* v = static_cast<volatile uint8_t*>(p);
  while (n--) *v++ = 0;
}

void secureWipe(std::string& s) {
  if (!s.empty()) secureWipe(&s[0], s.size());
  s.clear();
}

std::string toHex(const uint8_t* data, size_t n) {
  static constexpr char kHex[] = "0123456789abcdef";
  std::string out;
  out.reserve(n * 2);
  for (size_t i = 0; i < n; ++i) {
    out.push_back(kHex[data[i] >> 4]);
    out.push_back(kHex[data[i] & 0x0F]);
  }
  return out;
}

std::string randomToken(const RandomFill& rng, size_t bytes) {
  std::vector<uint8_t> raw(bytes);
  rng(raw.data(), raw.size());
  std::string out = toHex(raw.data(), raw.size());
  secureWipe(raw.data(), raw.size());
  return out;
}

}  // namespace voxone::auth
