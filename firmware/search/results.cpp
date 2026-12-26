#include "search/results.h"

#include "audio/audio_engine.h"
#include "radio/station_list.h"
#include "search/search_query.h"

namespace voxone::search {

namespace {

constexpr size_t kFieldMax = 1024;  // decoded bytes kept per captured string (longer = invalid)

enum class Field : uint8_t { None, Uuid, Name, Url, UrlResolved, Country, CountryCode, Codec, Tags, Bitrate, Hls,
                             LastCheckOk };

Field fieldOf(const std::string& k) {
  if (k == "stationuuid") return Field::Uuid;
  if (k == "name") return Field::Name;
  if (k == "url") return Field::Url;
  if (k == "url_resolved") return Field::UrlResolved;
  if (k == "country") return Field::Country;
  if (k == "countrycode") return Field::CountryCode;
  if (k == "codec") return Field::Codec;
  if (k == "tags") return Field::Tags;
  if (k == "bitrate") return Field::Bitrate;
  if (k == "hls") return Field::Hls;
  if (k == "lastcheckok") return Field::LastCheckOk;
  return Field::None;
}

struct Record {
  std::string s[9];  // by Field index 1..8
  bool valid[9] = {};
  int64_t bitrate = -1;
  int64_t hls = -1;
  int64_t lastCheckOk = -1;
};

void appendUtf8(std::string& out, uint32_t cp) {
  if (cp < 0x80) {
    out.push_back(static_cast<char>(cp));
  } else if (cp < 0x800) {
    out.push_back(static_cast<char>(0xC0 | (cp >> 6)));
    out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
  } else if (cp < 0x10000) {
    out.push_back(static_cast<char>(0xE0 | (cp >> 12)));
    out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
    out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
  } else {
    out.push_back(static_cast<char>(0xF0 | (cp >> 18)));
    out.push_back(static_cast<char>(0x80 | ((cp >> 12) & 0x3F)));
    out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
    out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
  }
}

class Parser {
 public:
  explicit Parser(const std::string& t) : t_(t) {}

  ParseStatus run(std::vector<Result>& out, ParseStats& st) {
    ws();
    if (!peek('[')) return value(0) && end() ? ParseStatus::NotArray : ParseStatus::BadJson;
    ++p_;
    ws();
    if (peek(']')) {
      ++p_;
      return end() ? ParseStatus::Ok : ParseStatus::BadJson;
    }
    bool notObject = false;
    for (;;) {
      ws();
      if (peek('{')) {
        Record r;
        if (!object(1, &r)) return ParseStatus::BadJson;
        ++st.records;
        keep(r, out, st);
      } else {
        if (!value(1)) return ParseStatus::BadJson;
        notObject = true;
      }
      ws();
      if (peek(',')) {
        ++p_;
        continue;
      }
      if (peek(']')) {
        ++p_;
        break;
      }
      return ParseStatus::BadJson;
    }
    if (!end()) return ParseStatus::BadJson;
    return notObject ? ParseStatus::NotArray : ParseStatus::Ok;
  }

 private:
  bool end() {
    ws();
    return p_ == t_.size();
  }
  bool peek(char c) const { return p_ < t_.size() && t_[p_] == c; }
  void ws() {
    while (p_ < t_.size() && (t_[p_] == ' ' || t_[p_] == '\t' || t_[p_] == '\n' || t_[p_] == '\r')) ++p_;
  }

  bool literal(const char* w) {
    size_t i = 0;
    for (; w[i] != '\0'; ++i) {
      if (p_ + i >= t_.size() || t_[p_ + i] != w[i]) return false;
    }
    p_ += i;
    return true;
  }

  int hex4(uint32_t& v) {
    if (p_ + 4 > t_.size()) return -1;
    v = 0;
    for (size_t i = 0; i < 4; ++i) {
      const char c = t_[p_ + i];
      int d = -1;
      if (c >= '0' && c <= '9') d = c - '0';
      if (c >= 'a' && c <= 'f') d = c - 'a' + 10;
      if (c >= 'A' && c <= 'F') d = c - 'A' + 10;
      if (d < 0) return -1;
      v = v * 16 + static_cast<uint32_t>(d);
    }
    p_ += 4;
    return 0;
  }

  // String at p_ ('"'). out == nullptr: skip. ok = false: decodes to invalid UTF-8 (lone
  // surrogate, bad bytes) or longer than kFieldMax; the syntax may still be fine.
  bool string(std::string* out, bool* ok) {
    if (!peek('"')) return false;
    ++p_;
    bool good = true;
    std::string tmp;
    const size_t rawStart = p_;
    for (;;) {
      if (p_ >= t_.size()) return false;
      const char c = t_[p_];
      if (c == '"') {
        ++p_;
        break;
      }
      if (static_cast<uint8_t>(c) < 0x20) return false;
      if (c != '\\') {
        if (out != nullptr && tmp.size() < kFieldMax + 4) tmp.push_back(c);
        ++p_;
        continue;
      }
      ++p_;
      if (p_ >= t_.size()) return false;
      const char e = t_[p_++];
      uint32_t cp = 0;
      switch (e) {
        case '"': cp = '"'; break;
        case '\\': cp = '\\'; break;
        case '/': cp = '/'; break;
        case 'b': cp = 0x08; break;
        case 'f': cp = 0x0C; break;
        case 'n': cp = 0x0A; break;
        case 'r': cp = 0x0D; break;
        case 't': cp = 0x09; break;
        case 'u': {
          if (hex4(cp) != 0) return false;
          if (cp >= 0xD800 && cp <= 0xDBFF) {
            uint32_t lo = 0;
            if (p_ + 1 < t_.size() && t_[p_] == '\\' && t_[p_ + 1] == 'u') {
              p_ += 2;
              if (hex4(lo) != 0) return false;
              if (lo >= 0xDC00 && lo <= 0xDFFF) {
                cp = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00);
              } else {
                good = false;
              }
            } else {
              good = false;
            }
          } else if (cp >= 0xDC00 && cp <= 0xDFFF) {
            good = false;
          }
          break;
        }
        default:
          return false;
      }
      if (out != nullptr && good && tmp.size() < kFieldMax + 4) appendUtf8(tmp, cp);
    }
    // Raw bytes must be valid UTF-8 even in skipped strings (one well-formed document).
    if (!validUtf8(t_.substr(rawStart, p_ - 1 - rawStart))) return false;
    if (out != nullptr) {
      if (tmp.size() > kFieldMax || !validUtf8(tmp)) good = false;
      *out = good ? tmp : std::string();
    }
    if (ok != nullptr) *ok = good;
    return true;
  }

  // Number at p_; integer receives the value when it is an integer of <= 15 digits.
  bool number(int64_t* integer) {
    const size_t start = p_;
    if (peek('-')) ++p_;
    if (p_ >= t_.size()) return false;
    if (t_[p_] == '0') {
      ++p_;
    } else if (t_[p_] >= '1' && t_[p_] <= '9') {
      while (p_ < t_.size() && t_[p_] >= '0' && t_[p_] <= '9') ++p_;
    } else {
      return false;
    }
    bool isInt = true;
    if (peek('.')) {
      isInt = false;
      ++p_;
      const size_t d = p_;
      while (p_ < t_.size() && t_[p_] >= '0' && t_[p_] <= '9') ++p_;
      if (p_ == d) return false;
    }
    if (peek('e') || peek('E')) {
      isInt = false;
      ++p_;
      if (peek('+') || peek('-')) ++p_;
      const size_t d = p_;
      while (p_ < t_.size() && t_[p_] >= '0' && t_[p_] <= '9') ++p_;
      if (p_ == d) return false;
    }
    if (integer != nullptr && isInt && p_ - start <= 16) {
      int64_t v = 0;
      size_t i = start;
      const bool neg = t_[i] == '-';
      if (neg) ++i;
      for (; i < p_; ++i) v = v * 10 + (t_[i] - '0');
      *integer = neg ? -v : v;
    }
    return true;
  }

  bool object(size_t depth, Record* rec) {
    if (depth > kJsonDepthMax || !peek('{')) return false;
    ++p_;
    ws();
    if (peek('}')) {
      ++p_;
      return true;
    }
    for (;;) {
      ws();
      std::string key;
      bool keyOk = false;
      if (!string(&key, &keyOk)) return false;
      ws();
      if (!peek(':')) return false;
      ++p_;
      ws();
      const Field f = rec != nullptr && keyOk ? fieldOf(key) : Field::None;
      if (f == Field::Bitrate || f == Field::Hls || f == Field::LastCheckOk) {
        int64_t v = -1;
        if (peek('-') || (p_ < t_.size() && t_[p_] >= '0' && t_[p_] <= '9')) {
          if (!number(&v)) return false;
        } else if (!value(depth + 1)) {
          return false;
        }
        (f == Field::Bitrate ? rec->bitrate : f == Field::Hls ? rec->hls : rec->lastCheckOk) = v;
      } else if (f != Field::None && peek('"')) {
        const size_t i = static_cast<size_t>(f);
        bool ok = false;
        if (!string(&rec->s[i], &ok)) return false;
        rec->valid[i] = ok;
      } else if (!value(depth + 1)) {
        return false;
      }
      ws();
      if (peek(',')) {
        ++p_;
        continue;
      }
      if (peek('}')) {
        ++p_;
        return true;
      }
      return false;
    }
  }

  bool array(size_t depth) {
    if (depth > kJsonDepthMax || !peek('[')) return false;
    ++p_;
    ws();
    if (peek(']')) {
      ++p_;
      return true;
    }
    for (;;) {
      ws();
      if (!value(depth + 1)) return false;
      ws();
      if (peek(',')) {
        ++p_;
        continue;
      }
      if (peek(']')) {
        ++p_;
        return true;
      }
      return false;
    }
  }

  bool value(size_t depth) {
    if (depth > kJsonDepthMax) return false;
    ws();
    if (p_ >= t_.size()) return false;
    switch (t_[p_]) {
      case '{':
        return object(depth, nullptr);
      case '[':
        return array(depth);
      case '"':
        return string(nullptr, nullptr);
      case 't':
        return literal("true");
      case 'f':
        return literal("false");
      case 'n':
        return literal("null");
      default:
        return number(nullptr);
    }
  }

  void keep(Record& r, std::vector<Result>& out, ParseStats& st) {
    if (r.lastCheckOk == 0) {
      ++st.broken;
      return;
    }
    Result x;
    const auto text = [&](Field f) -> const std::string& {
      static const std::string kEmpty;
      const size_t i = static_cast<size_t>(f);
      return r.valid[i] ? r.s[i] : kEmpty;
    };
    x.name = cleanText(text(Field::Name), radio::kNameMaxBytes);
    bool local = false;
    for (Field f : {Field::UrlResolved, Field::Url}) {
      std::string u = cleanText(text(f), radio::kUrlMaxBytes + 1);
      if (u.empty() || radio::checkUrl(u) != radio::StationError::None) continue;
      if (localHost(u)) {
        local = true;
        continue;
      }
      x.url = std::move(u);
      break;
    }
    if (x.url.empty() || x.name.empty() || radio::checkName(x.name) != radio::StationError::None) {
      if (local && x.url.empty()) {
        ++st.local;
      } else {
        ++st.invalid;
      }
      return;
    }
    for (const Result& o : out) {
      if (o.url == x.url) {
        ++st.duplicate;
        return;
      }
    }
    if (out.size() >= kMaxResults) {
      ++st.overflow;
      return;
    }
    const std::string& uuid = text(Field::Uuid);
    bool uuidOk = uuid.size() == 36;
    for (char c : uuid) uuidOk = uuidOk && ((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || c == '-');
    if (uuidOk) x.uuid = uuid;
    x.country = cleanText(text(Field::Country), kCountryMaxBytes);
    const std::string& cc = text(Field::CountryCode);
    if (cc.size() == 2 && cc[0] >= 'A' && cc[0] <= 'Z' && cc[1] >= 'A' && cc[1] <= 'Z') x.countryCode = cc;
    std::string codec = cleanText(text(Field::Codec), kCodecMaxBytes);
    for (char c : codec) {
      const bool ok = (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '+' ||
                      c == '.' || c == '_' || c == ' ' || c == '-';
      if (!ok) {
        codec.clear();
        break;
      }
    }
    x.codec = codec;
    x.tags = cleanText(text(Field::Tags), kTagsMaxBytes);
    if (r.bitrate > 0 && r.bitrate <= 100000) x.bitrate = static_cast<uint32_t>(r.bitrate);
    x.hls = r.hls == 1 || audio::isHlsUrl(x.url.c_str());
    out.push_back(std::move(x));
    ++st.kept;
  }

  const std::string& t_;
  size_t p_ = 0;
};

uint32_t ipv4(const std::string& host, bool& ok) {
  ok = false;
  uint32_t v = 0;
  int parts = 0;
  size_t i = 0;
  while (parts < 4) {
    uint32_t octet = 0;
    size_t digits = 0;
    while (i < host.size() && host[i] >= '0' && host[i] <= '9' && digits < 4) {
      octet = octet * 10 + static_cast<uint32_t>(host[i] - '0');
      ++i;
      ++digits;
    }
    if (digits == 0 || digits > 3 || octet > 255) return 0;
    v = (v << 8) | octet;
    ++parts;
    if (parts < 4) {
      if (i >= host.size() || host[i] != '.') return 0;
      ++i;
    }
  }
  ok = i == host.size();
  return v;
}

}  // namespace

const char* parseStatusId(ParseStatus s) {
  switch (s) {
    case ParseStatus::Ok:
      return "ok";
    case ParseStatus::BadJson:
      return "bad_json";
    case ParseStatus::NotArray:
      return "not_array";
  }
  return "unknown";
}

std::string cleanText(const std::string& in, size_t maxBytes) {
  std::string out;
  bool space = false;
  for (size_t i = 0; i < in.size();) {
    const uint8_t c = static_cast<uint8_t>(in[i]);
    size_t n = c < 0x80 ? 1 : c < 0xE0 ? 2 : c < 0xF0 ? 3 : 4;
    if (i + n > in.size()) n = in.size() - i;
    uint32_t cp = c;
    if (n == 2) cp = ((c & 0x1Fu) << 6) | (static_cast<uint8_t>(in[i + 1]) & 0x3Fu);
    if (n == 3) {
      cp = ((c & 0x0Fu) << 12) | ((static_cast<uint8_t>(in[i + 1]) & 0x3Fu) << 6) |
           (static_cast<uint8_t>(in[i + 2]) & 0x3Fu);
    }
    // Zero-width and bidirectional formatting characters would let a name look like another.
    const bool format = (cp >= 0x200B && cp <= 0x200F) || (cp >= 0x202A && cp <= 0x202E) ||
                        (cp >= 0x2066 && cp <= 0x2069) || cp == 0xFEFF;
    const bool ctl = cp < 0x20 || cp == 0x7F || (n == 2 && cp >= 0x80 && cp <= 0x9F) || cp == 0x2028 || cp == 0x2029;
    if (format) {
      // dropped
    } else if (ctl || cp == ' ') {
      space = !out.empty();
    } else {
      if (space) out.push_back(' ');
      space = false;
      out.append(in, i, n);
    }
    i += n;
  }
  out.resize(utf8Prefix(out, maxBytes));
  while (!out.empty() && out.back() == ' ') out.pop_back();
  return out;
}

bool localHost(const std::string& url) {
  const size_t s = url.find("://");
  if (s == std::string::npos) return true;
  const size_t b = s + 3;
  size_t e = url.find_first_of("/?#", b);
  if (e == std::string::npos) e = url.size();
  std::string host = url.substr(b, e - b);
  if (!host.empty() && host[0] == '[') {
    const size_t close = host.find(']');
    std::string v6 = host.substr(1, close == std::string::npos ? std::string::npos : close - 1);
    for (char& c : v6) {
      if (c >= 'A' && c <= 'F') c = static_cast<char>(c - 'A' + 'a');
    }
    if (v6 == "::1" || v6 == "::" || v6.rfind("fc", 0) == 0 || v6.rfind("fd", 0) == 0 || v6.rfind("fe8", 0) == 0 ||
        v6.rfind("fe9", 0) == 0 || v6.rfind("fea", 0) == 0 || v6.rfind("feb", 0) == 0 || v6.rfind("::ffff:", 0) == 0) {
      return true;
    }
    return false;
  }
  const size_t colon = host.find(':');
  if (colon != std::string::npos) host.resize(colon);
  for (char& c : host) {
    if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
  }
  while (!host.empty() && host.back() == '.') host.pop_back();
  const auto endsWith = [&](const char* suffix) {
    const std::string x = suffix;
    return host.size() >= x.size() && host.compare(host.size() - x.size(), x.size(), x) == 0;
  };
  if (host.empty() || host == "localhost" || endsWith(".localhost") || endsWith(".local") || endsWith(".lan") ||
      endsWith(".home.arpa") || endsWith(".internal")) {
    return true;
  }
  bool ok = false;
  const uint32_t a = ipv4(host, ok);
  if (!ok) {
    // Bare digits / hex forms ("2130706433", "0x7f.1") are not hostnames the directory needs.
    bool numeric = true;
    for (char c : host) numeric = numeric && ((c >= '0' && c <= '9') || c == '.' || c == 'x');
    return numeric;
  }
  const auto in = [&](uint32_t net, int bits) { return (a >> (32 - bits)) == (net >> (32 - bits)); };
  return in(0x00000000, 8) || in(0x0A000000, 8) || in(0x7F000000, 8) || in(0xA9FE0000, 16) || in(0xAC100000, 12) ||
         in(0xC0A80000, 16) || in(0x64400000, 10) || a >= 0xE0000000;
}

ParseStatus parseResults(const std::string& body, std::vector<Result>& out, ParseStats* stats) {
  out.clear();
  ParseStats local;
  ParseStats& st = stats != nullptr ? *stats : local;
  st = ParseStats{};
  Parser p(body);
  const ParseStatus s = p.run(out, st);
  if (s != ParseStatus::Ok) {
    out.clear();
    st.kept = 0;
  }
  return s;
}

}  // namespace voxone::search
