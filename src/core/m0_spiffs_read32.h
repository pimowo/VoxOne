#pragma once
#include <cstddef>
#include <cstdint>

namespace voxone { namespace storage_read32 {
// Experimental M0 workaround: never cross a 32-byte flash boundary in one
// read. The caller validates the whole range before this function is entered.
// No retries, writes, cache changes, or error translation.
template<class Reader>
int32_t read(Reader reader, size_t offset, void* destination, size_t length) {
  auto* out = static_cast<uint8_t*>(destination);
  while (length) {
    const size_t boundary = 32 - (offset & 31);
    const size_t count = length < boundary ? length : boundary;
    const int32_t result = reader(offset, out, count);
    if (result != 0) return result;
    offset += count; out += count; length -= count;
  }
  return 0;
}
} }
