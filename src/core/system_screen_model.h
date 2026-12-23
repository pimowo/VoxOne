#ifndef VOXONE_SYSTEM_SCREEN_MODEL_H
#define VOXONE_SYSTEM_SCREEN_MODEL_H

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

namespace voxone::system_screen {

constexpr const char* kVolumeTitle = "Głośność";
constexpr const char* kSourceTitle = "Źródło";
constexpr const char* kGoodbye = "Do widzenia!";

inline const char* bootSsid(const char* configuredSsid) {
  return configuredSsid && configuredSsid[0] ? configuredSsid : "";
}

inline const char* currentIp(bool connected, const char* ip,
                             uint16_t height) {
  return connected && height > 32 && ip && ip[0] ? ip : "";
}

inline const char* volumeScreenIp(bool connected, const char* ip) {
  return connected && ip && ip[0] ? ip : "";
}

inline void volumeScreenPercent(char* output, size_t size, uint8_t percent) {
  if (!output || size == 0) return;
  snprintf(output, size, "%u%%",
           static_cast<unsigned>(percent > 100 ? 100 : percent));
}

inline void volumePercent(char* output, size_t size, uint8_t percent,
                          bool muted, bool lineOutEnabled = false) {
  if (!output || size == 0) return;
  if (muted) snprintf(output, size, "MUTE");
  else if (lineOutEnabled) snprintf(output, size, "LINE");
  else snprintf(output, size, "%u%%",
                static_cast<unsigned>(percent > 100 ? 100 : percent));
}

}  // namespace voxone::system_screen

#endif
