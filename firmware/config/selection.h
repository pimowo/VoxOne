// User hardware preferences (what the owner wants fitted/used), stored in the GEN2 config file.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "config/catalog.h"

namespace voxone::config {

// One-of choices. Frozen order and keys: they are part of config format v1.
enum class Slot : uint8_t { Display = 0, AudioOut = 1, Input = 2, Power = 3 };
constexpr size_t kSlotCount = 4;
constexpr Slot kSlots[kSlotCount] = {Slot::Display, Slot::AudioOut, Slot::Input, Slot::Power};

const char* slotKey(Slot s);  // "display", "audio_out", "input", "power"
Category slotCategory(Slot s);

struct Selection {
  // Catalog id per slot; empty = nothing selectable on this board/build (e.g. no power mode yet).
  std::array<std::string, kSlotCount> slots;
  // Enabled yes/no options (catalog ids of category Option), sorted and unique.
  std::vector<std::string> options;

  const std::string& slot(Slot s) const { return slots[static_cast<size_t>(s)]; }
  std::string& slot(Slot s) { return slots[static_cast<size_t>(s)]; }
  bool optionEnabled(const char* id) const;
  void setOption(const char* id, bool on);  // keeps options sorted and unique

  bool operator==(const Selection&) const = default;
};

}  // namespace voxone::config
