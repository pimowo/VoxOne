#include "config/selection.h"

#include <algorithm>

namespace voxone::config {

const char* slotKey(Slot s) {
  switch (s) {
    case Slot::Display:
      return "display";
    case Slot::AudioOut:
      return "audio_out";
    case Slot::Input:
      return "input";
    case Slot::Power:
      return "power";
  }
  return "?";
}

Category slotCategory(Slot s) {
  switch (s) {
    case Slot::Display:
      return Category::Display;
    case Slot::AudioOut:
      return Category::AudioOutput;
    case Slot::Input:
      return Category::Input;
    case Slot::Power:
      return Category::Power;
  }
  return Category::Display;
}

bool Selection::optionEnabled(const char* id) const {
  return std::binary_search(options.begin(), options.end(), std::string(id));
}

void Selection::setOption(const char* id, bool on) {
  const std::string key(id);
  const auto it = std::lower_bound(options.begin(), options.end(), key);
  const bool present = it != options.end() && *it == key;
  if (on && !present) options.insert(it, key);
  if (!on && present) options.erase(it);
}

}  // namespace voxone::config
