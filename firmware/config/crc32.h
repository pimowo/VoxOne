#pragma once

#include <cstddef>
#include <cstdint>

namespace voxone::config {

// CRC-32/ISO-HDLC (zlib/PNG: reflected 0x04C11DB7, init and xorout 0xFFFFFFFF).
// Pass the previous result as `crc` to continue over several buffers.
uint32_t crc32(const uint8_t* data, size_t len, uint32_t crc = 0);

}  // namespace voxone::config
