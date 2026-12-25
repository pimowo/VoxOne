// GEN2 data partition (LittleFS, label "voxone"): mount, first-time format, usage.
#pragma once

#include <cstdint>

namespace voxone::storage {

enum class MountStatus : uint8_t {
  Mounted,      // existing LittleFS mounted
  Formatted,    // partition was blank (never written): formatted, then mounted
  NoPartition,  // partition table has no "voxone" data partition
  MountFailed,  // partition holds data that is not a mountable LittleFS: left untouched
  FormatFailed,
};

struct MountResult {
  MountStatus status;
  uint32_t partitionBytes;
  uint32_t totalBytes;
  uint32_t usedBytes;
  uint32_t mountMs;   // including format
  uint32_t formatMs;  // 0 if not formatted
  bool ok() const { return status == MountStatus::Mounted || status == MountStatus::Formatted; }
};

const char* mountStatusId(MountStatus s);

constexpr const char* kDataLabel = "voxone";

// Never formats a partition that contains data: only an erased (all 0xFF) one.
MountResult mountDataPartition();

struct WipeResult {
  bool found = false;   // the "voxone" LittleFS data partition exists (and nothing else is touched)
  bool erased = false;  // every 64 KiB step of esp_partition_erase_range succeeded
  bool blank = false;   // read back: every byte 0xFF
  uint32_t eraseMs = 0;
  uint32_t verifyMs = 0;
  bool ok() const { return found && erased && blank; }
};

// Factory reset of the GEN2 data partition: unmounts LittleFS and erases every sector of the
// "voxone" partition (old and freed blocks included: account, config, stations), then checks
// that it reads back blank. The caller restarts; the boot finds an erased partition and creates
// a new LittleFS (mountDataPartition, storage=formatted). Only that partition is addressed:
// NVS, otadata and the app slots never. Caller must hold off every other FS user until restart.
WipeResult wipeDataPartition();

}  // namespace voxone::storage
