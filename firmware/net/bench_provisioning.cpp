#include "net/bench_provisioning.h"

#if defined(VOXONE_BENCH_PROVISIONING) && VOXONE_BENCH_PROVISIONING

#include <cstdio>
#include <cstring>
#include <utility>

namespace voxone::net::bench {

namespace {

int hexValue(char c) {
  if (c >= '0' && c <= '9') return c - '0';
  if (c >= 'a' && c <= 'f') return c - 'a' + 10;
  if (c >= 'A' && c <= 'F') return c - 'A' + 10;
  return -1;
}

// Decodes `len` hex chars into `out` (capacity `cap`). Returns false on odd length, bad digit
// or overflow; `written` is set either way so the caller can wipe.
Error decodeHex(const char* in, size_t len, uint8_t* out, size_t cap, size_t& written, Error tooLong) {
  written = 0;
  if (len % 2 != 0) return Error::BadHex;
  if (len / 2 > cap) return tooLong;
  for (size_t i = 0; i < len; i += 2) {
    const int hi = hexValue(in[i]);
    const int lo = hexValue(in[i + 1]);
    if (hi < 0 || lo < 0) return Error::BadHex;
    out[written++] = static_cast<uint8_t>(hi << 4 | lo);
  }
  return Error::None;
}

bool allHex(const uint8_t* p, size_t n) {
  for (size_t i = 0; i < n; ++i) {
    if (hexValue(static_cast<char>(p[i])) < 0) return false;
  }
  return true;
}

Error validate(const Credentials& c) {
  if (c.ssidLen < 1 || c.ssidLen > kMaxSsid) return Error::SsidLength;
  if (std::memchr(c.ssid, 0, c.ssidLen) != nullptr) return Error::SsidChars;
  if (c.passwordLen == 0) return Error::None;  // open network
  if (c.passwordLen == kMaxPassword) return allHex(c.password, c.passwordLen) ? Error::None : Error::PasswordChars;
  if (c.passwordLen < 8 || c.passwordLen > kMaxPassword - 1) return Error::PasswordLength;
  for (size_t i = 0; i < c.passwordLen; ++i) {
    if (c.password[i] < 0x20 || c.password[i] > 0x7E) return Error::PasswordChars;
  }
  return Error::None;
}

}  // namespace

const char* netParseId(NetParse p) {
  switch (p) {
    case NetParse::NotNet:
      return "unknown_command";
    case NetParse::Ok:
      return "ok";
    case NetParse::BadFormat:
      return "bad_format";
    case NetParse::BadDuration:
      return "bad_duration";
  }
  return "unknown";
}

NetParse parseNetLine(const char* line, size_t len, uint32_t& dropMs) {
  dropMs = 0;
  if (len > 0 && line[len - 1] == '\r') --len;
  constexpr size_t kCmd = sizeof(kNetCommand) - 1;
  if (len < kCmd || std::memcmp(line, kNetCommand, kCmd) != 0 || (len > kCmd && line[kCmd] != ' ')) {
    return NetParse::NotNet;
  }
  static constexpr char kDrop[] = " drop ";
  constexpr size_t kDropLen = sizeof(kDrop) - 1;
  if (len <= kCmd + kDropLen || std::memcmp(line + kCmd, kDrop, kDropLen) != 0) return NetParse::BadFormat;
  const char* arg = line + kCmd + kDropLen;
  const size_t argLen = len - kCmd - kDropLen;
  if (argLen > 6) return NetParse::BadDuration;
  uint32_t v = 0;
  for (size_t i = 0; i < argLen; ++i) {
    if (arg[i] < '0' || arg[i] > '9') return NetParse::BadDuration;
    v = v * 10 + static_cast<uint32_t>(arg[i] - '0');
  }
  if (v == 0 || v > kMaxDropMs) return NetParse::BadDuration;
  dropMs = v;
  return NetParse::Ok;
}

void secureZero(void* p, size_t n) {
  volatile uint8_t* v = static_cast<volatile uint8_t*>(p);
  while (n--) *v++ = 0;
}

void Credentials::wipe() {
  secureZero(ssid, sizeof(ssid));
  secureZero(password, sizeof(password));
  ssidLen = 0;
  passwordLen = 0;
}

const char* errorId(Error e) {
  switch (e) {
    case Error::None:
      return "ok";
    case Error::UnknownCommand:
      return "unknown_command";
    case Error::BadFormat:
      return "bad_format";
    case Error::BadHex:
      return "bad_hex";
    case Error::SsidLength:
      return "ssid_length";
    case Error::SsidChars:
      return "ssid_chars";
    case Error::PasswordLength:
      return "password_length";
    case Error::PasswordChars:
      return "password_chars";
    case Error::LineTooLong:
      return "line_too_long";
    case Error::AlreadyStarted:
      return "already_started";
    case Error::StartFailed:
      return "start_failed";
  }
  return "unknown";
}

Error parseLine(const char* line, size_t len, Credentials& out) {
  out.wipe();
  if (len > 0 && line[len - 1] == '\r') --len;
  constexpr size_t kCmd = sizeof(kCommand) - 1;
  if (len < kCmd || std::memcmp(line, kCommand, kCmd) != 0 || (len > kCmd && line[kCmd] != ' ')) {
    return Error::UnknownCommand;
  }
  // "VXWIFI1 <ssid> <password>": exactly two separators, the second may end the line (open network).
  if (len == kCmd) return Error::BadFormat;
  const char* ssid = line + kCmd + 1;
  const char* end = line + len;
  const char* sep = static_cast<const char*>(std::memchr(ssid, ' ', static_cast<size_t>(end - ssid)));
  if (sep == nullptr) return Error::BadFormat;
  const char* pass = sep + 1;
  if (std::memchr(pass, ' ', static_cast<size_t>(end - pass)) != nullptr) return Error::BadFormat;

  Error e = decodeHex(ssid, static_cast<size_t>(sep - ssid), out.ssid, kMaxSsid, out.ssidLen, Error::SsidLength);
  if (e == Error::None) {
    e = decodeHex(pass, static_cast<size_t>(end - pass), out.password, kMaxPassword, out.passwordLen,
                  Error::PasswordLength);
  }
  if (e == Error::None) e = validate(out);
  if (e != Error::None) out.wipe();
  return e;
}

Console::Console(Start start, Reply reply, Other other)
    : start_(std::move(start)), reply_(std::move(reply)), other_(std::move(other)) {
  secureZero(line_, sizeof(line_));
  creds_.wipe();
}

Console::~Console() {
  secureZero(line_, sizeof(line_));
  creds_.wipe();
}

bool Console::clean() const {
  for (char c : line_) {
    if (c != 0) return false;
  }
  for (uint8_t b : creds_.ssid) {
    if (b != 0) return false;
  }
  for (uint8_t b : creds_.password) {
    if (b != 0) return false;
  }
  return len_ == 0 && creds_.ssidLen == 0 && creds_.passwordLen == 0;
}

void Console::reply(Error e) {
  char msg[64];
  if (e == Error::None) {
    std::snprintf(msg, sizeof(msg), "PROV result=ok wifi=starting");
  } else {
    std::snprintf(msg, sizeof(msg), "PROV result=error code=%s", errorId(e));
  }
  reply_(msg);
}

void Console::feed(uint8_t byte) {
  if (byte == '\n') {
    finishLine();
    return;
  }
  if (overflow_) return;
  if (len_ < sizeof(line_)) {
    line_[len_++] = static_cast<char>(byte);
    return;
  }
  overflow_ = true;  // drop the rest of this line; never keep a partial secret around
  secureZero(line_, sizeof(line_));
  len_ = 0;
}

void Console::finishLine() {
  Error e = Error::None;
  bool silent = false;
  if (overflow_) {
    e = Error::LineTooLong;
  } else if (len_ == 0 || (len_ == 1 && line_[0] == '\r')) {
    silent = true;  // empty line
  } else {
    e = parseLine(line_, len_, creds_);
    if (e == Error::UnknownCommand && other_ && other_(line_, len_)) silent = true;  // handled elsewhere
    if (e == Error::None && attempted_) e = Error::AlreadyStarted;
    if (e == Error::None) {
      attempted_ = true;  // one attempt per boot; restart to retry
      if (!start_(creds_)) e = Error::StartFailed;
    }
  }
  creds_.wipe();
  secureZero(line_, sizeof(line_));
  len_ = 0;
  overflow_ = false;
  if (!silent) reply(e);
}

}  // namespace voxone::net::bench

#endif  // VOXONE_BENCH_PROVISIONING
