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

}  // namespace voxone::storage
