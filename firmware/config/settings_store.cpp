#include "config/settings_store.h"

#include <utility>

namespace voxone::config {

const char* loadStatusId(LoadStatus s) {
  switch (s) {
    case LoadStatus::NotLoaded:
      return "not_loaded";
    case LoadStatus::Ok:
      return "ok";
    case LoadStatus::Created:
      return "created";
    case LoadStatus::Migrated:
      return "migrated";
    case LoadStatus::MigrateFailed:
      return "migrate_failed";
    case LoadStatus::CreateFailed:
      return "create_failed";
    case LoadStatus::Rejected:
      return "rejected";
    case LoadStatus::ReadFailed:
      return "read_failed";
    case LoadStatus::StorageUnavailable:
      return "storage_unavailable";
  }
  return "unknown";
}

SettingsStore::SettingsStore(const BuildContext& ctx, storage::FileSystem* fs, std::string dir)
    : ctx_(ctx), fs_(fs), dir_(std::move(dir)) {}

void SettingsStore::load() {
  issues_.clear();
  decodeError_ = DecodeError::None;
  stored_ = Selection{};  // all auto: effective = defaultSelection()
  if (fs_ == nullptr || !fs_->makeDir(dir_)) {
    status_ = LoadStatus::StorageUnavailable;
    effective_ = defaultSelection(ctx_);
    return;
  }
  // A temp file is the leftover of an interrupted save; the config file is still the old one.
  fs_->remove(tempPath());

  std::string bytes;
  switch (fs_->read(configPath(), bytes, kMaxFileSize)) {
    case storage::ReadResult::Missing:
      status_ = save(stored_) ? LoadStatus::Created : LoadStatus::CreateFailed;
      break;
    case storage::ReadResult::TooLarge:
      status_ = LoadStatus::Rejected;
      decodeError_ = DecodeError::TooLarge;
      break;
    case storage::ReadResult::Error:
      status_ = LoadStatus::ReadFailed;
      break;
    case storage::ReadResult::Ok: {
      Selection s;
      uint16_t version = 0;
      decodeError_ = decodeConfig(bytes, s, &version);
      if (decodeError_ == DecodeError::None && version == kConfigVersionV1) {
        stored_ = migrateFromV1(s);
        // One rewrite; an interrupted save leaves the v1 file, migrated again next boot.
        status_ = save(stored_) ? LoadStatus::Migrated : LoadStatus::MigrateFailed;
      } else if (decodeError_ == DecodeError::None) {
        stored_ = std::move(s);
        status_ = LoadStatus::Ok;
      } else {
        status_ = LoadStatus::Rejected;
      }
      break;
    }
  }
  effective_ = effectiveSelection(ctx_, stored_, issues_);
}

bool SettingsStore::restartRequired() const {
  std::vector<Issue> ignored;
  return effectiveSelection(ctx_, stored_, ignored) != effective_;
}

SetResult SettingsStore::select(Slot slot, const char* id) {
  const SetResult r = checkSelect(ctx_, stored_, slot, id);
  if (r != SetResult::Changed) return r;
  Selection next = stored_;
  next.slot(slot) = id;
  return commit(next);
}

SetResult SettingsStore::setOption(const char* id, bool on) {
  const SetResult r = checkOption(ctx_, stored_, id, on);
  if (r != SetResult::Changed) return r;
  Selection next = stored_;
  next.setOption(id, on);
  return commit(next);
}

SetResult SettingsStore::commit(const Selection& next) {
  if (status_ == LoadStatus::StorageUnavailable || status_ == LoadStatus::NotLoaded) {
    return SetResult::StorageUnavailable;
  }
  if (status_ == LoadStatus::Rejected || status_ == LoadStatus::ReadFailed) {
    // Keep the rejected file for diagnosis (one copy, the latest) before replacing it.
    if (fs_->exists(configPath()) &&
        !(fs_->remove(rejectedPath()) && fs_->rename(configPath(), rejectedPath()))) {
      return SetResult::StorageFailed;
    }
  }
  if (!save(next)) return SetResult::StorageFailed;
  stored_ = next;
  status_ = LoadStatus::Ok;
  decodeError_ = DecodeError::None;
  return SetResult::Changed;
}

// temp file -> read back -> rename over the config file. An interruption at any point leaves
// either the old or the new complete file.
bool SettingsStore::save(const Selection& s) {
  const std::string bytes = encodeConfig(s);
  if (bytes.empty()) return false;
  ++writes_;
  std::string check;
  const bool ok = fs_->write(tempPath(), bytes) &&
                  fs_->read(tempPath(), check, kMaxFileSize) == storage::ReadResult::Ok &&
                  check == bytes && fs_->rename(tempPath(), configPath());
  if (!ok) fs_->remove(tempPath());
  return ok;
}

bool SettingsStore::factoryReset() {
  if (fs_ == nullptr) return false;
  const bool ok = fs_->remove(tempPath()) && fs_->remove(rejectedPath()) && fs_->remove(configPath());
  if (ok) {
    stored_ = Selection{};
    if (status_ == LoadStatus::Rejected || status_ == LoadStatus::ReadFailed) status_ = LoadStatus::Ok;
    decodeError_ = DecodeError::None;
  }
  return ok;
}

}  // namespace voxone::config
