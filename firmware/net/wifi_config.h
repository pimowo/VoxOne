// Saved Wi-Fi network (VOX-GEN2-24, M4e): credentials, their validation and the GEN2 file
// <dir>/wifi.cfg. Pure C++, host-tested (test/test_wifi).
//
// Where the password lives: only in this file on the GEN2 LittleFS data partition, in plain
// text (a WPA2/WPA3 personal passphrase cannot be hashed: the driver needs it to derive the PSK),
// and in RAM while it is used. Never in NVS: the Wi-Fi driver runs with nvs_enable=0 and
// WIFI_STORAGE_RAM (net/wifi_esp.cpp), so nvs.net80211 is neither read nor written. The GEN2 data
// partition is not encrypted (docs/gen2/WIFI.md); a physical factory reset erases every sector
// of it, the file included.
//
// File format v1 (same header as hardware.cfg / user.cfg):
//   offset size  field
//   0      4     magic "VXWF"
//   4      2     format version (LE) = 1
//   6      2     header size (LE) = 16
//   8      4     payload length (LE), = 2 + ssid length + password length
//   12     4     CRC-32 (LE) over bytes 0..11 followed by the payload
//   16     n     payload: u8 ssid length (1..32), ssid bytes, u8 password length (0, 8..64),
//                password bytes. Binary: an SSID may hold any byte but NUL.
//
// Store rules (as user.cfg): load() never writes (no file = no network, nothing written); a
// leftover temp file is removed; an undecodable file is kept untouched (status "rejected") and
// the first save moves it to wifi.cfg.rejected (evidence) before writing; every save:
// validate -> temp -> read back -> rename -> swap in memory. Every buffer that held the
// password is wiped. Not thread-safe: the owner (the Wi-Fi manager, under the API lock)
// serialises access.
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>

#include "config/config_file.h"
#include "storage/file_system.h"

namespace voxone::net {

constexpr size_t kSsidMax = 32;
constexpr size_t kPassphraseMin = 8;
constexpr size_t kPassphraseMax = 63;
constexpr size_t kPskHexLength = 64;

struct WifiCredentials {
  std::string ssid;      // 1..32 bytes, no NUL
  std::string password;  // "" = open network, 8..63 printable ASCII, or 64 hex digits (raw PSK)

  WifiCredentials() = default;
  WifiCredentials(std::string s, std::string p) : ssid(std::move(s)), password(std::move(p)) {}
  WifiCredentials(const WifiCredentials&) = default;
  WifiCredentials& operator=(const WifiCredentials&) = default;
  ~WifiCredentials() { wipe(); }
  void wipe();  // zeroes both buffers, then clears them
  bool open() const { return password.empty(); }
  bool operator==(const WifiCredentials& o) const { return ssid == o.ssid && password == o.password; }
  bool operator!=(const WifiCredentials& o) const { return !(*this == o); }
};

enum class CredentialError : uint8_t { None, SsidLength, SsidChars, PasswordLength, PasswordChars };
const char* credentialErrorId(CredentialError e);

// Driver-level rules (802.11 + WPA passphrase): SSID 1..32 bytes without NUL; password empty,
// 8..63 printable ASCII (0x20..0x7E) or exactly 64 hex digits.
CredentialError validateCredentials(const WifiCredentials& c);
// Stricter rule for names typed in the portal / panel (UTF-8 text from a form): additionally
// valid UTF-8 without control characters (U+0000..U+001F, U+007F).
CredentialError validateTypedCredentials(const WifiCredentials& c);
bool validUtf8Text(const std::string& s);  // valid UTF-8, no C0 control characters, no DEL

constexpr uint16_t kWifiVersion = 1;
constexpr size_t kWifiMaxPayload = 2 + kSsidMax + kPskHexLength;
constexpr size_t kWifiMaxFileSize = config::kHeaderSize + kWifiMaxPayload;

// Canonical bytes; "" when the credentials are invalid (validateCredentials).
std::string encodeWifiConfig(const WifiCredentials& c);
// out is unchanged on error. Errors as for hardware.cfg (config::DecodeError); a payload that
// decodes but fails validateCredentials is BadStructure.
config::DecodeError decodeWifiConfig(const std::string& file, WifiCredentials& out);

enum class WifiLoad : uint8_t { NotLoaded, Ok, Missing, Rejected, ReadFailed, StorageUnavailable };
const char* wifiLoadId(WifiLoad s);

enum class WifiSave : uint8_t { Changed, Unchanged, Invalid, StorageUnavailable, StorageFailed };
const char* wifiSaveId(WifiSave s);

class WifiConfigStore {
 public:
  WifiConfigStore(storage::FileSystem* fs, std::string dir);

  void load();
  WifiLoad loadStatus() const { return status_; }
  config::DecodeError decodeError() const { return decode_; }
  bool has() const { return status_ == WifiLoad::Ok; }
  const WifiCredentials& get() const { return creds_; }  // empty unless has()
  uint32_t writes() const { return writes_; }

  WifiSave save(const WifiCredentials& next);
  // Physical factory reset: removes the file, its temp and the rejected copy; RAM wiped.
  bool factoryReset();

  std::string path() const { return dir_ + "/wifi.cfg"; }
  std::string tempPath() const { return dir_ + "/wifi.cfg.tmp"; }
  std::string rejectedPath() const { return dir_ + "/wifi.cfg.rejected"; }

 private:
  storage::FileSystem* fs_;
  std::string dir_;
  WifiCredentials creds_;
  WifiLoad status_ = WifiLoad::NotLoaded;
  config::DecodeError decode_ = config::DecodeError::None;
  uint32_t writes_ = 0;
};

}  // namespace voxone::net
