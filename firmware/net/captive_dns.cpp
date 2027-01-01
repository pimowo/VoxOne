#include "net/captive_dns.h"

#include <cstring>

namespace voxone::net::dns {

size_t answer(const uint8_t* q, size_t len, uint32_t ip, uint8_t* out, size_t outMax) {
  if (q == nullptr || out == nullptr || len < 12 + 5 || len > kMaxPacket) return 0;
  const uint8_t flags1 = q[2];
  if ((flags1 & 0x80) != 0) return 0;         // a response
  if (((flags1 >> 3) & 0x0F) != 0) return 0;  // not a standard query
  const unsigned qd = (q[4] << 8) | q[5];
  const unsigned an = (q[6] << 8) | q[7];
  const unsigned ns = (q[8] << 8) | q[9];
  if (qd != 1 || an != 0 || ns != 0) return 0;
  size_t p = 12;
  size_t nameLen = 0;
  for (;;) {
    if (p >= len) return 0;
    const uint8_t l = q[p];
    if (l == 0) {
      ++p;
      break;
    }
    if (l > 63) return 0;  // compression pointer or reserved label type
    nameLen += l + 1u;
    if (nameLen > 255) return 0;
    p += 1u + l;
  }
  if (p + 4 > len) return 0;
  const unsigned type = (q[p] << 8) | q[p + 1];
  const unsigned cls = (q[p + 2] << 8) | q[p + 3];
  p += 4;
  if (cls != 1) return 0;  // IN only
  const bool a = type == 1 || type == 255;
  const size_t questionEnd = p;
  const size_t need = questionEnd + (a ? 16 : 0);
  if (need > outMax || need > kMaxPacket) return 0;
  std::memcpy(out, q, questionEnd);  // header + question (additional records are dropped)
  out[2] = static_cast<uint8_t>(0x80 | 0x04 | (flags1 & 0x01));  // QR, AA, RD copied
  out[3] = 0x00;                                                  // RA=0, RCODE=NOERROR
  out[6] = 0;
  out[7] = a ? 1 : 0;
  out[8] = out[9] = 0;
  out[10] = out[11] = 0;
  if (!a) return questionEnd;
  uint8_t* r = out + questionEnd;
  r[0] = 0xC0;  // name: pointer to the question
  r[1] = 0x0C;
  r[2] = 0x00;  // type A
  r[3] = 0x01;
  r[4] = 0x00;  // class IN
  r[5] = 0x01;
  r[6] = static_cast<uint8_t>(kTtlS >> 24);
  r[7] = static_cast<uint8_t>(kTtlS >> 16);
  r[8] = static_cast<uint8_t>(kTtlS >> 8);
  r[9] = static_cast<uint8_t>(kTtlS);
  r[10] = 0x00;
  r[11] = 0x04;
  r[12] = static_cast<uint8_t>(ip >> 24);
  r[13] = static_cast<uint8_t>(ip >> 16);
  r[14] = static_cast<uint8_t>(ip >> 8);
  r[15] = static_cast<uint8_t>(ip);
  return need;
}

}  // namespace voxone::net::dns
