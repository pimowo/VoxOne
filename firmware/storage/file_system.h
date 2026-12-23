// Minimal file access used by GEN2 services; implemented by LittleFS on the device and by
// in-memory / POSIX fakes on the host.
#pragma once

#include <cstddef>
#include <string>

namespace voxone::storage {

enum class ReadResult { Ok, Missing, TooLarge, Error };

class FileSystem {
 public:
  virtual ~FileSystem() = default;

  // Reads the whole file; TooLarge if it holds more than maxBytes.
  virtual ReadResult read(const std::string& path, std::string& out, size_t maxBytes) = 0;
  // Creates or truncates the file and writes all bytes; false if anything failed (the file may
  // then hold a prefix of the data).
  virtual bool write(const std::string& path, const std::string& data) = 0;
  // Replaces `to` atomically if it exists.
  virtual bool rename(const std::string& from, const std::string& to) = 0;
  virtual bool remove(const std::string& path) = 0;  // true also if it did not exist
  virtual bool exists(const std::string& path) = 0;
  virtual bool makeDir(const std::string& path) = 0;  // true also if it exists
};

}  // namespace voxone::storage
