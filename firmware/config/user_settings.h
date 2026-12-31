// User settings (VOX-GEN2-13, M4a): the single source of truth for the audio and control settings
// the user changes (UX_CONTRACT §11, §12, UX-INP-001), separate from hardware.cfg. Pure C++,
// host-tested (test/test_user_settings); the runtime level logic is audio/level_control.
//
// Values (factory defaults, UX-LVL-002):
//   max_volume       1..100, default 75  one setting: "Maksymalna głośność" with the local output,
//                                         "Poziom LINE" in LINE (UX-LVL-007)
//   startup_mode     fixed | last, default fixed (UX-LVL-003)
//   startup_volume   0..100, default 25  user scale (relative to max_volume), used by `fixed`
//   last_volume      0..100, default 25  last unmuted user volume, written by level_control only
//                                         (debounced after a change, at standby; `last` mode)
//   output_mode      local | line, default local
//   encoder_mode     volume | navigation, default volume (stored choice; LINE behaves as
//                                         navigation without changing it, UX-LVL-005)
//   return_timeout_s 0..120, default 10  "Czas powrotu", 0 = no automatic return (UX-TMO-001)
//   brightness       5..100, default 100 % of the panel backlight (v2, M5b; local menu and WWW)
//   scroll_speed     10..120, default 40 px/s of the scrolled texts (v2)
//   scroll_pause_ds  0..100, default 15  pause before and after a scroll pass, 0.1 s (v2)
// MUTE and the current volume are runtime state (level_control), never stored here.
//
// File <dir>/user.cfg, format v1 (same header as hardware.cfg):
//   offset size  field
//   0      4     magic "VXUS"
//   4      2     format version (LE) = 2 (v1 = the same without the three display keys: read, defaults)
//   6      2     header size (LE) = 16
//   8      4     payload length (LE), <= kUserMaxPayload
//   12     4     CRC-32 (LE) over bytes 0..11 followed by the payload
//   16     n     payload: lines "key=value\n", each key above exactly once (any order on read,
//                fixed order on write); numbers decimal without leading zeros, enums by id.
//
// Store rules (as stations.bin): load() never writes (no file = defaults, status "defaults");
// a leftover temp file is removed; an undecodable file is kept untouched (status "rejected",
// defaults in RAM) and the first change moves it to user.cfg.rejected before writing; every
// change: validate -> temp -> read back -> rename -> swap in memory; a no-op writes nothing.
// Not thread-safe: the owner (level_control, under its lock) serialises access.
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>

#include "config/config_file.h"
#include "storage/file_system.h"

namespace voxone::config {

enum class StartupMode : uint8_t { Fixed, Last };
enum class OutputMode : uint8_t { Local, Line };
enum class EncoderMode : uint8_t { Volume, Navigation };

const char* startupModeId(StartupMode m);
const char* outputModeId(OutputMode m);
const char* encoderModeId(EncoderMode m);
bool parseStartupMode(const std::string& id, StartupMode& out);
bool parseOutputMode(const std::string& id, OutputMode& out);
bool parseEncoderMode(const std::string& id, EncoderMode& out);

constexpr uint8_t kMaxVolumeMin = 1;
constexpr uint8_t kVolumeMax = 100;
constexpr uint8_t kReturnTimeoutMaxS = 120;
constexpr uint8_t kBrightnessMin = 5;
constexpr uint8_t kBrightnessMax = 100;
constexpr uint8_t kScrollSpeedMin = 10;
constexpr uint8_t kScrollSpeedMax = 120;
constexpr uint8_t kScrollPauseMaxDs = 100;

struct UserSettings {
  uint8_t maxVolume = 75;
  StartupMode startupMode = StartupMode::Fixed;
  uint8_t startupVolume = 25;
  uint8_t lastVolume = 25;
  OutputMode outputMode = OutputMode::Local;
  EncoderMode encoderMode = EncoderMode::Volume;
  uint8_t returnTimeoutS = 10;
  uint8_t brightness = 100;
  uint8_t scrollSpeed = 40;
  uint8_t scrollPauseDs = 15;

  bool operator==(const UserSettings& o) const {
    return maxVolume == o.maxVolume && startupMode == o.startupMode && startupVolume == o.startupVolume &&
           lastVolume == o.lastVolume && outputMode == o.outputMode && encoderMode == o.encoderMode &&
           returnTimeoutS == o.returnTimeoutS && brightness == o.brightness && scrollSpeed == o.scrollSpeed &&
           scrollPauseDs == o.scrollPauseDs;
  }
  bool operator!=(const UserSettings& o) const { return !(*this == o); }
};

// Ranges above (enums are always valid by type).
bool validSettings(const UserSettings& s);

constexpr uint16_t kUserVersion = 2;
constexpr size_t kUserMaxPayload = 256;
constexpr size_t kUserMaxFileSize = kHeaderSize + kUserMaxPayload;

// Canonical bytes; "" when the settings are out of range.
std::string encodeUserSettings(const UserSettings& s);
// out is unchanged on error. Errors as for hardware.cfg (config::DecodeError).
DecodeError decodeUserSettings(const std::string& file, UserSettings& out);

enum class UserLoad : uint8_t { NotLoaded, Ok, Defaults, Rejected, ReadFailed, StorageUnavailable };
const char* userLoadId(UserLoad s);

enum class UserSave : uint8_t {
  Changed,
  Unchanged,           // same values: nothing written
  Invalid,             // out of range: nothing written
  StorageUnavailable,  // no file system (values stay as they were)
  StorageFailed,       // write / read-back / rename failed; file and values unchanged
};
const char* userSaveId(UserSave r);

class UserSettingsStore {
 public:
  UserSettingsStore(storage::FileSystem* fs, std::string dir);

  void load();
  UserLoad loadStatus() const { return status_; }
  DecodeError decodeError() const { return decode_; }
  const UserSettings& get() const { return values_; }
  uint32_t writes() const { return writes_; }

  UserSave save(const UserSettings& next);
  // Physical factory reset: removes the file, its temp and the rejected copy; values -> defaults.
  bool factoryReset();

  std::string path() const { return dir_ + "/user.cfg"; }
  std::string tempPath() const { return dir_ + "/user.cfg.tmp"; }
  std::string rejectedPath() const { return dir_ + "/user.cfg.rejected"; }

 private:
  storage::FileSystem* fs_;
  std::string dir_;
  UserSettings values_;
  UserLoad status_ = UserLoad::NotLoaded;
  DecodeError decode_ = DecodeError::None;
  uint32_t writes_ = 0;
};

}  // namespace voxone::config
