#include "net/wifi_config.h"

#include <cstring>

#include "auth/crypto.h"
#include "config/crc32.h"

namespace voxone::net {

namespace {

constexpr char kMagic[4] = {'V', 'X', 'W', 'F'};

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
  return config::crc32(p + config::kHeaderSize, file.size() - config::kHeaderSize, head);
}

bool isHex(char c) { return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F'); }

}  // namespace

void WifiCredentials::wipe() {
  auth::secureWipe(ssid);
  auth::secureWipe(password);
}

const char* credentialErrorId(CredentialError e) {
  switch (e) {
    case CredentialError::None:
      return "ok";
    case CredentialError::SsidLength:
      return "ssid_length";
    case CredentialError::SsidChars:
      return "ssid_chars";
    case CredentialError::PasswordLength:
      return "password_length";
    case CredentialError::PasswordChars:
      return "password_chars";
  }
  return "unknown";
}

CredentialError validateCredentials(const WifiCredentials& c) {
  if (c.ssid.empty() || c.ssid.size() > kSsidMax) return CredentialError::SsidLength;
  if (c.ssid.find('\0') != std::string::npos) return CredentialError::SsidChars;
  const std::string& p = c.password;
  if (p.empty()) return CredentialError::None;  // open network
  if (p.size() == kPskHexLength) {
    for (char ch : p) {
      if (!isHex(ch)) return CredentialError::PasswordChars;
    }
    return CredentialError::None;
  }
  if (p.size() < kPassphraseMin || p.size() > kPassphraseMax) return CredentialError::PasswordLength;
  for (char ch : p) {
    const auto u = static_cast<unsigned char>(ch);
    if (u < 0x20 || u > 0x7E) return CredentialError::PasswordChars;
  }
  return CredentialError::None;
}

bool validUtf8Text(const std::string& s) {
  size_t i = 0;
  while (i < s.size()) {
    const auto c = static_cast<unsigned char>(s[i]);
    if (c < 0x80) {
      if (c < 0x20 || c == 0x7F) return false;
      ++i;
      continue;
    }
    size_t n = 0;
    uint32_t cp = 0;
    if ((c & 0xE0) == 0xC0) {
      n = 1;
      cp = c & 0x1F;
    } else if ((c & 0xF0) == 0xE0) {
      n = 2;
      cp = c & 0x0F;
    } else if ((c & 0xF8) == 0xF0) {
      n = 3;
      cp = c & 0x07;
    } else {
      return false;
    }
    if (i + n >= s.size()) return false;  // continuation bytes missing
    for (size_t k = 1; k <= n; ++k) {
      const auto d = static_cast<unsigned char>(s[i + k]);
      if ((d & 0xC0) != 0x80) return false;
      cp = (cp << 6) | (d & 0x3F);
    }
    // overlong forms, surrogates, beyond U+10FFFF, C1 controls
    if ((n == 1 && cp < 0x80) || (n == 2 && cp < 0x800) || (n == 3 && cp < 0x10000)) return false;
    if ((cp >= 0xD800 && cp <= 0xDFFF) || cp > 0x10FFFF) return false;
    if (cp >= 0x80 && cp <= 0x9F) return false;
    i += n + 1;
  }
  return true;
}

CredentialError validateTypedCredentials(const WifiCredentials& c) {
  const CredentialError e = validateCredentials(c);
  if (e != CredentialError::None) return e;
  if (!validUtf8Text(c.ssid)) return CredentialError::SsidChars;
  return CredentialError::None;
}

std::string encodeWifiConfig(const WifiCredentials& c) {
  if (validateCredentials(c) != CredentialError::None) return {};
  std::string file(kMagic, sizeof(kMagic));
  const size_t len = 2 + c.ssid.size() + c.password.size();
  file.reserve(config::kHeaderSize + len);
  put16(file, kWifiVersion);
  put16(file, config::kHeaderSize);
  put32(file, static_cast<uint32_t>(len));
  put32(file, 0);  // CRC placeholder
  file.push_back(static_cast<char>(c.ssid.size()));
  file += c.ssid;
  file.push_back(static_cast<char>(c.password.size()));
  file += c.password;
  const uint32_t crc = fileCrc(file);
  for (int i = 0; i < 4; ++i) file[12 + i] = static_cast<char>((crc >> (8 * i)) & 0xFF);
  return file;
}

config::DecodeError decodeWifiConfig(const std::string& file, WifiCredentials& out) {
  using config::DecodeError;
  if (file.size() >= sizeof(kMagic) && std::memcmp(file.data(), kMagic, sizeof(kMagic)) != 0) {
    return DecodeError::BadMagic;
  }
  if (file.size() < config::kHeaderSize) return DecodeError::Truncated;
  if (get(file, 4, 2) != kWifiVersion) return DecodeError::UnsupportedVersion;
  if (get(file, 6, 2) != config::kHeaderSize) return DecodeError::BadHeader;
  const uint32_t len = get(file, 8, 4);
  if (len > kWifiMaxPayload) return DecodeError::TooLarge;
  if (file.size() < config::kHeaderSize + len) return DecodeError::Truncated;
  if (file.size() > config::kHeaderSize + len) return DecodeError::TrailingData;
  if (fileCrc(file) != get(file, 12, 4)) return DecodeError::CrcMismatch;

  const size_t p = config::kHeaderSize;
  if (len < 2) return DecodeError::BadStructure;
  const size_t ssidLen = static_cast<uint8_t>(file[p]);
  if (1 + ssidLen + 1 > len) return DecodeError::BadStructure;
  const size_t pwLen = static_cast<uint8_t>(file[p + 1 + ssidLen]);
  if (2 + ssidLen + pwLen != len) return DecodeError::BadStructure;
  WifiCredentials c(file.substr(p + 1, ssidLen), file.substr(p + 2 + ssidLen, pwLen));
  if (validateCredentials(c) != CredentialError::None) return DecodeError::BadStructure;
  out = c;
  return DecodeError::None;
}

const char* wifiLoadId(WifiLoad s) {
  switch (s) {
    case WifiLoad::NotLoaded:
      return "not_loaded";
    case WifiLoad::Ok:
      return "ok";
    case WifiLoad::Missing:
      return "missing";
    case WifiLoad::Rejected:
      return "rejected";
    case WifiLoad::ReadFailed:
      return "read_failed";
    case WifiLoad::StorageUnavailable:
      return "storage_unavailable";
  }
  return "unknown";
}

const char* wifiSaveId(WifiSave s) {
  switch (s) {
    case WifiSave::Changed:
      return "changed";
    case WifiSave::Unchanged:
      return "unchanged";
    case WifiSave::Invalid:
      return "invalid";
    case WifiSave::StorageUnavailable:
      return "storage_unavailable";
    case WifiSave::StorageFailed:
      return "storage_failed";
  }
  return "unknown";
}

WifiConfigStore::WifiConfigStore(storage::FileSystem* fs, std::string dir) : fs_(fs), dir_(std::move(dir)) {}

void WifiConfigStore::load() {
  creds_.wipe();
  decode_ = config::DecodeError::None;
  if (fs_ == nullptr) {
    status_ = WifiLoad::StorageUnavailable;
    return;
  }
  fs_->remove(tempPath());  // leftover of an interrupted save; the real file is still the old one
  std::string bytes;
  switch (fs_->read(path(), bytes, kWifiMaxFileSize)) {
    case storage::ReadResult::Missing:
      status_ = WifiLoad::Missing;
      break;
    case storage::ReadResult::TooLarge:
      status_ = WifiLoad::Rejected;
      decode_ = config::DecodeError::TooLarge;
      break;
    case storage::ReadResult::Error:
      status_ = WifiLoad::ReadFailed;
      break;
    case storage::ReadResult::Ok:
      decode_ = decodeWifiConfig(bytes, creds_);
      status_ = decode_ == config::DecodeError::None ? WifiLoad::Ok : WifiLoad::Rejected;
      break;
  }
  auth::secureWipe(bytes);
}

WifiSave WifiConfigStore::save(const WifiCredentials& next) {
  if (validateCredentials(next) != CredentialError::None) return WifiSave::Invalid;
  if (status_ == WifiLoad::Ok && next == creds_) return WifiSave::Unchanged;
  if (fs_ == nullptr || status_ == WifiLoad::StorageUnavailable || status_ == WifiLoad::NotLoaded) {
    return WifiSave::StorageUnavailable;
  }
  if (!fs_->makeDir(dir_)) return WifiSave::StorageFailed;
  if (status_ == WifiLoad::Rejected || status_ == WifiLoad::ReadFailed) {
    // Keep the undecodable file for diagnosis (one copy, the latest) before replacing it.
    if (fs_->exists(path()) && !(fs_->remove(rejectedPath()) && fs_->rename(path(), rejectedPath()))) {
      return WifiSave::StorageFailed;
    }
  }
  std::string bytes = encodeWifiConfig(next);
  ++writes_;
  std::string check;
  const bool ok = fs_->write(tempPath(), bytes) &&
                  fs_->read(tempPath(), check, kWifiMaxFileSize) == storage::ReadResult::Ok && check == bytes &&
                  fs_->rename(tempPath(), path());
  auth::secureWipe(bytes);
  auth::secureWipe(check);
  if (!ok) {
    fs_->remove(tempPath());
    return WifiSave::StorageFailed;
  }
  creds_ = next;
  status_ = WifiLoad::Ok;
  decode_ = config::DecodeError::None;
  return WifiSave::Changed;
}

bool WifiConfigStore::factoryReset() {
  creds_.wipe();
  if (fs_ == nullptr) return false;
  const bool ok = fs_->remove(tempPath()) && fs_->remove(rejectedPath()) && fs_->remove(path());
  if (ok && status_ != WifiLoad::StorageUnavailable && status_ != WifiLoad::NotLoaded) status_ = WifiLoad::Missing;
  decode_ = config::DecodeError::None;
  return ok;
}

}  // namespace voxone::net
