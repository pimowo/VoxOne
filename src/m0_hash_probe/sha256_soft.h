#pragma once

#include <cstddef>
#include <cstdint>
#include <cstring>

// Independent, portable SHA-256 for the M0 measurement image. No ESP SHA
// peripheral or mbedTLS calls are made by this implementation.
namespace voxone_hash_probe {
class Sha256Soft {
 public:
  Sha256Soft() { reset(); }
  void reset() {
    const uint32_t initial[8] = {0x6a09e667, 0xbb67ae85, 0x3c6ef372,
      0xa54ff53a, 0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19};
    std::memcpy(state_, initial, sizeof(state_));
    bytes_ = 0;
    used_ = 0;
  }
  void update(const void* input, size_t size) {
    const auto* p = static_cast<const uint8_t*>(input);
    bytes_ += size;
    while (size) {
      const size_t n = size < sizeof(block_) - used_ ? size : sizeof(block_) - used_;
      std::memcpy(block_ + used_, p, n);
      used_ += n;
      p += n;
      size -= n;
      if (used_ == sizeof(block_)) { transform(block_); used_ = 0; }
    }
  }
  void finish(uint8_t out[32]) {
    const uint64_t bits = bytes_ * 8;
    block_[used_++] = 0x80;
    if (used_ > 56) {
      std::memset(block_ + used_, 0, 64 - used_);
      transform(block_);
      used_ = 0;
    }
    std::memset(block_ + used_, 0, 56 - used_);
    for (unsigned i = 0; i != 8; ++i) block_[56 + i] = static_cast<uint8_t>(bits >> (56 - 8 * i));
    transform(block_);
    for (unsigned i = 0; i != 8; ++i)
      for (unsigned j = 0; j != 4; ++j)
        out[4 * i + j] = static_cast<uint8_t>(state_[i] >> (24 - 8 * j));
  }

 private:
  static uint32_t rotate(uint32_t x, unsigned n) { return (x >> n) | (x << (32 - n)); }
  static void transformWord(uint32_t& a, uint32_t& b, uint32_t& c, uint32_t& d,
                            uint32_t& e, uint32_t& f, uint32_t& g, uint32_t& h,
                            uint32_t word, uint32_t constant) {
    const uint32_t s1 = rotate(e, 6) ^ rotate(e, 11) ^ rotate(e, 25);
    const uint32_t choose = (e & f) ^ (~e & g);
    const uint32_t t1 = h + s1 + choose + constant + word;
    const uint32_t s0 = rotate(a, 2) ^ rotate(a, 13) ^ rotate(a, 22);
    const uint32_t majority = (a & b) ^ (a & c) ^ (b & c);
    const uint32_t t2 = s0 + majority;
    h = g; g = f; f = e; e = d + t1;
    d = c; c = b; b = a; a = t1 + t2;
  }
  void transform(const uint8_t data[64]) {
    static const uint32_t k[64] = {
      0x428a2f98,0x71374491,0xb5c0fbcf,0xe9b5dba5,0x3956c25b,0x59f111f1,0x923f82a4,0xab1c5ed5,
      0xd807aa98,0x12835b01,0x243185be,0x550c7dc3,0x72be5d74,0x80deb1fe,0x9bdc06a7,0xc19bf174,
      0xe49b69c1,0xefbe4786,0x0fc19dc6,0x240ca1cc,0x2de92c6f,0x4a7484aa,0x5cb0a9dc,0x76f988da,
      0x983e5152,0xa831c66d,0xb00327c8,0xbf597fc7,0xc6e00bf3,0xd5a79147,0x06ca6351,0x14292967,
      0x27b70a85,0x2e1b2138,0x4d2c6dfc,0x53380d13,0x650a7354,0x766a0abb,0x81c2c92e,0x92722c85,
      0xa2bfe8a1,0xa81a664b,0xc24b8b70,0xc76c51a3,0xd192e819,0xd6990624,0xf40e3585,0x106aa070,
      0x19a4c116,0x1e376c08,0x2748774c,0x34b0bcb5,0x391c0cb3,0x4ed8aa4a,0x5b9cca4f,0x682e6ff3,
      0x748f82ee,0x78a5636f,0x84c87814,0x8cc70208,0x90befffa,0xa4506ceb,0xbef9a3f7,0xc67178f2};
    uint32_t w[64];
    for (unsigned i = 0; i != 16; ++i)
      w[i] = (uint32_t(data[4*i]) << 24) | (uint32_t(data[4*i+1]) << 16) |
             (uint32_t(data[4*i+2]) << 8) | data[4*i+3];
    for (unsigned i = 16; i != 64; ++i) {
      const uint32_t x = w[i-15], y = w[i-2];
      w[i] = w[i-16] + (rotate(x,7) ^ rotate(x,18) ^ (x >> 3)) +
             w[i-7] + (rotate(y,17) ^ rotate(y,19) ^ (y >> 10));
    }
    uint32_t a=state_[0], b=state_[1], c=state_[2], d=state_[3];
    uint32_t e=state_[4], f=state_[5], g=state_[6], h=state_[7];
    for (unsigned i = 0; i != 64; ++i)
      transformWord(a,b,c,d,e,f,g,h,w[i],k[i]);
    state_[0]+=a; state_[1]+=b; state_[2]+=c; state_[3]+=d;
    state_[4]+=e; state_[5]+=f; state_[6]+=g; state_[7]+=h;
  }
  uint32_t state_[8];
  uint8_t block_[64];
  uint64_t bytes_ = 0;
  size_t used_ = 0;
};
} // namespace voxone_hash_probe
