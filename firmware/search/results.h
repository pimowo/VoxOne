// Station search (M4d): the directory answer (Radio Browser /json/stations/search) as a list of
// validated results. Pure C++ (host-tested). Untrusted input: the whole body is parsed by a
// bounded JSON reader (depth kJsonDepthMax, strings must be valid UTF-8, escapes decoded,
// surrogate pairs combined) and only these fields are kept:
//   stationuuid  -> uuid         36 chars [0-9a-f-], else ""
//   name         -> name         control characters -> space, spaces collapsed, trimmed, cut to
//                                radio::kNameMaxBytes on a code point boundary; must then pass
//                                radio::checkName, else the record is skipped
//   url_resolved / url -> url    the first that passes radio::checkUrl (the station validator:
//                                http/https, clean authority, <= 256 B, no user info) and does not
//                                point at a local host (localhost, *.local, loopback, private,
//                                link-local and CGNAT IPv4, ULA / link-local / loopback IPv6);
//                                none -> skipped
//   country (<= 48 B), countrycode ([A-Z]{2}), codec (<= 16 B of [A-Za-z0-9+._ -]), tags
//   (<= 64 B), bitrate (0..100000 kbit/s), hls (0/1, or an HLS URL)
// Records with lastcheckok = 0 are skipped (WWW-102: no broken entries), as are repeated URLs.
// At most kMaxResults results are kept, in the directory's order.
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace voxone::search {

constexpr size_t kJsonDepthMax = 8;
constexpr size_t kCountryMaxBytes = 48;
constexpr size_t kCodecMaxBytes = 16;
constexpr size_t kTagsMaxBytes = 64;

struct Result {
  std::string uuid;
  std::string name;
  std::string url;
  std::string country;
  std::string countryCode;
  std::string codec;
  std::string tags;
  uint32_t bitrate = 0;  // kbit/s, 0 = unknown
  bool hls = false;
};

enum class ParseStatus : uint8_t {
  Ok,
  BadJson,   // syntax, invalid UTF-8 outside strings, trailing data, too deep
  NotArray,  // valid JSON but not an array of objects
};
const char* parseStatusId(ParseStatus s);

struct ParseStats {
  uint32_t records = 0;  // objects in the array
  uint32_t kept = 0;
  uint32_t broken = 0;     // lastcheckok = 0
  uint32_t invalid = 0;    // no valid name or URL
  uint32_t local = 0;      // URL to a local host
  uint32_t duplicate = 0;  // URL already in the results
  uint32_t overflow = 0;   // valid, beyond kMaxResults
};

ParseStatus parseResults(const std::string& body, std::vector<Result>& out, ParseStats* stats = nullptr);

// Text clean-up used for the names and labels (exposed for tests).
std::string cleanText(const std::string& utf8, size_t maxBytes);
// URL host is local (see above).
bool localHost(const std::string& url);

}  // namespace voxone::search
