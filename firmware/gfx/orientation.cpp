#include "gfx/orientation.h"

namespace voxone::gfx {

Size logicalSize(Rotation r) {
  const bool landscape = (static_cast<uint8_t>(r) & 1u) != 0;
  return landscape ? Size{kNativeHeight, kNativeWidth} : Size{kNativeWidth, kNativeHeight};
}

uint8_t madctl(Rotation r) {
  switch (r) {
    case Rotation::Portrait:
      return kMadctlMx | kMadctlBgr;
    case Rotation::Landscape:
      return kMadctlMv | kMadctlBgr;
    case Rotation::PortraitFlipped:
      return kMadctlMy | kMadctlBgr;
    case Rotation::LandscapeFlipped:
      return kMadctlMy | kMadctlMx | kMadctlMv | kMadctlBgr;
  }
  return kMadctlMx | kMadctlBgr;
}

}  // namespace voxone::gfx
