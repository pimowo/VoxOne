#include "storage/littlefs_file_system.h"

#include <LittleFS.h>

namespace voxone::storage {

ReadResult LittleFsFileSystem::read(const std::string& path, std::string& out, size_t maxBytes) {
  if (!LittleFS.exists(path.c_str())) return ReadResult::Missing;
  File f = LittleFS.open(path.c_str(), "r");
  if (!f || f.isDirectory()) return ReadResult::Error;
  const size_t size = f.size();
  if (size > maxBytes) return ReadResult::TooLarge;
  out.assign(size, '\0');
  const size_t n = size == 0 ? 0 : f.read(reinterpret_cast<uint8_t*>(out.data()), size);
  f.close();
  return n == size ? ReadResult::Ok : ReadResult::Error;
}

bool LittleFsFileSystem::write(const std::string& path, const std::string& data) {
  File f = LittleFS.open(path.c_str(), "w");
  if (!f) return false;
  const size_t n = f.write(reinterpret_cast<const uint8_t*>(data.data()), data.size());
  f.flush();
  f.close();
  return n == data.size();
}

// esp_littlefs maps rename() to lfs_rename(), which replaces an existing file atomically.
bool LittleFsFileSystem::rename(const std::string& from, const std::string& to) {
  return LittleFS.rename(from.c_str(), to.c_str());
}

bool LittleFsFileSystem::remove(const std::string& path) {
  return !LittleFS.exists(path.c_str()) || LittleFS.remove(path.c_str());
}

bool LittleFsFileSystem::exists(const std::string& path) { return LittleFS.exists(path.c_str()); }

bool LittleFsFileSystem::makeDir(const std::string& path) {
  return LittleFS.exists(path.c_str()) || LittleFS.mkdir(path.c_str());
}

}  // namespace voxone::storage
