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

WipeResult wipeDataPartition() {
  WipeResult r;
  const esp_partition_t* p =
      esp_partition_find_first(ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_DATA_LITTLEFS, kDataLabel);
  if (p == nullptr) return r;
  r.found = true;
  LittleFS.end();
  // 64 KiB per call with a yield in between: other tasks and the idle-task watchdog keep
  // running (the flash driver also yields during an erase); the WDT itself is not touched.
  constexpr size_t kStep = 0x10000;
  uint32_t t = millis();
  r.erased = true;
  for (size_t off = 0; r.erased && off < p->size; off += kStep) {
    const size_t len = p->size - off < kStep ? p->size - off : kStep;
    r.erased = esp_partition_erase_range(p, off, len) == ESP_OK;
    vTaskDelay(1);
  }
  r.eraseMs = millis() - t;
  if (r.erased) {
    t = millis();
    uint8_t buf[512];
    r.blank = true;
    for (size_t off = 0; r.blank && off < p->size; off += sizeof(buf)) {
      if (esp_partition_read(p, off, buf, sizeof(buf)) != ESP_OK) {
        r.blank = false;
        break;
      }
      for (uint8_t b : buf) {
        if (b != 0xFF) {
          r.blank = false;
          break;
        }
      }
      if (off % kStep == 0) vTaskDelay(1);
    }
    r.verifyMs = millis() - t;
  }
  return r;
}

}  // namespace voxone::storage
