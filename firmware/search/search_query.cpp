#include "search/search_query.h"

namespace voxone::search {

namespace {

int hexValue(char c) {
  if (c >= '0' && c <= '9') return c - '0';
  if (c >= 'a' && c <= 'f') return c - 'a' + 10;
  if (c >= 'A' && c <= 'F') return c - 'A' + 10;
  return -1;
}

// application/x-www-form-urlencoded value: '+' = space, %XX escapes.
bool percentDecode(const std::string& in, std::string& out) {
  out.clear();
  for (size_t i = 0; i < in.size(); ++i) {
    const char c = in[i];
    if (c == '+') {
      out.push_back(' ');
    } else if (c == '%') {
      if (i + 2 >= in.size()) return false;
      const int hi = hexValue(in[i + 1]);
      const int lo = hexValue(in[i + 2]);
      if (hi < 0 || lo < 0) return false;
      out.push_back(static_cast<char>(hi * 16 + lo));
      i += 2;
    } else {
      out.push_back(c);
    }
  }
  return true;
}

// Decimal 1..4294967295 without leading zeros.
bool parseId(const std::string& s, uint32_t& out) {
  if (s.empty() || s.size() > 10 || s[0] == '0') return false;
  uint64_t v = 0;
  for (char c : s) {
    if (c < '0' || c > '9') return false;
    v = v * 10 + static_cast<uint64_t>(c - '0');
  }
  if (v > 0xFFFFFFFFull) return false;
  out = static_cast<uint32_t>(v);
  return true;
}

// Decodes one code point at s[i]; returns its length (0 = invalid).
size_t utf8At(const std::string& s, size_t i, uint32_t& cp) {
  const auto b = [&](size_t k) { return static_cast<uint8_t>(s[k]); };
  const uint8_t c = b(i);
  size_t n;
  if (c < 0x80) {
    cp = c;
    return 1;
  } else if (c >= 0xC2 && c <= 0xDF) {
    n = 2;
    cp = c & 0x1F;
  } else if (c >= 0xE0 && c <= 0xEF) {
    n = 3;
    cp = c & 0x0F;
  } else if (c >= 0xF0 && c <= 0xF4) {
    n = 4;
    cp = c & 0x07;
  } else {
    return 0;
  }
  if (i + n > s.size()) return 0;
  for (size_t k = 1; k < n; ++k) {
    if ((b(i + k) & 0xC0) != 0x80) return 0;
    cp = (cp << 6) | (b(i + k) & 0x3F);
  }
  if ((n == 3 && cp < 0x800) || (n == 4 && (cp < 0x10000 || cp > 0x10FFFF)) || (cp >= 0xD800 && cp <= 0xDFFF)) {
    return 0;
  }
  return n;
}

bool controlCode(uint32_t cp) { return cp < 0x20 || cp == 0x7F || (cp >= 0x80 && cp <= 0x9F); }

}  // namespace

const char* queryErrorId(QueryError e) {
  switch (e) {
    case QueryError::None:
      return "none";
    case QueryError::Missing:
      return "missing";
    case QueryError::Empty:
      return "empty";
    case QueryError::TooLong:
      return "too_long";
    case QueryError::BadUtf8:
      return "bad_utf8";
    case QueryError::BadCountry:
      return "bad_country";
    case QueryError::BadSyntax:
      return "bad_syntax";
  }
  return "unknown";
}

bool validUtf8(const std::string& s) {
  uint32_t cp = 0;
  for (size_t i = 0; i < s.size();) {
    const size_t n = utf8At(s, i, cp);
    if (n == 0) return false;
    i += n;
  }
  return true;
}

size_t utf8Prefix(const std::string& s, size_t maxBytes) {
  if (s.size() <= maxBytes) return s.size();
  size_t end = maxBytes;
  while (end > 0 && (static_cast<uint8_t>(s[end]) & 0xC0) == 0x80) --end;
  return end;
}

QueryError normaliseQuery(const std::string& decoded, std::string& out) {
  out.clear();
  if (decoded.size() > kQueryStringMax) return QueryError::TooLong;
  bool space = false;
  uint32_t cp = 0;
  for (size_t i = 0; i < decoded.size();) {
    const size_t n = utf8At(decoded, i, cp);
    if (n == 0 || (controlCode(cp) && cp != '\t')) return QueryError::BadUtf8;
    if (cp == ' ' || cp == '\t') {
      space = !out.empty();
    } else {
      if (space) out.push_back(' ');
      space = false;
      out.append(decoded, i, n);
    }
    i += n;
  }
  if (out.empty()) return QueryError::Empty;
  if (out.size() > kQueryMaxBytes) {
    out.clear();
    return QueryError::TooLong;
  }
  return QueryError::None;
}

QueryError parseSearchRequest(const std::string& raw, SearchRequest& out) {
  out = SearchRequest{};
  if (raw.size() > kQueryStringMax) return QueryError::BadSyntax;
  bool haveQ = false;
  bool haveCountry = false;
  bool haveId = false;
  std::string qValue;
  std::string country;
  std::string idValue;
  size_t start = 0;
  while (start < raw.size()) {
    size_t end = raw.find('&', start);
    if (end == std::string::npos) end = raw.size();
    const std::string part = raw.substr(start, end - start);
    start = end + 1;
    if (part.empty()) continue;
    const size_t eq = part.find('=');
    std::string key;
    std::string value;
    if (!percentDecode(part.substr(0, eq), key)) return QueryError::BadSyntax;
    if (eq != std::string::npos && !percentDecode(part.substr(eq + 1), value)) return QueryError::BadSyntax;
    if (key == "q" && !haveQ) {
      haveQ = true;
      qValue = value;
    } else if (key == "country" && !haveCountry) {
      haveCountry = true;
      country = value;
    } else if (key == "id" && !haveId) {
      haveId = true;
      idValue = value;
    } else {
      return QueryError::BadSyntax;
    }
  }
  if (haveId) {
    if (haveQ || haveCountry || !parseId(idValue, out.id)) return QueryError::BadSyntax;
    out.poll = true;
    return QueryError::None;
  }
  if (!haveQ) return QueryError::Missing;
  const QueryError e = normaliseQuery(qValue, out.query.text);
  if (e != QueryError::None) return e;
  if (!country.empty() && country != "ALL" && country != "all") {
    if (country.size() != 2) return QueryError::BadCountry;
    for (char& c : country) {
      if (c >= 'a' && c <= 'z') c = static_cast<char>(c - 'a' + 'A');
      if (c < 'A' || c > 'Z') return QueryError::BadCountry;
    }
    out.query.country = country;
  }
  return QueryError::None;
}

std::string urlEncode(const std::string& s) {
  static const char kHex[] = "0123456789ABCDEF";
  std::string out;
  out.reserve(s.size() * 3);
  for (char ch : s) {
    const uint8_t c = static_cast<uint8_t>(ch);
    if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-' || c == '.' ||
        c == '_' || c == '~') {
      out.push_back(static_cast<char>(c));
    } else {
      out.push_back('%');
      out.push_back(kHex[c >> 4]);
      out.push_back(kHex[c & 0x0F]);
    }
  }
  return out;
}

std::string upstreamPath(const Query& q) {
  std::string p = "/json/stations/search?name=" + urlEncode(q.text) + "&limit=" + std::to_string(kMaxResults) +
                  "&hidebroken=true&order=clickcount&reverse=true";
  if (!q.country.empty()) p += "&countrycode=" + q.country;
  return p;
}

}  // namespace voxone::search
