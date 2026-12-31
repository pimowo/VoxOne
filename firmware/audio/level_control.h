// Level control (VOX-GEN2-13, M4a): user volume, MUTE, maximum volume / LINE level and the
// output mode on top of config/user_settings. Pure C++ with one mutex, host-tested
// (test/test_levels). Every interface (API, WWW, later encoder, WebSocket, HA) goes through it,
// so the limit holds for all of them (UX-LVL-004).
//
// The one mapping (outputLevel), UX-LVL-001/005/007/009:
//   local, not muted:  output = round(volume * max_volume / 100), round half up, so
//                      0 <= output <= max_volume and volume 100 = max_volume exactly;
//   local, muted:      output = 0;
//   line:              output = max_volume (fixed level; MUTE does not exist in LINE).
// output is a percent of the backend scale (ESP32-audioI2S with 100 volume steps, 1:1; its own
// curve and gain ramp apply). No per-station correction (ovol rejected, UXD-060).
//
// Runtime rules:
//   - volume (0..100, user scale) and MUTE live in RAM. begin()/wake(): volume from the startup
//     rule (fixed: startup_volume, last: last_volume), MUTE off (UX-LVL-008).
//   - setVolume in MUTE changes the remembered volume and keeps MUTE (UX-VOL-002).
//   - LINE: setVolume and setMute answer UnsupportedInOutputMode and change nothing; the local
//     volume is kept for the return. Entering LINE ends MUTE; leaving it restores the local
//     volume without MUTE; both use the controlled transition (Controller::requestLevel).
//   - Lowering max_volume lowers the output at once (same mapping).
//   - startup_mode last: the volume is saved debounced (lastSaveDebounceMs after the last
//     change, from tick()) and at standby(), never on every step; MUTE never writes it. Switching
//     to last stores the current volume in the same write. With a rejected/unreadable settings
//     file nothing is saved automatically (only an explicit settings change replaces it).
#pragma once

#include <cstdint>
#include <mutex>
#include <optional>

#include "audio/audio_control.h"
#include "audio/audio_engine.h"
#include "config/user_settings.h"

namespace voxone::audio {

// Where the output level goes (the Controller register on the device and on the host).
class LevelPort {
 public:
  virtual ~LevelPort() = default;
  virtual Error level(int percent, bool transition, uint32_t* ticket) = 0;
};

class ControllerLevelPort final : public LevelPort {
 public:
  explicit ControllerLevelPort(Controller& ctl) : ctl_(ctl) {}
  Error level(int percent, bool transition, uint32_t* ticket) override {
    return ctl_.requestLevel(percent, transition, ticket);
  }

 private:
  Controller& ctl_;
};

uint8_t outputLevel(const config::UserSettings& s, uint8_t volume, bool muted);

enum class LevelStatus : uint8_t {
  Changed,
  Unchanged,                // same value: nothing applied, nothing written
  InvalidValue,             // out of range (LevelOutcome::field names it); nothing changed
  UnsupportedInOutputMode,  // volume / MUTE in LINE; nothing changed
  StorageUnavailable,       // settings: no file system; nothing changed
  StorageFailed,            // settings: write failed; file, values and output unchanged
  Conflict,                 // settings: expectedRevision is not the current one; nothing changed
};
const char* levelStatusId(LevelStatus s);

struct LevelOutcome {
  LevelStatus status = LevelStatus::Unchanged;
  uint32_t ticket = 0;          // Controller ticket of the applied output level (0 = none)
  const char* field = nullptr;  // InvalidValue: settings key (API name)
};

// PATCH of the user settings; unset = keep. lastVolume is not writable (level_control owns it).
struct SettingsPatch {
  std::optional<int64_t> maxVolume;
  std::optional<config::StartupMode> startupMode;
  std::optional<int64_t> startupVolume;
  std::optional<config::OutputMode> outputMode;
  std::optional<config::EncoderMode> encoderMode;
  std::optional<int64_t> returnTimeoutS;
  std::optional<int64_t> brightness;     // M5b display settings (local menu and WWW)
  std::optional<int64_t> scrollSpeed;
  std::optional<int64_t> scrollPauseDs;
  // Optimistic concurrency (M5b): the revision the writer saw; another writer's change in between
  // (WWW tab, local menu) gives Conflict instead of a silent overwrite. Unset = no precondition.
  std::optional<uint32_t> expectedRevision;
};

struct LevelView {
  config::UserSettings settings;  // as stored (what the next boot uses)
  uint8_t volume = 0;             // user scale 0..100 (kept in LINE for the return)
  bool muted = false;
  uint8_t output = 0;             // output level requested from the audio service (mapping)
  bool volumeAdjustable = true;   // false in LINE
  bool muteAvailable = true;      // false in LINE
  config::EncoderMode encoderEffective = config::EncoderMode::Volume;  // LINE: navigation
  bool lastSavePending = false;   // debounced last-volume write waiting
  uint32_t lastSaves = 0;         // automatic last-volume writes (this boot)
  uint32_t lastSaveFailures = 0;
  uint32_t revision = 0;          // user-editable settings changes (this boot); not last_volume
};

class LevelControl {
 public:
  static constexpr uint32_t kLastSaveDebounceMs = 2000;

  // port may be nullptr (no audio service): the state is kept, nothing is applied.
  LevelControl(config::UserSettingsStore& store, LevelPort* port, uint32_t lastSaveDebounceMs = kLastSaveDebounceMs);

  // Boot: startup rule, MUTE off. apply=false: the caller passes view().output as the engine's
  // initial level (no request, no ticket before the audio task runs).
  void begin(uint32_t nowMs, bool apply = true);
  LevelOutcome setVolume(int64_t volume, uint32_t nowMs);
  LevelOutcome setMute(bool on, uint32_t nowMs);
  LevelOutcome update(const SettingsPatch& p, uint32_t nowMs);
  void tick(uint32_t nowMs);     // debounced last-volume save
  void standby(uint32_t nowMs);  // last-volume save now, MUTE off (SOFT_STANDBY: later stage)
  void wake(uint32_t nowMs);     // as begin(), output applied

  LevelView view() const;
  config::UserSettings settings() const;
  uint32_t returnTimeoutMs() const;
  config::UserLoad loadStatus() const;
  config::DecodeError decodeError() const;
  uint32_t writes() const;
  uint32_t revision() const;

 private:
  uint32_t applyLocked(bool transition);
  void flushLastLocked();
  bool autoSaveAllowedLocked() const;

  config::UserSettingsStore& store_;
  LevelPort* port_;
  uint32_t debounceMs_;
  mutable std::mutex lock_;
  uint8_t volume_ = 0;
  bool muted_ = false;
  bool lastDirty_ = false;
  uint32_t lastChangeMs_ = 0;
  uint32_t lastSaves_ = 0;
  uint32_t lastSaveFailures_ = 0;
  uint32_t revision_ = 1;
};

}  // namespace voxone::audio
