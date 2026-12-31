#include "audio/level_control.h"

namespace voxone::audio {

using config::OutputMode;
using config::StartupMode;
using config::UserSettings;

uint8_t outputLevel(const UserSettings& s, uint8_t volume, bool muted) {
  const unsigned max = s.maxVolume > config::kVolumeMax ? config::kVolumeMax : s.maxVolume;
  if (s.outputMode == OutputMode::Line) return static_cast<uint8_t>(max);
  if (muted) return 0;
  const unsigned v = volume > config::kVolumeMax ? config::kVolumeMax : volume;
  return static_cast<uint8_t>((v * max + 50) / 100);
}

const char* levelStatusId(LevelStatus s) {
  switch (s) {
    case LevelStatus::Changed:
      return "changed";
    case LevelStatus::Unchanged:
      return "unchanged";
    case LevelStatus::InvalidValue:
      return "invalid_value";
    case LevelStatus::UnsupportedInOutputMode:
      return "unsupported_in_output_mode";
    case LevelStatus::StorageUnavailable:
      return "storage_unavailable";
    case LevelStatus::StorageFailed:
      return "storage_failed";
    case LevelStatus::Conflict:
      return "conflict";
  }
  return "unknown";
}

LevelControl::LevelControl(config::UserSettingsStore& store, LevelPort* port, uint32_t lastSaveDebounceMs)
    : store_(store), port_(port), debounceMs_(lastSaveDebounceMs) {}

uint32_t LevelControl::applyLocked(bool transition) {
  if (port_ == nullptr) return 0;
  uint32_t ticket = 0;
  port_->level(outputLevel(store_.get(), volume_, muted_), transition, &ticket);
  return ticket;
}

bool LevelControl::autoSaveAllowedLocked() const {
  const config::UserLoad l = store_.loadStatus();
  return l == config::UserLoad::Ok || l == config::UserLoad::Defaults;
}

void LevelControl::flushLastLocked() {
  lastDirty_ = false;
  const UserSettings& cur = store_.get();
  if (cur.startupMode != StartupMode::Last || cur.lastVolume == volume_ || !autoSaveAllowedLocked()) return;
  UserSettings next = cur;
  next.lastVolume = volume_;
  if (store_.save(next) == config::UserSave::Changed) {
    ++lastSaves_;
  } else {
    ++lastSaveFailures_;  // retried with the next change, never in a loop
  }
}

void LevelControl::begin(uint32_t, bool apply) {
  std::lock_guard<std::mutex> g(lock_);
  const UserSettings& s = store_.get();
  volume_ = s.startupMode == StartupMode::Last ? s.lastVolume : s.startupVolume;
  muted_ = false;
  lastDirty_ = false;
  if (apply) applyLocked(false);
}

void LevelControl::wake(uint32_t nowMs) { begin(nowMs, true); }

LevelOutcome LevelControl::setVolume(int64_t volume, uint32_t nowMs) {
  std::lock_guard<std::mutex> g(lock_);
  LevelOutcome o;
  if (store_.get().outputMode == OutputMode::Line) {
    o.status = LevelStatus::UnsupportedInOutputMode;
    return o;
  }
  if (volume < 0 || volume > config::kVolumeMax) {
    o.status = LevelStatus::InvalidValue;
    o.field = "volume";
    return o;
  }
  if (static_cast<uint8_t>(volume) == volume_) return o;
  volume_ = static_cast<uint8_t>(volume);
  if (store_.get().startupMode == StartupMode::Last) {
    lastDirty_ = true;
    lastChangeMs_ = nowMs;
  }
  o.status = LevelStatus::Changed;
  o.ticket = applyLocked(false);
  return o;
}

LevelOutcome LevelControl::setMute(bool on, uint32_t) {
  std::lock_guard<std::mutex> g(lock_);
  LevelOutcome o;
  if (store_.get().outputMode == OutputMode::Line) {
    o.status = LevelStatus::UnsupportedInOutputMode;
    return o;
  }
  if (on == muted_) return o;
  muted_ = on;
  o.status = LevelStatus::Changed;
  o.ticket = applyLocked(false);
  return o;
}

LevelOutcome LevelControl::update(const SettingsPatch& p, uint32_t) {
  std::lock_guard<std::mutex> g(lock_);
  LevelOutcome o;
  const UserSettings cur = store_.get();
  UserSettings next = cur;
  auto range = [&o](const std::optional<int64_t>& v, int64_t lo, int64_t hi, const char* field, uint8_t& out) {
    if (!v) return true;
    if (*v < lo || *v > hi) {
      o.status = LevelStatus::InvalidValue;
      o.field = field;
      return false;
    }
    out = static_cast<uint8_t>(*v);
    return true;
  };
  if (p.expectedRevision && *p.expectedRevision != revision_) {
    o.status = LevelStatus::Conflict;
    return o;
  }
  if (!range(p.maxVolume, config::kMaxVolumeMin, config::kVolumeMax, "maxVolume", next.maxVolume) ||
      !range(p.startupVolume, 0, config::kVolumeMax, "startupVolume", next.startupVolume) ||
      !range(p.returnTimeoutS, 0, config::kReturnTimeoutMaxS, "returnTimeoutS", next.returnTimeoutS) ||
      !range(p.brightness, config::kBrightnessMin, config::kBrightnessMax, "brightness", next.brightness) ||
      !range(p.scrollSpeed, config::kScrollSpeedMin, config::kScrollSpeedMax, "scrollSpeed", next.scrollSpeed) ||
      !range(p.scrollPauseDs, 0, config::kScrollPauseMaxDs, "scrollPauseDs", next.scrollPauseDs)) {
    return o;
  }
  if (p.startupMode) next.startupMode = *p.startupMode;
  if (p.outputMode) next.outputMode = *p.outputMode;
  if (p.encoderMode) next.encoderMode = *p.encoderMode;
  // Switching to (or staying in) `last` with a pending change stores the current volume now.
  if (next.startupMode == StartupMode::Last && (cur.startupMode != StartupMode::Last || lastDirty_)) {
    next.lastVolume = volume_;
  }
  switch (store_.save(next)) {
    case config::UserSave::Changed:
      break;
    case config::UserSave::Unchanged:
      return o;
    case config::UserSave::Invalid:
      o.status = LevelStatus::InvalidValue;
      return o;
    case config::UserSave::StorageUnavailable:
      o.status = LevelStatus::StorageUnavailable;
      return o;
    case config::UserSave::StorageFailed:
      o.status = LevelStatus::StorageFailed;
      return o;
  }
  if (next.startupMode == StartupMode::Last) lastDirty_ = false;
  ++revision_;
  const bool modeChanged = next.outputMode != cur.outputMode;
  const bool wasMuted = muted_;
  if (modeChanged) muted_ = false;  // entering LINE ends MUTE; leaving it restores without MUTE
  o.status = LevelStatus::Changed;
  if (modeChanged || outputLevel(next, volume_, muted_) != outputLevel(cur, volume_, wasMuted)) {
    o.ticket = applyLocked(modeChanged);
  }
  return o;
}

void LevelControl::tick(uint32_t nowMs) {
  std::lock_guard<std::mutex> g(lock_);
  if (lastDirty_ && nowMs - lastChangeMs_ >= debounceMs_) flushLastLocked();
}

void LevelControl::standby(uint32_t) {
  std::lock_guard<std::mutex> g(lock_);
  flushLastLocked();  // writes only in `last` mode and only when the value differs
  muted_ = false;
}

LevelView LevelControl::view() const {
  std::lock_guard<std::mutex> g(lock_);
  LevelView v;
  v.settings = store_.get();
  v.volume = volume_;
  v.muted = muted_;
  v.output = outputLevel(v.settings, volume_, muted_);
  const bool line = v.settings.outputMode == OutputMode::Line;
  v.volumeAdjustable = !line;
  v.muteAvailable = !line;
  v.encoderEffective = line ? config::EncoderMode::Navigation : v.settings.encoderMode;
  v.lastSavePending = lastDirty_;
  v.lastSaves = lastSaves_;
  v.lastSaveFailures = lastSaveFailures_;
  v.revision = revision_;
  return v;
}

uint32_t LevelControl::revision() const {
  std::lock_guard<std::mutex> g(lock_);
  return revision_;
}

config::UserSettings LevelControl::settings() const {
  std::lock_guard<std::mutex> g(lock_);
  return store_.get();
}

uint32_t LevelControl::returnTimeoutMs() const {
  std::lock_guard<std::mutex> g(lock_);
  return static_cast<uint32_t>(store_.get().returnTimeoutS) * 1000u;
}

config::UserLoad LevelControl::loadStatus() const {
  std::lock_guard<std::mutex> g(lock_);
  return store_.loadStatus();
}

config::DecodeError LevelControl::decodeError() const {
  std::lock_guard<std::mutex> g(lock_);
  return store_.decodeError();
}

uint32_t LevelControl::writes() const {
  std::lock_guard<std::mutex> g(lock_);
  return store_.writes();
}

}  // namespace voxone::audio
