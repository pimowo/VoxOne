#include "auth/crypto_esp.h"

#include <esp_random.h>
#include <mbedtls/md.h>
#include <mbedtls/pkcs5.h>

#include <cstring>

namespace voxone::auth::esp {

bool pbkdf2Sha256(const uint8_t* password, size_t passwordLen, const uint8_t* salt, size_t saltLen,
                  uint32_t iterations, uint8_t* out, size_t outLen) {
  return mbedtls_pkcs5_pbkdf2_hmac_ext(MBEDTLS_MD_SHA256, password, passwordLen, salt, saltLen, iterations,
                                       static_cast<uint32_t>(outLen), out) == 0;
}

void randomFill(uint8_t* out, size_t n) { esp_fill_random(out, n); }

bool selfTest() {
  static const uint8_t kExpect1[32] = {0x55, 0xac, 0x04, 0x6e, 0x56, 0xe3, 0x08, 0x9f, 0xec, 0x16, 0x91,
                                       0xc2, 0x25, 0x44, 0xb6, 0x05, 0xf9, 0x41, 0x85, 0x21, 0x6d, 0xde,
                                       0x04, 0x65, 0xe6, 0x8b, 0x9d, 0x57, 0xc2, 0x0d, 0xac, 0xbc};
  static const uint8_t kExpect4096[32] = {0xc5, 0xe4, 0x78, 0xd5, 0x92, 0x88, 0xc8, 0x41, 0xaa, 0x53, 0x0d,
                                          0xb6, 0x84, 0x5c, 0x4c, 0x8d, 0x96, 0x28, 0x93, 0xa0, 0x01, 0xce,
                                          0x4e, 0x11, 0xa4, 0x96, 0x38, 0x73, 0xaa, 0x98, 0x13, 0x4a};
  uint8_t out[32];
  const bool a = pbkdf2Sha256(reinterpret_cast<const uint8_t*>("passwd"), 6, reinterpret_cast<const uint8_t*>("salt"),
                              4, 1, out, sizeof(out)) &&
                 std::memcmp(out, kExpect1, sizeof(out)) == 0;
  const bool b = pbkdf2Sha256(reinterpret_cast<const uint8_t*>("password"), 8,
                              reinterpret_cast<const uint8_t*>("salt"), 4, 4096, out, sizeof(out)) &&
                 std::memcmp(out, kExpect4096, sizeof(out)) == 0;
  return a && b;
}

}  // namespace voxone::auth::esp
