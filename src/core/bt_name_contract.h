#ifndef VOXONE_BT_NAME_CONTRACT_H
#define VOXONE_BT_NAME_CONTRACT_H

#include "wifi_config_parser.h"
#include <stddef.h>
#include <stdint.h>

namespace voxone { namespace bt_name {
constexpr size_t kMaximumBytes = 32;
inline bool valid(const char* value, size_t length) {
  if (!value || length == 0 || length > kMaximumBytes ||
      value[0] == ' ' || value[length - 1] == ' ' ||
      !wifi_config::validUtf8(reinterpret_cast<const uint8_t*>(value), length))
    return false;
  for (size_t i = 0; i < length; ++i) {
    const uint8_t c = static_cast<uint8_t>(value[i]);
    if (c < 0x20 || c == 0x7f) return false;
  }
  return true;
}
}}
#endif
