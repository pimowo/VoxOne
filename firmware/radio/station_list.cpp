#include "radio/station_list.h"

#include <cstring>

#include "config/crc32.h"

namespace voxone::radio {

namespace {

constexpr char kMagic[4] = {'V', 'X', 'S', 'T'};
constexpr uint32_t kIdExhausted = 0xFFFFFFFFu;  // nextId never hands this out

// Strict UTF-8; rejects C0 controls, DEL and C1 controls (U+0080..U+009F).
bool cleanUtf8(const std::string& s) {
  size_t i = 0;
  while (i < s.size()) {
    const unsigned char c = static_cast<unsigned char>(s[i]);
    if (c < 0x20 || c == 0x7F) return false;
    if (c < 0x80) {
      ++i;
      continue;
    }
    size_t n;
    uint32_t cp;
    if (c >= 0xC2 && c <= 0xDF) {
      n = 1;
      cp = c & 0x1F;
    } else if (c >= 0xE0 && c <= 0xEF) {
      n = 2;
      cp = c & 0x0F;
    } else if (c >= 0xF0 && c <= 0xF4) {
      n = 3;
      cp = c & 0x07;
    } else {
      return false;
    }
    if (i + n >= s.size()) return false;
    for (size_t k = 1; k <= n; ++k) {
      const unsigned char d = static_cast<unsigned char>(s[i + k]);
      if ((d & 0xC0) != 0x80) return false;
      cp = (cp << 6) | (d & 0x3F);
    }
    if ((n == 2 && cp < 0x800) || (n == 3 && cp < 0x10000) || cp > 0x10FFFF || (cp >= 0xD800 && cp <= 0xDFFF) ||
        (cp >= 0x80 && cp <= 0x9F)) {
      return false;
    }
    i += n + 1;
  }
  return true;
}

bool hostChar(char c) {
  return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '.' || c == '-' ||
         c == '_';
}

// "1".."65535" without leading zeros.
bool validPort(const std::string& p) {
  if (p.empty() || p.size() > 5 || p[0] == '0') return false;
  uint32_t v = 0;
  for (char c : p) {
    if (c < '0' || c > '9') return false;
    v = v * 10 + static_cast<uint32_t>(c - '0');
  }
  return v >= 1 && v <= 65535;
}

// Decimal id 1..4294967295 without leading zeros.
bool parseId(const std::string& s, uint32_t& out) {
  if (s.empty() || s.size() > 10 || s[0] == '0') return false;
  uint64_t v = 0;
  for (char c : s) {
    if (c < '0' || c > '9') return false;
    v = v * 10 + static_cast<uint64_t>(c - '0');
  }
  if (v == 0 || v > 0xFFFFFFFFull) return false;
  out = static_cast<uint32_t>(v);
  return true;
}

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

uint32_t fileCrc(const std::string& file) {
  const auto* p = reinterpret_cast<const uint8_t*>(file.data());
  const uint32_t head = config::crc32(p, 12);
  return config::crc32(p + kStationsHeaderSize, file.size() - kStationsHeaderSize, head);
}

}  // namespace

const char* stationErrorId(StationError e) {
  switch (e) {
    case StationError::None:
      return "ok";
    case StationError::InvalidName:
      return "invalid_name";
    case StationError::InvalidUrl:
      return "invalid_url";
    case StationError::UrlCredentials:
      return "url_credentials";
    case StationError::DuplicateUrl:
      return "duplicate_url";
    case StationError::Full:
      return "stations_full";
    case StationError::NotFound:
      return "station_not_found";
    case StationError::InvalidPosition:
      return "invalid_position";
  }
  return "unknown";
}

const char* stationDecodeId(StationDecode d) {
  switch (d) {
    case StationDecode::Ok:
      return "ok";
    case StationDecode::Truncated:
      return "truncated";
    case StationDecode::TooLarge:
      return "too_large";
    case StationDecode::TrailingData:
      return "trailing_data";
    case StationDecode::BadMagic:
      return "bad_magic";
    case StationDecode::UnsupportedVersion:
      return "unsupported_version";
    case StationDecode::BadHeader:
      return "bad_header";
    case StationDecode::CrcMismatch:
      return "crc_mismatch";
    case StationDecode::BadStructure:
      return "bad_structure";
  }
  return "unknown";
}

StationError checkName(const std::string& name) {
  if (name.empty() || name.size() > kNameMaxBytes) return StationError::InvalidName;
  if (name.front() == ' ' || name.back() == ' ') return StationError::InvalidName;
  return cleanUtf8(name) ? StationError::None : StationError::InvalidName;
}

StationError checkUrl(const std::string& url) {
  const size_t scheme = url.compare(0, 8, "https://") == 0 ? 8 : url.compare(0, 7, "http://") == 0 ? 7 : 0;
  if (scheme == 0) return StationError::InvalidUrl;
  const size_t end = url.find_first_of("/?#", scheme);
  const std::string authority = url.substr(scheme, end == std::string::npos ? std::string::npos : end - scheme);
  if (authority.find('@') != std::string::npos) return StationError::UrlCredentials;
  if (url.size() > kUrlMaxBytes || !audio::validUrl(url.c_str())) return StationError::InvalidUrl;
  if (url.find('\\') != std::string::npos) return StationError::InvalidUrl;
  std::string host = authority;
  std::string port;
  if (!authority.empty() && authority[0] == '[') {  // IPv6 literal
    const size_t close = authority.find(']');
    if (close == std::string::npos || close < 3) return StationError::InvalidUrl;
    for (size_t i = 1; i < close; ++i) {
      const char c = authority[i];
      if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F') || c == ':' || c == '.')) {
        return StationError::InvalidUrl;
      }
    }
    host = authority.substr(0, close + 1);
    const std::string rest = authority.substr(close + 1);
    if (!rest.empty()) {
      if (rest[0] != ':') return StationError::InvalidUrl;
      port = rest.substr(1);
      if (!validPort(port)) return StationError::InvalidUrl;
    }
    return StationError::None;
  }
  const size_t colon = authority.find(':');
  if (colon != std::string::npos) {
    host = authority.substr(0, colon);
    port = authority.substr(colon + 1);
    if (!validPort(port)) return StationError::InvalidUrl;
  }
  if (host.empty() || host.front() == '.' || host.front() == '-') return StationError::InvalidUrl;
  for (char c : host) {
    if (!hostChar(c)) return StationError::InvalidUrl;
  }
  return StationError::None;
}

const Station* StationList::find(uint32_t id) const {
  const int i = indexOf(id);
  return i < 0 ? nullptr : &items_[static_cast<size_t>(i)];
}

int StationList::indexOf(uint32_t id) const {
  for (size_t i = 0; i < items_.size(); ++i) {
    if (items_[i].id == id) return static_cast<int>(i);
  }
  return -1;
}

StationError StationList::add(const std::string& name, const std::string& url, uint32_t* id) {
  StationError e = checkName(name);
  if (e == StationError::None) e = checkUrl(url);
  if (e != StationError::None) return e;
  for (const Station& s : items_) {
    if (s.url == url) return StationError::DuplicateUrl;
  }
  if (items_.size() >= kMaxStations || nextId_ == kIdExhausted) return StationError::Full;
  Station s;
  s.id = nextId_++;
  s.name = name;
  s.url = url;
  items_.push_back(std::move(s));
  if (id != nullptr) *id = items_.back().id;
  return StationError::None;
}

StationError StationList::update(uint32_t id, const std::string* name, const std::string* url,
                                 const int64_t* position, bool* changed) {
  if (changed != nullptr) *changed = false;
  const int at = indexOf(id);
  if (at < 0) return StationError::NotFound;
  if (name != nullptr && checkName(*name) != StationError::None) return StationError::InvalidName;
  if (url != nullptr) {
    const StationError e = checkUrl(*url);
    if (e != StationError::None) return e;
    for (const Station& s : items_) {
      if (s.id != id && s.url == *url) return StationError::DuplicateUrl;
    }
  }
  if (position != nullptr && (*position < 0 || *position >= static_cast<int64_t>(items_.size()))) {
    return StationError::InvalidPosition;
  }
  Station s = items_[static_cast<size_t>(at)];
  bool diff = false;
  if (name != nullptr && s.name != *name) {
    s.name = *name;
    diff = true;
  }
  if (url != nullptr && s.url != *url) {
    s.url = *url;
    diff = true;
  }
  const size_t to = position != nullptr ? static_cast<size_t>(*position) : static_cast<size_t>(at);
  if (to != static_cast<size_t>(at)) diff = true;
  if (!diff) return StationError::None;
  items_.erase(items_.begin() + at);
  items_.insert(items_.begin() + static_cast<std::ptrdiff_t>(to), std::move(s));
  if (changed != nullptr) *changed = true;
  return StationError::None;
}

StationError StationList::remove(uint32_t id) {
  const int at = indexOf(id);
  if (at < 0) return StationError::NotFound;
  items_.erase(items_.begin() + at);
  return StationError::None;
}

void StationList::clear() {
  items_.clear();
  nextId_ = 1;
}

std::string encodeStations(const StationList& list) {
  std::string payload = "next=" + std::to_string(list.nextId_) + "\n";
  for (const Station& s : list.items_) payload += std::to_string(s.id) + "\t" + s.url + "\t" + s.name + "\n";
  std::string file;
  file.append(kMagic, sizeof(kMagic));
  put16(file, kStationsVersion);
  put16(file, static_cast<uint16_t>(kStationsHeaderSize));
  put32(file, static_cast<uint32_t>(payload.size()));
  put32(file, 0);  // CRC placeholder
  file += payload;
  const uint32_t crc = fileCrc(file);
  for (int i = 0; i < 4; ++i) file[12 + i] = static_cast<char>((crc >> (8 * i)) & 0xFF);
  return file;
}

StationDecode decodeStations(const std::string& file, StationList& out) {
  out.clear();
  if (file.size() < kStationsHeaderSize) return StationDecode::Truncated;
  if (std::memcmp(file.data(), kMagic, sizeof(kMagic)) != 0) return StationDecode::BadMagic;
  if (get(file, 4, 2) != kStationsVersion) return StationDecode::UnsupportedVersion;
  if (get(file, 6, 2) != kStationsHeaderSize) return StationDecode::BadHeader;
  const uint32_t len = get(file, 8, 4);
  if (len > kMaxPayload) return StationDecode::TooLarge;
  if (file.size() < kStationsHeaderSize + len) return StationDecode::Truncated;
  if (file.size() > kStationsHeaderSize + len) return StationDecode::TrailingData;
  if (get(file, 12, 4) != fileCrc(file)) return StationDecode::CrcMismatch;

  StationList list;
  const std::string payload = file.substr(kStationsHeaderSize);
  if (payload.empty() || payload.back() != '\n') return StationDecode::BadStructure;
  size_t pos = 0;
  bool first = true;
  uint32_t next = 0;
  uint32_t maxId = 0;
  while (pos < payload.size()) {
    const size_t nl = payload.find('\n', pos);
    const std::string line = payload.substr(pos, nl - pos);
    pos = nl + 1;
    if (first) {
      first = false;
      if (line.compare(0, 5, "next=") != 0 || !parseId(line.substr(5), next)) return StationDecode::BadStructure;
      continue;
    }
    const size_t t1 = line.find('\t');
    const size_t t2 = t1 == std::string::npos ? std::string::npos : line.find('\t', t1 + 1);
    if (t2 == std::string::npos) return StationDecode::BadStructure;
    Station s;
    if (!parseId(line.substr(0, t1), s.id) || s.id == kIdExhausted) return StationDecode::BadStructure;
    s.url = line.substr(t1 + 1, t2 - t1 - 1);
    s.name = line.substr(t2 + 1);
    if (checkUrl(s.url) != StationError::None || checkName(s.name) != StationError::None) {
      return StationDecode::BadStructure;
    }
    if (list.items_.size() >= kMaxStations || list.find(s.id) != nullptr) return StationDecode::BadStructure;
    for (const Station& o : list.items_) {
      if (o.url == s.url) return StationDecode::BadStructure;
    }
    if (s.id > maxId) maxId = s.id;
    list.items_.push_back(std::move(s));
  }
  if (first || next <= maxId) return StationDecode::BadStructure;
  list.nextId_ = next;
  out = std::move(list);
  return StationDecode::Ok;
}

}  // namespace voxone::radio
