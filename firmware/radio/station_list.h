// Radio stations (M3b-2): the in-memory list, its validation and the GEN2 file format.
// Pure C++ (host-tested); persistence is radio/station_store, playback radio/radio_player.
//
// Station: stable numeric id (assigned on creation, never reused, unchanged by edits), name,
// http(s) URL. The list keeps the user's order (next/previous follow it).
//
// Rules (constants below, each covered by tests):
//   name: 1..kNameMaxBytes bytes of valid UTF-8, no control characters (C0, DEL, C1), no
//         leading/trailing space;
//   url:  audio::validUrl (http/https, printable ASCII, <= audio::kUrlMax) and a clean
//         authority: no user info ("user:pass@" is refused, tokens belong in the query), host of
//         [A-Za-z0-9.-_] or a bracketed IPv6 literal, optional port 1..65535; no backslash;
//   unique URL (exact string): a second entry with the same URL is refused (duplicate_url);
//   at most kMaxStations entries.
// URLs may carry private tokens: callers never log them; only the authenticated administrator
// API returns them.
//
// File (LittleFS, <dir>/stations.bin), format v1:
//   offset size  field
//   0      4     magic "VXST"
//   4      2     format version (LE) = 1
//   6      2     header size (LE) = 16
//   8      4     payload length (LE), <= kMaxPayload
//   12     4     CRC-32 (LE) over bytes 0..11 followed by the payload
//   16     n     payload, UTF-8 lines:
//                  "next=<id>\n"                      (first id not yet used, > every id)
//                  "<id>\t<url>\t<name>\n"            (one per station, list order)
//                ids are decimal 1..4294967295 without leading zeros; names and URLs never
//                contain tabs or newlines (validation above), so no escaping is needed.
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "audio/audio_engine.h"

namespace voxone::radio {

constexpr size_t kMaxStations = 64;
constexpr size_t kNameMaxBytes = 64;
constexpr size_t kUrlMaxBytes = audio::kUrlMax;  // 256
constexpr uint16_t kStationsVersion = 1;
constexpr size_t kStationsHeaderSize = 16;
// "next=" + 10 digits + "\n" and per station 10 + 1 + URL + 1 + name + 1 bytes.
constexpr size_t kMaxPayload = 16 + kMaxStations * (10 + 1 + kUrlMaxBytes + 1 + kNameMaxBytes + 1);
constexpr size_t kMaxFileSize = kStationsHeaderSize + kMaxPayload;

struct Station {
  uint32_t id = 0;
  std::string name;
  std::string url;
  bool operator==(const Station& o) const { return id == o.id && name == o.name && url == o.url; }
};

enum class StationError : uint8_t {
  None,
  InvalidName,     // empty, too long, bad UTF-8, control characters, outer spaces
  InvalidUrl,      // not http(s), too long, bad characters, bad host or port
  UrlCredentials,  // user info in the URL ("user:pass@host")
  DuplicateUrl,
  Full,            // kMaxStations reached
  NotFound,
  InvalidPosition,
};

const char* stationErrorId(StationError e);

enum class StationDecode : uint8_t {
  Ok,
  Truncated,
  TooLarge,
  TrailingData,
  BadMagic,
  UnsupportedVersion,
  BadHeader,
  CrcMismatch,
  BadStructure,  // syntax, ids, duplicates, invalid names/URLs, too many entries
};

StationError checkName(const std::string& name);
StationError checkUrl(const std::string& url);

class StationList {
 public:
  const std::vector<Station>& items() const { return items_; }
  size_t size() const { return items_.size(); }
  bool empty() const { return items_.empty(); }
  uint32_t nextId() const { return nextId_; }

  const Station* find(uint32_t id) const;
  int indexOf(uint32_t id) const;  // -1 if absent

  // Appends; id receives the new id. Nothing changes on error.
  StationError add(const std::string& name, const std::string& url, uint32_t* id = nullptr);
  // Changes the given fields (nullptr = keep); position moves the entry to that index
  // (0..size-1, the others keep their relative order). changed is false for a no-op.
  StationError update(uint32_t id, const std::string* name, const std::string* url, const int64_t* position,
                      bool* changed = nullptr);
  StationError remove(uint32_t id);
  void clear();

  bool operator==(const StationList& o) const { return nextId_ == o.nextId_ && items_ == o.items_; }

 private:
  friend std::string encodeStations(const StationList& list);
  friend StationDecode decodeStations(const std::string& file, StationList& out);

  std::vector<Station> items_;
  uint32_t nextId_ = 1;
};

const char* stationDecodeId(StationDecode d);

// Canonical bytes (same list -> same bytes).
std::string encodeStations(const StationList& list);
// out is cleared on any error.
StationDecode decodeStations(const std::string& file, StationList& out);

}  // namespace voxone::radio
