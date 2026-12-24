#include "radio/station_store.h"

#include <utility>

namespace voxone::radio {

const char* storeLoadId(StoreLoad s) {
  switch (s) {
    case StoreLoad::NotLoaded:
      return "not_loaded";
    case StoreLoad::Ok:
      return "ok";
    case StoreLoad::Empty:
      return "empty";
    case StoreLoad::Rejected:
      return "rejected";
    case StoreLoad::ReadFailed:
      return "read_failed";
    case StoreLoad::StorageUnavailable:
      return "storage_unavailable";
  }
  return "unknown";
}

const char* storeResultId(StoreResult r) {
  switch (r) {
    case StoreResult::Changed:
      return "changed";
    case StoreResult::Unchanged:
      return "unchanged";
    case StoreResult::Invalid:
      return "invalid";
    case StoreResult::StorageUnavailable:
      return "storage_unavailable";
    case StoreResult::StorageFailed:
      return "storage_failed";
  }
  return "unknown";
}

StationStore::StationStore(storage::FileSystem* fs, std::string dir) : fs_(fs), dir_(std::move(dir)) {}

void StationStore::load() {
  list_.clear();
  decode_ = StationDecode::Ok;
  if (fs_ == nullptr) {
    status_ = StoreLoad::StorageUnavailable;
    return;
  }
  fs_->remove(tempPath());
  std::string bytes;
  switch (fs_->read(path(), bytes, kMaxFileSize)) {
    case storage::ReadResult::Missing:
      status_ = StoreLoad::Empty;
      return;
    case storage::ReadResult::TooLarge:
      status_ = StoreLoad::Rejected;
      decode_ = StationDecode::TooLarge;
      return;
    case storage::ReadResult::Error:
      status_ = StoreLoad::ReadFailed;
      return;
    case storage::ReadResult::Ok:
      decode_ = decodeStations(bytes, list_);
      status_ = decode_ == StationDecode::Ok ? StoreLoad::Ok : StoreLoad::Rejected;
      return;
  }
}

StoreOutcome StationStore::add(const std::string& name, const std::string& url) {
  StationList next = list_;
  uint32_t id = 0;
  const StationError e = next.add(name, url, &id);
  if (e != StationError::None) return {StoreResult::Invalid, e, 0};
  return commit(next, id);
}

StoreOutcome StationStore::update(uint32_t id, const std::string* name, const std::string* url,
                                  const int64_t* position) {
  StationList next = list_;
  bool changed = false;
  const StationError e = next.update(id, name, url, position, &changed);
  if (e != StationError::None) return {StoreResult::Invalid, e, id};
  if (!changed) return {StoreResult::Unchanged, StationError::None, id};
  return commit(next, id);
}

StoreOutcome StationStore::remove(uint32_t id) {
  StationList next = list_;
  const StationError e = next.remove(id);
  if (e != StationError::None) return {StoreResult::Invalid, e, id};
  return commit(next, id);
}

StoreOutcome StationStore::commit(const StationList& next, uint32_t id) {
  if (fs_ == nullptr || status_ == StoreLoad::StorageUnavailable || status_ == StoreLoad::NotLoaded) {
    return {StoreResult::StorageUnavailable, StationError::None, id};
  }
  if (status_ == StoreLoad::Rejected || status_ == StoreLoad::ReadFailed) {
    // Keep the undecodable file for diagnosis (the latest one) before replacing it.
    if (fs_->exists(path()) && !(fs_->remove(rejectedPath()) && fs_->rename(path(), rejectedPath()))) {
      return {StoreResult::StorageFailed, StationError::None, id};
    }
    status_ = StoreLoad::Empty;  // the list in memory is empty and no file is in the way now
  }
  if (!save(next)) return {StoreResult::StorageFailed, StationError::None, id};
  list_ = next;
  status_ = StoreLoad::Ok;
  decode_ = StationDecode::Ok;
  return {StoreResult::Changed, StationError::None, id};
}

// temp file -> read back -> rename over the list file: an interruption leaves the old or the new
// complete file.
bool StationStore::save(const StationList& next) {
  if (!fs_->makeDir(dir_)) return false;
  const std::string bytes = encodeStations(next);
  ++writes_;
  std::string check;
  const bool ok = fs_->write(tempPath(), bytes) && fs_->read(tempPath(), check, kMaxFileSize) == storage::ReadResult::Ok &&
                  check == bytes && fs_->rename(tempPath(), path());
  if (!ok) fs_->remove(tempPath());
  return ok;
}

bool StationStore::factoryReset() {
  if (fs_ == nullptr) return false;
  const bool ok = fs_->remove(tempPath()) && fs_->remove(rejectedPath()) && fs_->remove(path());
  if (ok) {
    list_.clear();
    status_ = StoreLoad::Empty;
    decode_ = StationDecode::Ok;
  }
  return ok;
}

}  // namespace voxone::radio
