// Lab-only Wi-Fi provisioning over the native USB console (voxone-bench, VOX-GEN2-06).
//
// Credentials are accepted into RAM for the current boot only: never echoed, logged, stored
// (NVS/LittleFS/files) or exposed over the network. The whole module exists only when the build
// sets VOXONE_BENCH_PROVISIONING=1 (platformio.ini [env:voxone-bench]); without it this header
// declares nothing and the .cpp compiles to an empty object.
//
// Protocol (one line, '\n' terminated, optional '\r' before it):
//   VXWIFI1 <ssid as hex> <password as hex>
// Exactly two single spaces; hex digits in either case. Hex keeps the line unambiguous for any
// SSID bytes (UTF-8, spaces) and any passphrase characters. One attempt per boot.
// Replies (never containing input): "PROV result=ok wifi=starting" or
//   "PROV result=error code=<unknown_command|bad_format|bad_hex|ssid_length|ssid_chars|
//    password_length|password_chars|line_too_long|already_started|start_failed>".
// SSID: 1..32 bytes, no NUL. Password: empty (open network), 8..63 printable ASCII (WPA2
// passphrase) or exactly 64 hex digits (raw PSK).
#pragma once

#if defined(VOXONE_BENCH_PROVISIONING) && VOXONE_BENCH_PROVISIONING

#include <cstddef>
#include <cstdint>
#include <functional>

namespace voxone::net::bench {

constexpr size_t kMaxSsid = 32;
constexpr size_t kMaxPassword = 64;
constexpr const char kCommand[] = "VXWIFI1";
constexpr size_t kMaxLine = (sizeof(kCommand) - 1) + 1 + 2 * kMaxSsid + 1 + 2 * kMaxPassword + 1;  // + '\r'
// Console line buffer: the longest provisioning line or another bench command (VXAUDIO1 play <URL>).
constexpr size_t kConsoleLineMax = 300;
static_assert(kConsoleLineMax >= kMaxLine, "console buffer must hold a provisioning line");

struct Credentials {
  uint8_t ssid[kMaxSsid];
  size_t ssidLen;
  uint8_t password[kMaxPassword];
  size_t passwordLen;
  void wipe();
};

enum class Error : uint8_t {
  None,
  UnknownCommand,
  BadFormat,
  BadHex,
  SsidLength,
  SsidChars,
  PasswordLength,
  PasswordChars,
  LineTooLong,
  AlreadyStarted,
  StartFailed,
};

const char* errorId(Error e);

// Lab-only Wi-Fi fault injection on the same console (VOX-GEN2-08 M3b-1):
//   VXNET1 drop <ms>   disconnect the station now and suppress reconnecting for <ms>
//                      (1..600000), then reconnect with the RAM credentials.
// Replies: "NET result=ok cmd=drop ms=<ms>" or "NET result=error code=<bad_format|
// bad_duration|not_connected>".
constexpr const char kNetCommand[] = "VXNET1";
constexpr uint32_t kMaxDropMs = 600000;

enum class NetParse : uint8_t { NotNet, Ok, BadFormat, BadDuration };

const char* netParseId(NetParse p);
// NotNet when the line is not a VXNET1 command.
NetParse parseNetLine(const char* line, size_t len, uint32_t& dropMs);

// Zeroes memory in a way the compiler may not drop.
void secureZero(void* p, size_t n);

// Parses one line without the '\n' (a trailing '\r' is accepted). `out` is wiped on every error.
Error parseLine(const char* line, size_t len, Credentials& out);

// Byte-wise console. Collects lines up to kConsoleLineMax, never echoes, wipes the line buffer
// and the decoded credentials after every line and in the destructor. Lines that are not
// VXWIFI1 go to `other` (another bench command set); it returns true when it handled the line
// (and replied itself) and must copy what it keeps. Otherwise: unknown_command.
class Console {
 public:
  using Start = std::function<bool(const Credentials&)>;  // must copy what it needs
  using Reply = std::function<void(const char*)>;
  using Other = std::function<bool(const char* line, size_t len)>;

  Console(Start start, Reply reply, Other other = nullptr);
  ~Console();
  Console(const Console&) = delete;
  Console& operator=(const Console&) = delete;

  void feed(uint8_t byte);
  bool attempted() const { return attempted_; }
  // True when no input byte and no decoded credential remains in the object (for tests).
  bool clean() const;

 private:
  void finishLine();
  void reply(Error e);

  Start start_;
  Reply reply_;
  Other other_;
  char line_[kConsoleLineMax];
  size_t len_ = 0;
  bool overflow_ = false;
  bool attempted_ = false;
  Credentials creds_{};
};

}  // namespace voxone::net::bench

#endif  // VOXONE_BENCH_PROVISIONING
