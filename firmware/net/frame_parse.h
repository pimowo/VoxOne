// Read-only parsing of an Ethernet II frame carrying IPv4 + TCP (VOX-GEN2-17). Portable (host
// tests); used by the TIME_WAIT guard and the bench handshake trace. Reads headers only, never
// payload; a frame it does not understand (VLAN, IPv6, IP options cut by the buffer, fragments)
// is "not TCP".
#pragma once

#include <cstddef>
#include <cstdint>
#include <cstring>

namespace voxone::net::frame {

constexpr uint8_t kFin = 0x01, kSyn = 0x02, kRst = 0x04, kAck = 0x10;

struct Tcp {
  uint32_t src = 0;  // IPv4 addresses as stored in the frame (network order bytes in a u32)
  uint32_t dst = 0;
  uint16_t sport = 0;
  uint16_t dport = 0;
  uint32_t seq = 0;
  uint8_t flags = 0;
  uint16_t payload = 0;
};

inline uint16_t be16(const uint8_t* p) { return static_cast<uint16_t>((p[0] << 8) | p[1]); }
inline uint32_t be32(const uint8_t* p) {
  return (static_cast<uint32_t>(p[0]) << 24) | (static_cast<uint32_t>(p[1]) << 16) | (static_cast<uint32_t>(p[2]) << 8) | p[3];
}
inline uint32_t raw32(const uint8_t* p) {
  uint32_t v;
  std::memcpy(&v, p, 4);
  return v;
}

// true: b[0..len) starts with Ethernet II + IPv4 (unfragmented) + a complete TCP header.
inline bool parseTcp(const uint8_t* b, size_t len, Tcp& t) {
  if (b == nullptr || len < 14 + 20 + 20) return false;
  if (be16(b + 12) != 0x0800 || (b[14] >> 4) != 4 || b[23] != 6) return false;
  const size_t ihl = static_cast<size_t>(b[14] & 0x0F) * 4;
  if (ihl < 20 || (be16(b + 20) & 0x3FFF) != 0 || len < 14 + ihl + 20) return false;  // MF or offset: fragment
  const uint8_t* tcp = b + 14 + ihl;
  const size_t thl = static_cast<size_t>(tcp[12] >> 4) * 4;
  const size_t total = be16(b + 16);
  if (thl < 20) return false;
  t.src = raw32(b + 26);
  t.dst = raw32(b + 30);
  t.sport = be16(tcp);
  t.dport = be16(tcp + 2);
  t.seq = be32(tcp + 4);
  t.flags = tcp[13];
  t.payload = total >= ihl + thl ? static_cast<uint16_t>(total - ihl - thl) : 0;
  return true;
}

// A connection request: SYN without ACK (and without RST/FIN).
inline bool isSyn(const Tcp& t) { return (t.flags & (kSyn | kAck | kRst | kFin)) == kSyn; }

}  // namespace voxone::net::frame
