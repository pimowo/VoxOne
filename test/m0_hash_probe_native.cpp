#include "../src/m0_hash_probe/sha256_soft.h"
#include <array>
#include <cassert>
#include <cstring>
#include <string>

static std::string hex(const uint8_t* digest) {
  static const char* digits = "0123456789abcdef";
  std::string text;
  for (unsigned i = 0; i != 32; ++i) {
    text += digits[digest[i] >> 4];
    text += digits[digest[i] & 15];
  }
  return text;
}

int main() {
  struct Vector { const char* input; const char* expected; };
  const Vector vectors[] = {
    {"", "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855"},
    {"abc", "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad"},
    {"The quick brown fox jumps over the lazy dog",
     "d7a8fbb307d7809469ca9abcb0082e4f8d5651e46d3cdb762d02d0bf37c9e592"},
  };
  for (const auto& v : vectors) {
    voxone_hash_probe::Sha256Soft sha;
    const size_t len = std::strlen(v.input);
    for (size_t i = 0; i < len; ++i) sha.update(v.input + i, 1);
    std::array<uint8_t, 32> digest{};
    sha.finish(digest.data());
    assert(hex(digest.data()) == v.expected);
  }
  voxone_hash_probe::Sha256Soft sha;
  const std::string chunk(1000, 'a');
  for (unsigned i = 0; i != 1000; ++i) sha.update(chunk.data(), chunk.size());
  std::array<uint8_t, 32> digest{};
  sha.finish(digest.data());
  assert(hex(digest.data()) == "cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0");
}
