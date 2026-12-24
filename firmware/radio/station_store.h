// Station list persistence (M3b-2): <dir>/stations.bin in the GEN2 LittleFS area, separate from
// hardware.cfg. Format and rules: radio/station_list.h.
//
// - load() never writes: a missing file is an empty list (status "empty"); a leftover temp file
//   of an interrupted save is removed (the real file is still the old one).
// - A file that cannot be decoded is kept untouched (status "rejected", list empty). The first
//   change afterwards moves it to stations.rejected (one copy, the latest) before writing, so the
//   evidence survives and nothing is overwritten unchecked.
// - Every change: validate on a copy -> write temp -> read back -> rename -> swap in memory. On
//   any error the file and the list stay as they were. A no-op change writes nothing.
// - factoryReset() removes the file, its temp and the rejected copy (physical reset, M2c).
// Not thread-safe: the owner (HTTP task under the API lock) serialises access.
#pragma once

#include <cstdint>
#include <string>

#include "radio/station_list.h"
#include "storage/file_system.h"

namespace voxone::radio {

enum class StoreLoad : uint8_t { NotLoaded, Ok, Empty, Rejected, ReadFailed, StorageUnavailable };
const char* storeLoadId(StoreLoad s);

enum class StoreResult : uint8_t {
  Changed,
  Unchanged,           // valid request, nothing to do (no write)
  Invalid,             // see the StationError
  StorageUnavailable,  // no file system
  StorageFailed,       // write / read-back / rename failed; file and list unchanged
};
const char* storeResultId(StoreResult r);

struct StoreOutcome {
  StoreResult result = StoreResult::Unchanged;
  StationError error = StationError::None;
  uint32_t id = 0;  // add: the new id
};

class StationStore {
 public:
  StationStore(storage::FileSystem* fs, std::string dir);

  void load();
  StoreLoad loadStatus() const { return status_; }
  StationDecode decodeError() const { return decode_; }
  const StationList& list() const { return list_; }
  uint32_t writes() const { return writes_; }

  StoreOutcome add(const std::string& name, const std::string& url);
  StoreOutcome update(uint32_t id, const std::string* name, const std::string* url, const int64_t* position);
  StoreOutcome remove(uint32_t id);
  bool factoryReset();

  std::string path() const { return dir_ + "/stations.bin"; }
  std::string tempPath() const { return dir_ + "/stations.tmp"; }
  std::string rejectedPath() const { return dir_ + "/stations.rejected"; }

 private:
  StoreOutcome commit(const StationList& next, uint32_t id);
  bool save(const StationList& next);

  storage::FileSystem* fs_;
  std::string dir_;
  StationList list_;
  StoreLoad status_ = StoreLoad::NotLoaded;
  StationDecode decode_ = StationDecode::Ok;
  uint32_t writes_ = 0;
};

}  // namespace voxone::radio
