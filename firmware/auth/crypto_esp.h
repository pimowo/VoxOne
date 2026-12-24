// Device crypto for auth (M2c): PBKDF2-HMAC-SHA256 from mbedTLS (ESP-IDF, SHA hardware) and
// esp_fill_random (true RNG while the RF subsystem runs, else the bootloader-seeded generator;
// codes, salts and session ids are created only after Wi-Fi is up). Not built on the host.
#pragma once

#include <cstddef>
#include <cstdint>

namespace voxone::auth::esp {

bool pbkdf2Sha256(const uint8_t* password, size_t passwordLen, const uint8_t* salt, size_t saltLen,
                  uint32_t iterations, uint8_t* out, size_t outLen);
void randomFill(uint8_t* out, size_t n);
// Known-answer test (RFC 7914 vectors, same as the host reference): true if mbedTLS agrees.
bool selfTest();

}  // namespace voxone::auth::esp
