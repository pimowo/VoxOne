#include "storage/data_partition.h"

#include <Arduino.h>
#include <LittleFS.h>
#include <esp_partition.h>

namespace voxone::storage {

namespace {

constexpr const char* kMountPoint = "/fs";
constexpr size_t kProbeBytes = 8192;  // LittleFS keeps its two superblock copies in blocks 0/1

bool erased(const esp_partition_t* p) {
  uint8_t buf[256];
  for (size_t off = 0; off < kProbeBytes && off < p->size; off += sizeof(buf)) {
    if (esp_partition_read(p, off, buf, sizeof(buf)) != ESP_OK) return false;
    for (uint8_t b : buf) {
      if (b != 0xFF) return false;
    }
  }
  return true;
}

}  // namespace

const char* mountStatusId(MountStatus s) {
  switch (s) {
    case MountStatus::Mounted:
      return "mounted";
    case MountStatus::Formatted:
      return "formatted";
    case MountStatus::NoPartition:
      return "no_partition";
    case MountStatus::MountFailed:
      return "mount_failed";
    case MountStatus::FormatFailed:
      return "format_failed";
  }
  return "unknown";
}

MountResult mountDataPartition() {
  MountResult r{MountStatus::NoPartition, 0, 0, 0, 0, 0};
  const esp_partition_t* p =
      esp_partition_find_first(ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_ANY, kDataLabel);
  if (p == nullptr) return r;
  r.partitionBytes = p->size;

  const uint32_t t0 = millis();
  if (LittleFS.begin(false, kMountPoint, 5, kDataLabel)) {
    r.status = MountStatus::Mounted;
  } else if (!erased(p)) {
    r.status = MountStatus::MountFailed;
  } else {
    const uint32_t f0 = millis();
    const bool formatted = LittleFS.format();
    r.formatMs = millis() - f0;
    r.status = formatted && LittleFS.begin(false, kMountPoint, 5, kDataLabel) ? MountStatus::Formatted
                                                                             : MountStatus::FormatFailed;
  }
  r.mountMs = millis() - t0;
  if (r.ok()) {
    r.totalBytes = LittleFS.totalBytes();
    r.usedBytes = LittleFS.usedBytes();
  }
  return r;
}

}  // namespace voxone::storage
