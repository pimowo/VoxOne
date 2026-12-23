#ifndef VOXONE_TFT_THEME_SUPPORT_H
#define VOXONE_TFT_THEME_SUPPORT_H

#include "../hardware/runtime_hardware_config.h"

namespace voxone {
namespace tft_theme {

inline bool supported(bool rendererActive,
                      hardware::RuntimeDisplay selectedDisplay) {
  return rendererActive &&
         selectedDisplay == hardware::RuntimeDisplay::St7796s_480x320;
}

}  // namespace tft_theme
}  // namespace voxone

#endif
