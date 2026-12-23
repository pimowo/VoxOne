// FileSystem on a host directory (paths are relative to root). Used by the host API server.
#pragma once

#include <sys/stat.h>

#include <cstdio>
#include <fstream>
#include <sstream>
#include <string>

#include "storage/file_system.h"

namespace voxone::test {

class PosixFs final : public storage::FileSystem {
 public:
  explicit PosixFs(std::string root) : root_(std::move(root)) {}

  storage::ReadResult read(const std::string& path, std::string& out, size_t maxBytes) override {
    struct stat st;
    if (::stat(full(path).c_str(), &st) != 0) return storage::ReadResult::Missing;
    if (static_cast<size_t>(st.st_size) > maxBytes) return storage::ReadResult::TooLarge;
    std::ifstream f(full(path), std::ios::binary);
    if (!f) return storage::ReadResult::Error;
    std::ostringstream ss;
    ss << f.rdbuf();
    out = ss.str();
    return storage::ReadResult::Ok;
  }

  bool write(const std::string& path, const std::string& data) override {
    std::ofstream f(full(path), std::ios::binary | std::ios::trunc);
    f.write(data.data(), static_cast<std::streamsize>(data.size()));
    f.flush();
    return static_cast<bool>(f);
  }

  bool rename(const std::string& from, const std::string& to) override {
    return std::rename(full(from).c_str(), full(to).c_str()) == 0;  // POSIX: atomic replace
  }

  bool remove(const std::string& path) override {
    return std::remove(full(path).c_str()) == 0 || !exists(path);
  }

  bool exists(const std::string& path) override {
    struct stat st;
    return ::stat(full(path).c_str(), &st) == 0;
  }

  bool makeDir(const std::string& path) override {
    return ::mkdir(full(path).c_str(), 0700) == 0 || exists(path);
  }

 private:
  std::string full(const std::string& p) const { return root_ + p; }
  std::string root_;
};

}  // namespace voxone::test
