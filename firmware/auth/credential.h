// Admin credential (M2c): password policy and the on-flash record of the password derivation.
// Only the PBKDF2 output is stored, never the password. File /voxone/admin.cred, 64 bytes LE:
//   0  magic "VXAD"         4  version (1)        5  algorithm (1 = PBKDF2-HMAC-SHA256)
//   6  reserved (0, 2 B)    8  iterations (u32)   12 salt (16 B)   28 derived key (32 B)
//   60 CRC-32 (ISO-HDLC) over bytes 0..59
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>

namespace voxone::auth {

constexpr size_t kSaltBytes = 16;
constexpr size_t kKeyBytes = 32;
constexpr size_t kCredentialBytes = 64;
constexpr uint8_t kCredentialVersion = 1;
constexpr uint8_t kAlgorithmPbkdf2Sha256 = 1;
constexpr uint32_t kMinIterations = 1000;      // decode rejects weaker records
constexpr uint32_t kMaxIterations = 10000000;  // and absurd ones (verification time bound)

// Password policy: 10..128 bytes of well-formed UTF-8, at least 10 code points, no control
// characters (U+0000..U+001F, U+007F). No composition rules; no normalisation (the bytes the
// browser sends are what is derived).
constexpr size_t kPasswordMinChars = 10;
constexpr size_t kPasswordMaxBytes = 128;

enum class PasswordCheck : uint8_t { Ok, TooShort, TooLong, InvalidUtf8, ControlChar };
const char* passwordCheckId(PasswordCheck c);
PasswordCheck checkPassword(const std::string& password);

struct Credential {
  uint8_t version = kCredentialVersion;
  uint8_t algorithm = kAlgorithmPbkdf2Sha256;
  uint32_t iterations = 0;
  uint8_t salt[kSaltBytes] = {};
  uint8_t key[kKeyBytes] = {};
};

std::string encodeCredential(const Credential& c);
// False on wrong size, magic, version, algorithm, iteration bounds or CRC.
bool decodeCredential(const std::string& data, Credential& out);

}  // namespace voxone::auth
