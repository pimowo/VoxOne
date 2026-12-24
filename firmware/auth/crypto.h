// Crypto seams for the admin account (M2c). The primitives are injected so the pure auth logic
// runs on the host: the device uses mbedTLS PBKDF2-HMAC-SHA256 and the hardware RNG
// (auth/crypto_esp.cpp); host tests use a reference implementation checked against published
// test vectors (test/support/pbkdf2_ref.h).
#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>

namespace voxone::auth {

// Fills `out` with `n` bytes from a CSPRNG.
using RandomFill = std::function<void(uint8_t* out, size_t n)>;

// PBKDF2-HMAC-SHA256; false if the primitive failed (out must then not be used).
using Pbkdf2 = std::function<bool(const uint8_t* password, size_t passwordLen, const uint8_t* salt, size_t saltLen,
                                  uint32_t iterations, uint8_t* out, size_t outLen)>;

// Constant-time comparison of two equally long buffers (time does not depend on the content).
bool ctEqual(const void* a, const void* b, size_t n);
// Constant time for equal lengths; different lengths are unequal (lengths are not secret here:
// tokens have a fixed size).
bool ctEqual(const std::string& a, const std::string& b);

// Zeroes memory in a way the compiler may not drop.
void secureWipe(void* p, size_t n);
void secureWipe(std::string& s);  // zeroes the buffer, then clears

std::string toHex(const uint8_t* data, size_t n);  // lower-case

// Random token of `bytes` random bytes, hex-encoded.
std::string randomToken(const RandomFill& rng, size_t bytes);

}  // namespace voxone::auth
