// Strict reader for the small JSON request bodies of API v2 (M2c): one flat object whose values
// are strings, null or booleans. No numbers, arrays, nesting, duplicate keys or trailing data;
// strings must be valid UTF-8 (escapes included, surrogate pairs combined, no lone surrogates).
// Anything else is a parse error and the request is answered 400 without side effects.
#pragma once

#include <cstddef>
#include <string>
#include <vector>

namespace voxone::api {

constexpr size_t kJsonMaxKeys = 8;

struct JsonField {
  enum class Type { String, Null, Bool };
  std::string key;
  Type type = Type::Null;
  std::string str;
  bool boolean = false;
};

class JsonObject {
 public:
  // false on any error; fields are then empty.
  bool parse(const std::string& text);
  const std::vector<JsonField>& fields() const { return fields_; }
  const JsonField* find(const char* key) const;
  // Every key is one of allowed (nullptr-terminated list).
  bool onlyKeys(const char* const* allowed) const;
  void wipe();  // zeroes string contents (request bodies may hold passwords)
  ~JsonObject() { wipe(); }

 private:
  std::vector<JsonField> fields_;
};

}  // namespace voxone::api
