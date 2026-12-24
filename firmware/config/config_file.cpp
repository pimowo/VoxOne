#include "config/config_file.h"

#include <algorithm>
#include <array>
#include <cstring>

#include "config/crc32.h"

namespace voxone::config {

namespace {

constexpr char kMagic[4] = {'V', 'X', 'H', 'W'};
constexpr size_t kMaxIdLength = 40;
constexpr const char* kOptionsKey = "options";

void put16(std::string& b, uint16_t v) {
  b.push_back(static_cast<char>(v & 0xFF));
  b.push_back(static_cast<char>(v >> 8));
}

void put32(std::string& b, uint32_t v) {
  for (int i = 0; i < 4; ++i) b.push_back(static_cast<char>((v >> (8 * i)) & 0xFF));
}

uint32_t get(const std::string& b, size_t off, size_t n) {
  uint32_t v = 0;
  for (size_t i = 0; i < n; ++i) v |= static_cast<uint32_t>(static_cast<uint8_t>(b[off + i])) << (8 * i);
  return v;
}

bool validId(const std::string& v) {
  if (v.empty() || v.size() > kMaxIdLength) return false;
  return std::all_of(v.begin(), v.end(), [](char c) {
    return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_';
  });
}

uint32_t fileCrc(const std::string& file) {
  const auto* p = reinterpret_cast<const uint8_t*>(file.data());
  const uint32_t head = crc32(p, 12);
  return crc32(p + kHeaderSize, file.size() - kHeaderSize, head);
}

// Parses the options list; requires sorted unique valid ids.
bool parseOptions(const std::string& v, std::vector<std::string>& out) {
  out.clear();
  if (v.empty()) return true;
  size_t start = 0;
  while (true) {
    const size_t comma = v.find(',', start);
    std::string id = v.substr(start, comma == std::string::npos ? std::string::npos : comma - start);
    if (!validId(id)) return false;
    if (!out.empty() && !(out.back() < id)) return false;
    out.push_back(std::move(id));
    if (comma == std::string::npos) return true;
    start = comma + 1;
  }
}

}  // namespace

const char* decodeErrorId(DecodeError e) {
  switch (e) {
    case DecodeError::None:
      return "ok";
    case DecodeError::Truncated:
      return "truncated";
    case DecodeError::TooLarge:
      return "too_large";
    case DecodeError::TrailingData:
      return "trailing_data";
    case DecodeError::BadMagic:
      return "bad_magic";
    case DecodeError::UnsupportedVersion:
      return "unsupported_version";
    case DecodeError::BadHeader:
      return "bad_header";
    case DecodeError::CrcMismatch:
      return "crc_mismatch";
    case DecodeError::BadStructure:
      return "bad_structure";
  }
  return "unknown";
}

std::string encodeConfig(const Selection& s) {
  std::string payload;
  for (Slot slot : kSlots) {
    const std::string& v = s.slot(slot);
    if (!v.empty() && !validId(v)) return {};
    payload += slotKey(slot);
    payload += '=';
    payload += v;
    payload += '\n';
  }
  std::vector<std::string> opts;
  std::string list;
  for (const std::string& id : s.options) {
    if (!list.empty()) list += ',';
    list += id;
  }
  if (!parseOptions(list, opts)) return {};
  payload += kOptionsKey;
  payload += '=';
  payload += list;
  payload += '\n';
  if (payload.size() > kMaxPayload) return {};

  std::string file(kMagic, sizeof(kMagic));
  put16(file, kConfigVersion);
  put16(file, kHeaderSize);
  put32(file, static_cast<uint32_t>(payload.size()));
  put32(file, 0);  // CRC placeholder
  file += payload;
  const uint32_t crc = fileCrc(file);
  for (int i = 0; i < 4; ++i) file[12 + i] = static_cast<char>((crc >> (8 * i)) & 0xFF);
  return file;
}

DecodeError decodeConfig(const std::string& file, Selection& out, uint16_t* version) {
  if (file.size() >= sizeof(kMagic) && std::memcmp(file.data(), kMagic, sizeof(kMagic)) != 0) {
    return DecodeError::BadMagic;
  }
  if (file.size() < kHeaderSize) return DecodeError::Truncated;
  const uint32_t ver = get(file, 4, 2);
  if (ver != kConfigVersion && ver != kConfigVersionV1) return DecodeError::UnsupportedVersion;
  if (get(file, 6, 2) != kHeaderSize) return DecodeError::BadHeader;
  const uint32_t len = get(file, 8, 4);
  if (len > kMaxPayload) return DecodeError::TooLarge;
  if (file.size() < kHeaderSize + len) return DecodeError::Truncated;
  if (file.size() > kHeaderSize + len) return DecodeError::TrailingData;

  if (fileCrc(file) != get(file, 12, 4)) return DecodeError::CrcMismatch;

  Selection s;
  std::array<bool, kSlotCount + 1> seen{};
  const std::string payload = file.substr(kHeaderSize);
  size_t pos = 0;
  while (pos < payload.size()) {
    const size_t nl = payload.find('\n', pos);
    if (nl == std::string::npos) return DecodeError::BadStructure;
    const std::string line = payload.substr(pos, nl - pos);
    pos = nl + 1;
    const size_t eq = line.find('=');
    if (eq == std::string::npos) return DecodeError::BadStructure;
    const std::string key = line.substr(0, eq);
    const std::string value = line.substr(eq + 1);

    if (key == kOptionsKey) {
      if (seen[kSlotCount] || !parseOptions(value, s.options)) return DecodeError::BadStructure;
      seen[kSlotCount] = true;
      continue;
    }
    bool known = false;
    for (Slot slot : kSlots) {
      if (key != slotKey(slot)) continue;
      const size_t i = static_cast<size_t>(slot);
      if (seen[i] || !(value.empty() || validId(value))) return DecodeError::BadStructure;
      seen[i] = true;
      s.slot(slot) = value;
      known = true;
    }
    if (!known) return DecodeError::BadStructure;
  }
  if (!std::all_of(seen.begin(), seen.end(), [](bool b) { return b; })) return DecodeError::BadStructure;
  out = std::move(s);
  if (version != nullptr) *version = static_cast<uint16_t>(ver);
  return DecodeError::None;
}

Selection migrateFromV1(const Selection& v1) {
  Selection v2;
  v2.options = v1.options;
  return v2;
}

}  // namespace voxone::config
