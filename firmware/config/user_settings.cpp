#include "config/user_settings.h"

#include <array>
#include <cstring>
#include <utility>

#include "config/crc32.h"

namespace voxone::config {

namespace {

constexpr char kMagic[4] = {'V', 'X', 'U', 'S'};

enum Key : size_t {
  kMax,
  kStartupMode,
  kStartupVolume,
  kLast,
  kOutput,
  kEncoder,
  kTimeout,
  kV1KeyCount,  // format v1 ends here
  kBrightness = kV1KeyCount,
  kScrollSpeed,
  kScrollPause,
  kKeyCount
};
constexpr const char* kKeys[kKeyCount] = {"max_volume",  "startup_mode", "startup_volume",   "last_volume",
                                          "output_mode", "encoder_mode", "return_timeout_s", "brightness",
                                          "scroll_speed", "scroll_pause_ds"};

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
  return crc32(p + kHeaderSize, file.size() - kHeaderSize, crc32(p, 12));
}

// "0".."255" without leading zeros, <= max.
bool parseSmall(const std::string& v, uint8_t max, uint8_t& out) {
  if (v.empty() || v.size() > 3 || (v.size() > 1 && v[0] == '0')) return false;
  unsigned n = 0;
  for (char c : v) {
    if (c < '0' || c > '9') return false;
    n = n * 10 + static_cast<unsigned>(c - '0');
  }
  if (n > max) return false;
  out = static_cast<uint8_t>(n);
  return true;
}

}  // namespace

const char* startupModeId(StartupMode m) { return m == StartupMode::Last ? "last" : "fixed"; }
const char* outputModeId(OutputMode m) { return m == OutputMode::Line ? "line" : "local"; }
const char* encoderModeId(EncoderMode m) { return m == EncoderMode::Navigation ? "navigation" : "volume"; }

bool parseStartupMode(const std::string& id, StartupMode& out) {
  if (id == "fixed") {
    out = StartupMode::Fixed;
  } else if (id == "last") {
    out = StartupMode::Last;
  } else {
    return false;
  }
  return true;
}

bool parseOutputMode(const std::string& id, OutputMode& out) {
  if (id == "local") {
    out = OutputMode::Local;
  } else if (id == "line") {
    out = OutputMode::Line;
  } else {
    return false;
  }
  return true;
}

bool parseEncoderMode(const std::string& id, EncoderMode& out) {
  if (id == "volume") {
    out = EncoderMode::Volume;
  } else if (id == "navigation") {
    out = EncoderMode::Navigation;
  } else {
    return false;
  }
  return true;
}

bool validSettings(const UserSettings& s) {
  return s.maxVolume >= kMaxVolumeMin && s.maxVolume <= kVolumeMax && s.startupVolume <= kVolumeMax &&
         s.lastVolume <= kVolumeMax && s.returnTimeoutS <= kReturnTimeoutMaxS &&
         (s.startupMode == StartupMode::Fixed || s.startupMode == StartupMode::Last) &&
         (s.outputMode == OutputMode::Local || s.outputMode == OutputMode::Line) &&
         (s.encoderMode == EncoderMode::Volume || s.encoderMode == EncoderMode::Navigation) &&
         s.brightness >= kBrightnessMin && s.brightness <= kBrightnessMax && s.scrollSpeed >= kScrollSpeedMin &&
         s.scrollSpeed <= kScrollSpeedMax && s.scrollPauseDs <= kScrollPauseMaxDs;
}

std::string encodeUserSettings(const UserSettings& s) {
  if (!validSettings(s)) return {};
  const std::string values[kKeyCount] = {std::to_string(s.maxVolume),     startupModeId(s.startupMode),
                                         std::to_string(s.startupVolume), std::to_string(s.lastVolume),
                                         outputModeId(s.outputMode),      encoderModeId(s.encoderMode),
                                         std::to_string(s.returnTimeoutS), std::to_string(s.brightness),
                                         std::to_string(s.scrollSpeed),    std::to_string(s.scrollPauseDs)};
  std::string payload;
  for (size_t i = 0; i < kKeyCount; ++i) payload += std::string(kKeys[i]) + "=" + values[i] + "\n";
  std::string file(kMagic, sizeof(kMagic));
  put16(file, kUserVersion);
  put16(file, kHeaderSize);
  put32(file, static_cast<uint32_t>(payload.size()));
  put32(file, 0);  // CRC placeholder
  file += payload;
  const uint32_t crc = fileCrc(file);
  for (int i = 0; i < 4; ++i) file[12 + i] = static_cast<char>((crc >> (8 * i)) & 0xFF);
  return file;
}

DecodeError decodeUserSettings(const std::string& file, UserSettings& out) {
  if (file.size() >= sizeof(kMagic) && std::memcmp(file.data(), kMagic, sizeof(kMagic)) != 0) {
    return DecodeError::BadMagic;
  }
  if (file.size() < kHeaderSize) return DecodeError::Truncated;
  const uint32_t version = get(file, 4, 2);
  if (version != 1 && version != kUserVersion) return DecodeError::UnsupportedVersion;
  // v1 (2.0.4-2.0.6) has no display keys: they take their defaults
  const size_t keyCount = version == 1 ? kV1KeyCount : kKeyCount;
  if (get(file, 6, 2) != kHeaderSize) return DecodeError::BadHeader;
  const uint32_t len = get(file, 8, 4);
  if (len > kUserMaxPayload) return DecodeError::TooLarge;
  if (file.size() < kHeaderSize + len) return DecodeError::Truncated;
  if (file.size() > kHeaderSize + len) return DecodeError::TrailingData;
  if (fileCrc(file) != get(file, 12, 4)) return DecodeError::CrcMismatch;

  UserSettings s;
  std::array<bool, kKeyCount> seen{};
  const std::string payload = file.substr(kHeaderSize);
  size_t pos = 0;
  while (pos < payload.size()) {
    const size_t nl = payload.find('\n', pos);
    if (nl == std::string::npos) return DecodeError::BadStructure;
    const std::string line = payload.substr(pos, nl - pos);
    pos = nl + 1;
    const size_t eq = line.find('=');
    if (eq == std::string::npos) return DecodeError::BadStructure;
    const std::string key = line.substr(0, eq);
    const std::string v = line.substr(eq + 1);
    size_t k = 0;
    while (k < keyCount && key != kKeys[k]) ++k;
    if (k == keyCount || seen[k]) return DecodeError::BadStructure;
    seen[k] = true;
    bool ok = false;
    switch (k) {
      case kMax:
        ok = parseSmall(v, kVolumeMax, s.maxVolume) && s.maxVolume >= kMaxVolumeMin;
        break;
      case kStartupMode:
        ok = parseStartupMode(v, s.startupMode);
        break;
      case kStartupVolume:
        ok = parseSmall(v, kVolumeMax, s.startupVolume);
        break;
      case kLast:
        ok = parseSmall(v, kVolumeMax, s.lastVolume);
        break;
      case kOutput:
        ok = parseOutputMode(v, s.outputMode);
        break;
      case kEncoder:
        ok = parseEncoderMode(v, s.encoderMode);
        break;
      case kTimeout:
        ok = parseSmall(v, kReturnTimeoutMaxS, s.returnTimeoutS);
        break;
      case kBrightness:
        ok = parseSmall(v, kBrightnessMax, s.brightness) && s.brightness >= kBrightnessMin;
        break;
      case kScrollSpeed:
        ok = parseSmall(v, kScrollSpeedMax, s.scrollSpeed) && s.scrollSpeed >= kScrollSpeedMin;
        break;
      default:
        ok = parseSmall(v, kScrollPauseMaxDs, s.scrollPauseDs);
        break;
    }
    if (!ok) return DecodeError::BadStructure;
  }
  for (size_t k = 0; k < keyCount; ++k) {
    if (!seen[k]) return DecodeError::BadStructure;
  }
  out = s;
  return DecodeError::None;
}

const char* userLoadId(UserLoad s) {
  switch (s) {
    case UserLoad::NotLoaded:
      return "not_loaded";
    case UserLoad::Ok:
      return "ok";
    case UserLoad::Defaults:
      return "defaults";
    case UserLoad::Rejected:
      return "rejected";
    case UserLoad::ReadFailed:
      return "read_failed";
    case UserLoad::StorageUnavailable:
      return "storage_unavailable";
  }
  return "unknown";
}

const char* userSaveId(UserSave r) {
  switch (r) {
    case UserSave::Changed:
      return "changed";
    case UserSave::Unchanged:
      return "unchanged";
    case UserSave::Invalid:
      return "invalid";
    case UserSave::StorageUnavailable:
      return "storage_unavailable";
    case UserSave::StorageFailed:
      return "storage_failed";
  }
  return "unknown";
}

UserSettingsStore::UserSettingsStore(storage::FileSystem* fs, std::string dir) : fs_(fs), dir_(std::move(dir)) {}

void UserSettingsStore::load() {
  values_ = UserSettings{};
  decode_ = DecodeError::None;
  if (fs_ == nullptr) {
    status_ = UserLoad::StorageUnavailable;
    return;
  }
  // A temp file is the leftover of an interrupted save; the real file is still the old one.
  fs_->remove(tempPath());
  std::string bytes;
  switch (fs_->read(path(), bytes, kUserMaxFileSize)) {
    case storage::ReadResult::Missing:
      status_ = UserLoad::Defaults;  // nothing written: the defaults need no file
      break;
    case storage::ReadResult::TooLarge:
      status_ = UserLoad::Rejected;
      decode_ = DecodeError::TooLarge;
      break;
    case storage::ReadResult::Error:
      status_ = UserLoad::ReadFailed;
      break;
    case storage::ReadResult::Ok: {
      UserSettings s;
      decode_ = decodeUserSettings(bytes, s);
      if (decode_ == DecodeError::None) {
        values_ = s;
        status_ = UserLoad::Ok;
      } else {
        status_ = UserLoad::Rejected;
      }
      break;
    }
  }
}

UserSave UserSettingsStore::save(const UserSettings& next) {
  if (!validSettings(next)) return UserSave::Invalid;
  if (next == values_ && (status_ == UserLoad::Ok || status_ == UserLoad::Defaults)) return UserSave::Unchanged;
  if (fs_ == nullptr || status_ == UserLoad::StorageUnavailable || status_ == UserLoad::NotLoaded) {
    return UserSave::StorageUnavailable;
  }
  // Rejected / unreadable file: an explicit save writes even the same (default) values, so the
  // next boot finds a valid file; the old one is kept as evidence first.
  if (!fs_->makeDir(dir_)) return UserSave::StorageFailed;
  if (status_ == UserLoad::Rejected || status_ == UserLoad::ReadFailed) {
    // Keep the undecodable file for diagnosis (one copy, the latest) before replacing it.
    if (fs_->exists(path()) && !(fs_->remove(rejectedPath()) && fs_->rename(path(), rejectedPath()))) {
      return UserSave::StorageFailed;
    }
  }
  const std::string bytes = encodeUserSettings(next);
  ++writes_;
  std::string check;
  const bool ok = fs_->write(tempPath(), bytes) &&
                  fs_->read(tempPath(), check, kUserMaxFileSize) == storage::ReadResult::Ok && check == bytes &&
                  fs_->rename(tempPath(), path());
  if (!ok) {
    fs_->remove(tempPath());
    return UserSave::StorageFailed;
  }
  values_ = next;
  status_ = UserLoad::Ok;
  decode_ = DecodeError::None;
  return UserSave::Changed;
}

bool UserSettingsStore::factoryReset() {
  if (fs_ == nullptr) return false;
  const bool ok = fs_->remove(tempPath()) && fs_->remove(rejectedPath()) && fs_->remove(path());
  if (ok) {
    values_ = UserSettings{};
    if (status_ != UserLoad::StorageUnavailable && status_ != UserLoad::NotLoaded) status_ = UserLoad::Defaults;
    decode_ = DecodeError::None;
  }
  return ok;
}

}  // namespace voxone::config
