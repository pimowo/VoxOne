#include "auth/credential.h"

#include <cstring>

#include "config/crc32.h"

namespace voxone::auth {

namespace {

void putU32(std::string& s, uint32_t v) {
  for (int i = 0; i < 4; ++i) s.push_back(static_cast<char>((v >> (8 * i)) & 0xFF));
}

uint32_t getU32(const uint8_t* p) {
  return static_cast<uint32_t>(p[0]) | static_cast<uint32_t>(p[1]) << 8 | static_cast<uint32_t>(p[2]) << 16 |
         static_cast<uint32_t>(p[3]) << 24;
}

}  // namespace

const char* passwordCheckId(PasswordCheck c) {
  switch (c) {
    case PasswordCheck::Ok:
      return "ok";
    case PasswordCheck::TooShort:
      return "too_short";
    case PasswordCheck::TooLong:
      return "too_long";
    case PasswordCheck::InvalidUtf8:
      return "invalid_utf8";
    case PasswordCheck::ControlChar:
      return "control_char";
  }
  return "unknown";
}

PasswordCheck checkPassword(const std::string& pw) {
  if (pw.size() > kPasswordMaxBytes) return PasswordCheck::TooLong;
  size_t chars = 0;
  const auto* p = reinterpret_cast<const uint8_t*>(pw.data());
  const size_t n = pw.size();
  for (size_t i = 0; i < n;) {
    const uint8_t c = p[i];
    uint32_t cp = 0;
    size_t len = 0;
    if (c < 0x80) {
      cp = c;
      len = 1;
    } else if (c >= 0xC2 && c <= 0xDF) {
      cp = c & 0x1F;
      len = 2;
    } else if (c >= 0xE0 && c <= 0xEF) {
      cp = c & 0x0F;
      len = 3;
    } else if (c >= 0xF0 && c <= 0xF4) {
      cp = c & 0x07;
      len = 4;
    } else {
      return PasswordCheck::InvalidUtf8;
    }
    if (i + len > n) return PasswordCheck::InvalidUtf8;
    for (size_t k = 1; k < len; ++k) {
      if ((p[i + k] & 0xC0) != 0x80) return PasswordCheck::InvalidUtf8;
      cp = cp << 6 | (p[i + k] & 0x3F);
    }
    // Overlong forms, surrogates and values above U+10FFFF.
    if ((len == 3 && cp < 0x800) || (len == 4 && (cp < 0x10000 || cp > 0x10FFFF)) || (cp >= 0xD800 && cp <= 0xDFFF)) {
      return PasswordCheck::InvalidUtf8;
    }
    if (cp < 0x20 || cp == 0x7F) return PasswordCheck::ControlChar;
    ++chars;
    i += len;
  }
  return chars < kPasswordMinChars ? PasswordCheck::TooShort : PasswordCheck::Ok;
}

std::string encodeCredential(const Credential& c) {
  std::string s;
  s.reserve(kCredentialBytes);
  s.append("VXAD", 4);
  s.push_back(static_cast<char>(c.version));
  s.push_back(static_cast<char>(c.algorithm));
  s.push_back('\0');
  s.push_back('\0');
  putU32(s, c.iterations);
  s.append(reinterpret_cast<const char*>(c.salt), kSaltBytes);
  s.append(reinterpret_cast<const char*>(c.key), kKeyBytes);
  putU32(s, config::crc32(reinterpret_cast<const uint8_t*>(s.data()), s.size()));
  return s;
}

bool decodeCredential(const std::string& data, Credential& out) {
  out = Credential{};
  if (data.size() != kCredentialBytes) return false;
  const auto* p = reinterpret_cast<const uint8_t*>(data.data());
  if (std::memcmp(p, "VXAD", 4) != 0 || p[4] != kCredentialVersion || p[5] != kAlgorithmPbkdf2Sha256 || p[6] != 0 ||
      p[7] != 0) {
    return false;
  }
  if (config::crc32(p, kCredentialBytes - 4) != getU32(p + kCredentialBytes - 4)) return false;
  const uint32_t it = getU32(p + 8);
  if (it < kMinIterations || it > kMaxIterations) return false;
  out.version = p[4];
  out.algorithm = p[5];
  out.iterations = it;
  std::memcpy(out.salt, p + 12, kSaltBytes);
  std::memcpy(out.key, p + 28, kKeyBytes);
  return true;
}

}  // namespace voxone::auth
