// GEN2 hardware config file, format v1.
//
//   offset size  field
//   0      4     magic "VXHW"
//   4      2     format version (LE) = 1
//   6      2     header size (LE) = 16
//   8      4     payload length (LE), <= kMaxPayload
//   12     4     CRC-32 (LE) over bytes 0..11 followed by the payload
//   16     n     payload: UTF-8 lines "key=value\n", keys display, audio_out, input, power,
//                options (each exactly once); values are catalog ids ([a-z0-9_], 1..40 chars)
//                or empty (nothing selectable on that board/build); options is a sorted comma
//                list of unique ids (may be empty).
//
// Catalog ids are stable text identifiers; numeric enum values never reach the file.
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>

#include "config/selection.h"

namespace voxone::config {

constexpr uint16_t kConfigVersion = 1;
constexpr size_t kHeaderSize = 16;
constexpr size_t kMaxPayload = 512;
constexpr size_t kMaxFileSize = kHeaderSize + kMaxPayload;

enum class DecodeError : uint8_t {
  None,
  Truncated,           // shorter than the header or the declared payload
  TooLarge,            // declared payload above kMaxPayload
  TrailingData,        // bytes after the declared payload
  BadMagic,
  UnsupportedVersion,  // written by another (e.g. newer) format version
  BadHeader,           // header size field
  CrcMismatch,
  BadStructure,        // payload syntax: keys, duplicates, characters, lengths
};

const char* decodeErrorId(DecodeError e);

// Canonical encoding (same selection -> same bytes). Empty string if the selection cannot be
// represented (invalid id characters, too long).
std::string encodeConfig(const Selection& s);

DecodeError decodeConfig(const std::string& file, Selection& out);

}  // namespace voxone::config
