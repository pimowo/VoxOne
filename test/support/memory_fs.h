// In-memory FileSystem with fault injection for host tests (power loss / I/O errors).
#pragma once

#include <map>
#include <set>
#include <string>

#include "storage/file_system.h"

namespace voxone::test {

class MemoryFs final : public storage::FileSystem {
 public:
  std::map<std::string, std::string> files;
  std::set<std::string> dirs;

  // Faults (one-shot unless noted).
  long writePrefixOnFail = -1;  // next write keeps only this many bytes and fails
  bool failRename = false;
  bool failRead = false;     // persistent
  bool failMkdir = false;    // persistent
  bool corruptRead = false;  // next read of a temp file returns flipped data

  int writes = 0;
  int renames = 0;

  storage::ReadResult read(const std::string& path, std::string& out, size_t maxBytes) override {
    if (failRead) return storage::ReadResult::Error;
    const auto it = files.find(path);
    if (it == files.end()) return storage::ReadResult::Missing;
    if (it->second.size() > maxBytes) return storage::ReadResult::TooLarge;
    out = it->second;
    if (corruptRead && path.size() > 4 && path.substr(path.size() - 4) == ".tmp") {
      corruptRead = false;
      if (!out.empty()) out[0] = static_cast<char>(out[0] ^ 0x01);
    }
    return storage::ReadResult::Ok;
  }

  bool write(const std::string& path, const std::string& data) override {
    ++writes;
    if (writePrefixOnFail >= 0) {
      files[path] = data.substr(0, static_cast<size_t>(writePrefixOnFail));
      writePrefixOnFail = -1;
      return false;
    }
    files[path] = data;
    return true;
  }

  bool rename(const std::string& from, const std::string& to) override {
    ++renames;
    if (failRename) {
      failRename = false;
      return false;
    }
    const auto it = files.find(from);
    if (it == files.end()) return false;
    files[to] = it->second;
    files.erase(from);
    return true;
  }

  bool remove(const std::string& path) override {
    files.erase(path);
    return true;
  }

  bool exists(const std::string& path) override { return files.count(path) != 0 || dirs.count(path) != 0; }

  bool makeDir(const std::string& path) override {
    if (failMkdir) return false;
    dirs.insert(path);
    return true;
  }
};

}  // namespace voxone::test
