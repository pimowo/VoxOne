#include "net/ws_frame.h"

#include <cstring>

namespace voxone::net::ws {

namespace {

bool isControl(Opcode op) { return static_cast<uint8_t>(op) >= 8; }

bool knownOpcode(uint8_t op) { return op <= 2 || (op >= 8 && op <= 10); }

void wipeString(std::string& s) {
  volatile char* p = s.empty() ? nullptr : &s[0];
  for (size_t i = 0; i < s.size(); ++i) p[i] = 0;
  s.clear();
}

}  // namespace

void FrameParser::wipe() {
  wipeString(message_);
  wipeString(control_);
  std::memset(head_, 0, sizeof(head_));
  std::memset(mask_, 0, sizeof(mask_));
}

void FrameParser::fail(ParseEvent& ev, uint16_t code, const char* reason) {
  failed_ = true;
  ev.kind = ParseEvent::Kind::Error;
  ev.code = code;
  ev.reason = reason;
  wipe();
}

// Called whenever headLen_ reaches headNeed_. false: an event (error or empty frame) is in ev.
bool FrameParser::headerDone(ParseEvent& ev) {
  if (headNeed_ == 2) {
    const uint8_t b0 = head_[0], b1 = head_[1];
    if ((b0 & 0x70) != 0) {
      fail(ev, kCloseProtocol, "rsv_bits");
      return false;
    }
    if (!knownOpcode(b0 & 0x0F)) {
      fail(ev, kCloseProtocol, "bad_opcode");
      return false;
    }
    if ((b1 & 0x80) == 0) {
      fail(ev, kCloseProtocol, "unmasked");
      return false;
    }
    const uint8_t len7 = b1 & 0x7F;
    headNeed_ = 2 + (len7 == 126 ? 2 : len7 == 127 ? 8 : 0) + 4;
    return true;
  }
  fin_ = (head_[0] & 0x80) != 0;
  op_ = static_cast<Opcode>(head_[0] & 0x0F);
  const uint8_t len7 = head_[1] & 0x7F;
  uint64_t len = len7;
  size_t at = 2;
  if (len7 == 126) {
    len = (static_cast<uint64_t>(head_[2]) << 8) | head_[3];
    at = 4;
    if (len < 126) {
      fail(ev, kCloseProtocol, "length_encoding");
      return false;
    }
  } else if (len7 == 127) {
    len = 0;
    for (size_t k = 0; k < 8; ++k) len = (len << 8) | head_[2 + k];
    at = 10;
    if ((len >> 63) != 0 || len < 65536) {
      fail(ev, kCloseProtocol, "length_encoding");
      return false;
    }
  }
  std::memcpy(mask_, head_ + at, 4);
  if (isControl(op_)) {
    if (!fin_) {
      fail(ev, kCloseProtocol, "fragmented_control");
      return false;
    }
    if (len > kMaxControlPayload) {
      fail(ev, kCloseProtocol, "control_too_long");
      return false;
    }
    control_.clear();
  } else if (op_ == Opcode::Binary) {
    fail(ev, kCloseUnsupported, "binary");
    return false;
  } else if (op_ == Opcode::Text) {
    if (fragmented_) {
      fail(ev, kCloseProtocol, "unexpected_text");
      return false;
    }
    if (len > maxMessage_) {
      fail(ev, kCloseTooBig, "too_big");
      return false;
    }
    message_.clear();
  } else {  // continuation
    if (!fragmented_) {
      fail(ev, kCloseProtocol, "unexpected_continuation");
      return false;
    }
    if (len > maxMessage_ - message_.size()) {
      fail(ev, kCloseTooBig, "too_big");
      return false;
    }
  }
  left_ = len;
  pos_ = 0;
  inPayload_ = true;
  if (left_ == 0) return !finishFrame(ev);
  return true;
}

// The current frame is complete. true: an event is in ev.
bool FrameParser::finishFrame(ParseEvent& ev) {
  inPayload_ = false;
  headLen_ = 0;
  headNeed_ = 2;
  if (isControl(op_)) {
    if (op_ == Opcode::Close) {
      if (control_.size() == 1) {
        fail(ev, kCloseProtocol, "close_payload");
        return true;
      }
      uint16_t code = kCloseNoStatus;
      if (control_.size() >= 2) {
        code = static_cast<uint16_t>((static_cast<uint8_t>(control_[0]) << 8) | static_cast<uint8_t>(control_[1]));
        if (!validCloseCode(code)) {
          fail(ev, kCloseProtocol, "close_code");
          return true;
        }
        if (!validUtf8(control_.data() + 2, control_.size() - 2)) {
          fail(ev, kCloseInvalidData, "close_reason_utf8");
          return true;
        }
      }
      ev.closeCode = code;
      ev.payload = control_.size() >= 2 ? control_.substr(2) : std::string();
    } else {
      ev.payload = control_;
    }
    ev.kind = ParseEvent::Kind::Message;
    ev.op = op_;
    wipeString(control_);
    return true;
  }
  if (!fin_) {
    fragmented_ = true;
    return false;
  }
  fragmented_ = false;
  if (!validUtf8(message_.data(), message_.size())) {
    fail(ev, kCloseInvalidData, "utf8");
    return true;
  }
  ev.kind = ParseEvent::Kind::Message;
  ev.op = Opcode::Text;
  ev.payload = std::move(message_);
  message_.clear();
  return true;
}

size_t FrameParser::feed(const uint8_t* data, size_t n, ParseEvent& ev) {
  ev = ParseEvent{};
  if (failed_) {
    ev.kind = ParseEvent::Kind::Error;
    ev.code = kCloseProtocol;
    ev.reason = "failed";
    return 0;
  }
  size_t i = 0;
  while (i < n) {
    if (!inPayload_) {
      while (headLen_ < headNeed_ && i < n) head_[headLen_++] = data[i++];
      if (headLen_ < headNeed_) return i;
      if (!headerDone(ev)) return i;
      continue;
    }
    const uint64_t avail = n - i;
    const size_t take = static_cast<size_t>(left_ < avail ? left_ : avail);
    std::string& dst = isControl(op_) ? control_ : message_;
    for (size_t k = 0; k < take; ++k) dst.push_back(static_cast<char>(data[i + k] ^ mask_[(pos_ + k) & 3]));
    pos_ += take;
    left_ -= take;
    i += take;
    if (left_ == 0 && finishFrame(ev)) return i;
  }
  return i;
}

std::string encodeFrame(Opcode op, const char* payload, size_t n) {
  std::string f;
  f.reserve(n + 10);
  f.push_back(static_cast<char>(0x80 | static_cast<uint8_t>(op)));
  if (n < 126) {
    f.push_back(static_cast<char>(n));
  } else if (n <= 0xFFFF) {
    f.push_back(static_cast<char>(126));
    f.push_back(static_cast<char>((n >> 8) & 0xFF));
    f.push_back(static_cast<char>(n & 0xFF));
  } else {
    f.push_back(static_cast<char>(127));
    const uint64_t v = n;
    for (int s = 56; s >= 0; s -= 8) f.push_back(static_cast<char>((v >> s) & 0xFF));
  }
  f.append(payload, n);
  return f;
}

std::string encodeClose(uint16_t code, const char* reason) {
  std::string p;
  p.push_back(static_cast<char>(code >> 8));
  p.push_back(static_cast<char>(code & 0xFF));
  size_t len = reason != nullptr ? std::strlen(reason) : 0;
  if (len > kMaxControlPayload - 2) len = kMaxControlPayload - 2;  // VoxOne reasons are ASCII ids
  if (len > 0) p.append(reason, len);
  return encodeFrame(Opcode::Close, p.data(), p.size());
}

bool validCloseCode(uint16_t c) {
  return (c >= 1000 && c <= 1003) || (c >= 1007 && c <= 1014) || (c >= 3000 && c <= 4999);
}

bool validUtf8(const char* s, size_t n) {
  const auto* p = reinterpret_cast<const uint8_t*>(s);
  size_t i = 0;
  while (i < n) {
    const uint8_t c = p[i];
    if (c < 0x80) {
      ++i;
      continue;
    }
    size_t need;
    uint32_t cp;
    uint32_t min;
    if ((c & 0xE0) == 0xC0) {
      need = 1, cp = c & 0x1F, min = 0x80;
    } else if ((c & 0xF0) == 0xE0) {
      need = 2, cp = c & 0x0F, min = 0x800;
    } else if ((c & 0xF8) == 0xF0) {
      need = 3, cp = c & 0x07, min = 0x10000;
    } else {
      return false;
    }
    if (n - i <= need) return false;
    for (size_t k = 1; k <= need; ++k) {
      if ((p[i + k] & 0xC0) != 0x80) return false;
      cp = (cp << 6) | (p[i + k] & 0x3F);
    }
    if (cp < min || cp > 0x10FFFF || (cp >= 0xD800 && cp <= 0xDFFF)) return false;
    i += need + 1;
  }
  return true;
}

namespace {

constexpr char kB64[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

int b64Value(char c) {
  const char* p = std::strchr(kB64, c);
  return (c != '\0' && p != nullptr) ? static_cast<int>(p - kB64) : -1;
}

uint32_t rol(uint32_t v, int s) { return (v << s) | (v >> (32 - s)); }

}  // namespace

std::string base64(const uint8_t* d, size_t n) {
  std::string out;
  out.reserve((n + 2) / 3 * 4);
  for (size_t i = 0; i < n; i += 3) {
    const uint32_t v = (static_cast<uint32_t>(d[i]) << 16) | (i + 1 < n ? static_cast<uint32_t>(d[i + 1]) << 8 : 0) |
                       (i + 2 < n ? d[i + 2] : 0);
    out.push_back(kB64[(v >> 18) & 63]);
    out.push_back(kB64[(v >> 12) & 63]);
    out.push_back(i + 1 < n ? kB64[(v >> 6) & 63] : '=');
    out.push_back(i + 2 < n ? kB64[v & 63] : '=');
  }
  return out;
}

bool validClientKey(const std::string& k) {
  // 16 bytes -> 22 significant characters + "=="; the last one carries 2 data bits only.
  if (k.size() != 24 || k[22] != '=' || k[23] != '=') return false;
  for (size_t i = 0; i < 22; ++i) {
    if (b64Value(k[i]) < 0) return false;
  }
  return (b64Value(k[21]) & 0x0F) == 0;
}

void sha1(const uint8_t* data, size_t n, uint8_t out[20]) {
  uint32_t h[5] = {0x67452301u, 0xEFCDAB89u, 0x98BADCFEu, 0x10325476u, 0xC3D2E1F0u};
  const uint64_t bits = static_cast<uint64_t>(n) * 8;
  const size_t total = ((n + 8) / 64 + 1) * 64;
  uint8_t block[64];
  for (size_t off = 0; off < total; off += 64) {
    for (size_t k = 0; k < 64; ++k) {
      const size_t idx = off + k;
      uint8_t b;
      if (idx < n) {
        b = data[idx];
      } else if (idx == n) {
        b = 0x80;
      } else if (idx >= total - 8) {
        b = static_cast<uint8_t>(bits >> (8 * (total - 1 - idx)));
      } else {
        b = 0;
      }
      block[k] = b;
    }
    uint32_t w[80];
    for (int t = 0; t < 16; ++t) {
      w[t] = (static_cast<uint32_t>(block[4 * t]) << 24) | (static_cast<uint32_t>(block[4 * t + 1]) << 16) |
             (static_cast<uint32_t>(block[4 * t + 2]) << 8) | block[4 * t + 3];
    }
    for (int t = 16; t < 80; ++t) w[t] = rol(w[t - 3] ^ w[t - 8] ^ w[t - 14] ^ w[t - 16], 1);
    uint32_t a = h[0], b = h[1], c = h[2], d = h[3], e = h[4];
    for (int t = 0; t < 80; ++t) {
      uint32_t f, k;
      if (t < 20) {
        f = (b & c) | (~b & d), k = 0x5A827999u;
      } else if (t < 40) {
        f = b ^ c ^ d, k = 0x6ED9EBA1u;
      } else if (t < 60) {
        f = (b & c) | (b & d) | (c & d), k = 0x8F1BBCDCu;
      } else {
        f = b ^ c ^ d, k = 0xCA62C1D6u;
      }
      const uint32_t tmp = rol(a, 5) + f + e + k + w[t];
      e = d, d = c, c = rol(b, 30), b = a, a = tmp;
    }
    h[0] += a, h[1] += b, h[2] += c, h[3] += d, h[4] += e;
  }
  for (int i = 0; i < 5; ++i) {
    out[4 * i] = static_cast<uint8_t>(h[i] >> 24);
    out[4 * i + 1] = static_cast<uint8_t>(h[i] >> 16);
    out[4 * i + 2] = static_cast<uint8_t>(h[i] >> 8);
    out[4 * i + 3] = static_cast<uint8_t>(h[i]);
  }
}

std::string acceptKey(const std::string& key) {
  const std::string s = key + "258EAFA5-E914-47DA-95CA-C5AB0DC85B11";
  uint8_t d[20];
  sha1(reinterpret_cast<const uint8_t*>(s.data()), s.size(), d);
  return base64(d, sizeof(d));
}

}  // namespace voxone::net::ws
