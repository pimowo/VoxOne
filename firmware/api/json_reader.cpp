#include "api/json_reader.h"

#include <cstdint>
#include <cstring>

#include "auth/crypto.h"

namespace voxone::api {

namespace {

class Reader {
 public:
  explicit Reader(const std::string& s) : s_(s) {}

  void ws() {
    while (i_ < s_.size() && (s_[i_] == ' ' || s_[i_] == '\t' || s_[i_] == '\n' || s_[i_] == '\r')) ++i_;
  }
  bool eat(char c) {
    ws();
    if (i_ < s_.size() && s_[i_] == c) {
      ++i_;
      return true;
    }
    return false;
  }
  bool peek(char c) {
    ws();
    return i_ < s_.size() && s_[i_] == c;
  }
  bool literal(const char* word) {
    ws();
    const size_t n = std::strlen(word);
    if (s_.compare(i_, n, word) != 0) return false;
    i_ += n;
    return true;
  }
  bool end() {
    ws();
    return i_ == s_.size();
  }

  // -?(0|[1-9][0-9]*) with at most kJsonMaxDigits digits; a fraction or exponent is an error.
  bool integer(int64_t& out) {
    ws();
    const bool neg = i_ < s_.size() && s_[i_] == '-';
    if (neg) ++i_;
    size_t digits = 0;
    int64_t v = 0;
    while (i_ < s_.size() && s_[i_] >= '0' && s_[i_] <= '9') {
      if (digits == kJsonMaxDigits || (digits == 1 && v == 0)) return false;  // too long / leading zero
      v = v * 10 + (s_[i_] - '0');
      ++digits;
      ++i_;
    }
    if (digits == 0) return false;
    if (i_ < s_.size() && (s_[i_] == '.' || s_[i_] == 'e' || s_[i_] == 'E')) return false;
    out = neg ? -v : v;
    return true;
  }
  bool number() {
    ws();
    return i_ < s_.size() && (s_[i_] == '-' || (s_[i_] >= '0' && s_[i_] <= '9'));
  }

  bool string(std::string& out) {
    ws();
    if (i_ >= s_.size() || s_[i_] != '"') return false;
    ++i_;
    while (i_ < s_.size()) {
      const unsigned char c = static_cast<unsigned char>(s_[i_]);
      if (c == '"') {
        ++i_;
        return true;
      }
      if (c < 0x20) return false;
      if (c == '\\') {
        if (!escape(out)) return false;
        continue;
      }
      if (c < 0x80) {
        out.push_back(static_cast<char>(c));
        ++i_;
        continue;
      }
      if (!utf8(out)) return false;
    }
    return false;
  }

 private:
  bool hex4(uint32_t& v) {
    if (i_ + 4 > s_.size()) return false;
    v = 0;
    for (int k = 0; k < 4; ++k) {
      const char c = s_[i_++];
      v <<= 4;
      if (c >= '0' && c <= '9') {
        v |= static_cast<uint32_t>(c - '0');
      } else if (c >= 'a' && c <= 'f') {
        v |= static_cast<uint32_t>(c - 'a' + 10);
      } else if (c >= 'A' && c <= 'F') {
        v |= static_cast<uint32_t>(c - 'A' + 10);
      } else {
        return false;
      }
    }
    return true;
  }

  static void put(std::string& out, uint32_t cp) {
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

  bool escape(std::string& out) {
    if (++i_ >= s_.size()) return false;
    const char e = s_[i_++];
    switch (e) {
      case '"':
      case '\\':
      case '/':
        out.push_back(e);
        return true;
      case 'b':
        out.push_back('\b');
        return true;
      case 'f':
        out.push_back('\f');
        return true;
      case 'n':
        out.push_back('\n');
        return true;
      case 'r':
        out.push_back('\r');
        return true;
      case 't':
        out.push_back('\t');
        return true;
      case 'u': {
        uint32_t cp = 0;
        if (!hex4(cp)) return false;
        if (cp >= 0xDC00 && cp <= 0xDFFF) return false;  // lone low surrogate
        if (cp >= 0xD800 && cp <= 0xDBFF) {
          uint32_t lo = 0;
          if (i_ + 2 > s_.size() || s_[i_] != '\\' || s_[i_ + 1] != 'u') return false;
          i_ += 2;
          if (!hex4(lo) || lo < 0xDC00 || lo > 0xDFFF) return false;
          cp = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00);
        }
        put(out, cp);
        return true;
      }
      default:
        return false;
    }
  }

  // One raw multi-byte UTF-8 sequence, validated (no overlongs, surrogates or > U+10FFFF).
  bool utf8(std::string& out) {
    const unsigned char c = static_cast<unsigned char>(s_[i_]);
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
    if (i_ + n >= s_.size()) return false;
    for (size_t k = 1; k <= n; ++k) {
      const unsigned char d = static_cast<unsigned char>(s_[i_ + k]);
      if ((d & 0xC0) != 0x80) return false;
      cp = (cp << 6) | (d & 0x3F);
    }
    if ((n == 2 && cp < 0x800) || (n == 3 && cp < 0x10000) || cp > 0x10FFFF || (cp >= 0xD800 && cp <= 0xDFFF)) {
      return false;
    }
    out.append(s_, i_, n + 1);
    i_ += n + 1;
    return true;
  }

  const std::string& s_;
  size_t i_ = 0;
};

}  // namespace

bool JsonObject::parse(const std::string& text) {
  wipe();
  Reader r(text);
  bool ok = r.eat('{');
  if (ok && !r.eat('}')) {
    while (ok) {
      JsonField f;
      if (!r.string(f.key) || !r.eat(':')) {
        ok = false;
        break;
      }
      if (r.peek('"')) {
        f.type = JsonField::Type::String;
        ok = r.string(f.str);
      } else if (r.literal("null")) {
        f.type = JsonField::Type::Null;
      } else if (r.literal("true")) {
        f.type = JsonField::Type::Bool;
        f.boolean = true;
      } else if (r.literal("false")) {
        f.type = JsonField::Type::Bool;
      } else if (r.number()) {
        f.type = JsonField::Type::Integer;
        ok = r.integer(f.integer);
      } else {
        ok = false;
      }
      if (ok && (find(f.key.c_str()) != nullptr || f.key.find('\0') != std::string::npos ||
                 fields_.size() >= kJsonMaxKeys)) {
        ok = false;
      }
      if (!ok) {
        auth::secureWipe(f.str);
        break;
      }
      fields_.push_back(std::move(f));
      if (r.eat('}')) break;
      if (!r.eat(',')) ok = false;
    }
  }
  if (ok) ok = r.end();
  if (!ok) wipe();
  return ok;
}

const JsonField* JsonObject::find(const char* key) const {
  for (const JsonField& f : fields_) {
    if (f.key == key) return &f;
  }
  return nullptr;
}

bool JsonObject::onlyKeys(const char* const* allowed) const {
  for (const JsonField& f : fields_) {
    bool known = false;
    for (const char* const* a = allowed; *a != nullptr; ++a) {
      if (f.key == *a) known = true;
    }
    if (!known) return false;
  }
  return true;
}

void JsonObject::wipe() {
  for (JsonField& f : fields_) {
    auth::secureWipe(f.str);
    auth::secureWipe(f.key);
  }
  fields_.clear();
}

}  // namespace voxone::api
