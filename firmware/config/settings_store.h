// Persistent hardware preferences: load at boot, validated changes, atomic save.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "config/capabilities.h"
#include "config/config_file.h"
#include "storage/file_system.h"

namespace voxone::config {

enum class LoadStatus : uint8_t {
  NotLoaded,
  Ok,                  // file valid, nothing written
  Created,             // no file: an all-auto v2 file written (effective = board defaults)
  Migrated,            // v1 file: migrated to v2 (slots auto) and rewritten once
  MigrateFailed,       // v1 file: migrated in RAM, rewrite failed; file kept untouched
  CreateFailed,        // no file and writing defaults failed: defaults in RAM only
  Rejected,            // file invalid (see decodeError): defaults in RAM, file kept untouched
  ReadFailed,          // file exists but cannot be read: defaults in RAM, file kept untouched
  StorageUnavailable,  // no file system: defaults in RAM, changes refused
};
const char* loadStatusId(LoadStatus s);

class SettingsStore {
 public:
  // dir: directory owned by GEN2 (e.g. "/voxone"); fs may be nullptr if storage is unavailable.
  SettingsStore(const BuildContext& ctx, storage::FileSystem* fs, std::string dir);

  void load();

  LoadStatus loadStatus() const { return status_; }
  DecodeError decodeError() const { return decodeError_; }
  // Preferences as stored (what the next boot will use, after validation); empty slot = auto.
  const Selection& stored() const { return stored_; }
  // What this boot uses (validated at load; changes apply only after restart).
  const Selection& effective() const { return effective_; }
  const std::vector<Issue>& issues() const { return issues_; }
  bool restartRequired() const;
  uint32_t writes() const { return writes_; }

  SetResult select(Slot slot, const char* id);
  SetResult setOption(const char* id, bool on);
  // Physical factory reset (M2c): removes the config file, its temp and rejected copies; stored
  // preferences return to auto. effective() is unchanged until the restart that should follow.
  bool factoryReset();

  std::string configPath() const { return dir_ + "/hardware.cfg"; }
  std::string tempPath() const { return dir_ + "/hardware.cfg.tmp"; }
  std::string rejectedPath() const { return dir_ + "/hardware.cfg.rejected"; }

 private:
  SetResult commit(const Selection& next);
  bool save(const Selection& s);

  const BuildContext& ctx_;
  storage::FileSystem* fs_;
  std::string dir_;
  LoadStatus status_ = LoadStatus::NotLoaded;
  DecodeError decodeError_ = DecodeError::None;
  Selection stored_;
  Selection effective_;
  std::vector<Issue> issues_;
  uint32_t writes_ = 0;
};

}  // namespace voxone::config
