// GEN2 hardware config file, format v2 (v1 is read and migrated, see below).
//
//   offset size  field
//   0      4     magic "VXHW"
//   4      2     format version (LE) = 2 (1 accepted on read)
//   6      2     header size (LE) = 16
//   8      4     payload length (LE), <= kMaxPayload
//   12     4     CRC-32 (LE) over bytes 0..11 followed by the payload
//   16     n     payload: UTF-8 lines "key=value\n", keys display, audio_out, input, power,
//                options (each exactly once); values are catalog ids ([a-z0-9_], 1..40 chars)
//                or empty; options is a sorted comma list of unique ids (may be empty).
//
// v2 meaning of a slot value: empty = "auto", follow the default of this board/build (the
// default may change with firmware, e.g. PCM5102A once its backend exists); an id = a
// deliberate choice, kept as long as it is valid (audio_none chosen on purpose stays none).
// v1 (M2b..M3a) wrote the board defaults as ids, and no write path existed in those builds, so
// a v1 slot id carries no user decision: decodeConfig() reports version 1 and
// migrateFromV1() turns every v1 slot into auto; options are kept. The payload syntax is the
// same in both versions.
//
// Catalog ids are stable text identifiers; numeric enum values never reach the file.
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>

#include "config/selection.h"

namespace voxone::config {

constexpr uint16_t kConfigVersion = 2;  // written
constexpr uint16_t kConfigVersionV1 = 1;  // read + migrated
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

// version (optional) receives the format version of a successfully decoded file.
DecodeError decodeConfig(const std::string& file, Selection& out, uint16_t* version = nullptr);

// v1 -> v2: every slot becomes auto (empty), options unchanged.
Selection migrateFromV1(const Selection& v1);

}  // namespace voxone::config
