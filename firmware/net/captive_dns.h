// Captive DNS of the configuration AP (VOX-GEN2-24, M4e): every A query of a client on the AP is
// answered with the portal address, so a phone's connectivity check (and any typed name) lands on
// the portal. Pure C++, host-tested (test/test_wifi); the UDP socket lives in net/wifi_esp.
//
// Answers only standard queries (QR=0, OPCODE=0) with exactly one question, a plain name (no
// compression pointers, labels 1..63, name <= 255 bytes) and class IN. A / ANY: one A record,
// TTL kTtlS. Other types (AAAA, HTTPS...): NOERROR without answers (the client falls back to
// IPv4). Anything else is dropped (0). Nothing is logged.
#pragma once

#include <cstddef>
#include <cstdint>

namespace voxone::net::dns {

constexpr size_t kMaxPacket = 512;
constexpr uint32_t kTtlS = 10;

// ip in host order (192.168.4.1 = 0xC0A80401). Returns the reply length (<= outMax) or 0.
size_t answer(const uint8_t* query, size_t len, uint32_t ip, uint8_t* out, size_t outMax);

}  // namespace voxone::net::dns
