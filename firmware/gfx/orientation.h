// Panel orientation model (hardware independent).
//
// Native panel RAM is portrait kNativeWidth x kNativeHeight. A Rotation selects how logical
// (x, y) drawing coordinates map onto it; the controller applies the mapping through MADCTL
// (MV exchanges the address counters, MX mirrors the column, MY mirrors the row).
#pragma once

#include <cstdint>

namespace voxone::gfx {

constexpr uint16_t kNativeWidth = 320;
constexpr uint16_t kNativeHeight = 480;

// Landscape = orientation of the VOX-GEN2-01/02 spike image (MADCTL MV).
enum class Rotation : uint8_t {
  Portrait = 0,
  Landscape = 1,
  PortraitFlipped = 2,
  LandscapeFlipped = 3,
};

constexpr Rotation rotate180(Rotation r) {
  return static_cast<Rotation>((static_cast<uint8_t>(r) + 2u) & 3u);
}

struct Size {
  uint16_t width;
  uint16_t height;
};

// Logical drawing area for a rotation.
Size logicalSize(Rotation r);

// MADCTL bits.
constexpr uint8_t kMadctlMy = 0x80;
constexpr uint8_t kMadctlMx = 0x40;
constexpr uint8_t kMadctlMv = 0x20;
constexpr uint8_t kMadctlBgr = 0x08;

// MADCTL value (MY/MX/MV + BGR colour order) for a rotation.
uint8_t madctl(Rotation r);

}  // namespace voxone::gfx
