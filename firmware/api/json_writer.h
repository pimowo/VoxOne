// Minimal streaming JSON writer (objects, arrays, strings, numbers, booleans, null).
#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace voxone::api {

class JsonWriter {
 public:
  JsonWriter& beginObject();
  JsonWriter& endObject();
  JsonWriter& beginArray();
  JsonWriter& endArray();
  JsonWriter& key(const char* k);

  JsonWriter& value(const char* s);  // nullptr -> null
  JsonWriter& value(const std::string& s) { return value(s.c_str()); }
  JsonWriter& value(bool b);
  JsonWriter& value(int64_t n);
  JsonWriter& value(uint32_t n) { return value(static_cast<int64_t>(n)); }
  JsonWriter& null();
  // A complete JSON value produced by this writer elsewhere (trusted, never peer input).
  JsonWriter& raw(const std::string& json);

  // Convenience: key + value.
  template <typename T>
  JsonWriter& field(const char* k, T v) {
    key(k);
    return value(v);
  }

  const std::string& str() const { return out_; }

 private:
  void separator();
  void string(const char* s);

  std::string out_;
  std::vector<bool> first_;  // per open container: no element written yet
  bool afterKey_ = false;
};

}  // namespace voxone::api
