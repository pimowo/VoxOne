// FileSystem on the mounted GEN2 LittleFS partition (Arduino LittleFS / esp_littlefs).
#pragma once

#include "storage/file_system.h"

namespace voxone::storage {

class LittleFsFileSystem final : public FileSystem {
 public:
  ReadResult read(const std::string& path, std::string& out, size_t maxBytes) override;
  bool write(const std::string& path, const std::string& data) override;
  bool rename(const std::string& from, const std::string& to) override;
  bool remove(const std::string& path) override;
  bool exists(const std::string& path) override;
  bool makeDir(const std::string& path) override;
};

}  // namespace voxone::storage
