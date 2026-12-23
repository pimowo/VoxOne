#ifndef VOXONE_SOURCE_CATALOG_H
#define VOXONE_SOURCE_CATALOG_H

#include <stdint.h>
#include <string.h>

// Append new identities: SourceId values are persisted in the startup-source
// byte, exchanged by the runtime UI and must remain stable across firmware
// updates.
enum class SourceId : uint8_t {
  Web = 0,
  Bluetooth = 1,
  HomeAssistant = 2,
  Dlna = 3,
  // Value 4 is retired and must not be reused.
  Local = 5,
};
constexpr uint8_t kRetiredSourceId = 4;
constexpr bool sourceIdAssigned(uint8_t id) {
  return id <= static_cast<uint8_t>(SourceId::Local) && id != kRetiredSourceId;
}

// The old play-mode byte is unused by VoxOne. A tagged value distinguishes a
// configured startup source from legacy records whose byte had another use.
constexpr uint8_t kStartupSourceTag = 0xC0;
constexpr uint8_t startupSourceValue(SourceId source) {
  return static_cast<uint8_t>(kStartupSourceTag |
                              static_cast<uint8_t>(source));
}
struct StartupSourceChoice {
  SourceId source;
  bool valid;
};
inline StartupSourceChoice decodeStartupSource(uint8_t stored) {
  if ((stored & 0xF8U) == kStartupSourceTag) {
    const uint8_t id = stored & 0x07U;
    return sourceIdAssigned(id)
               ? StartupSourceChoice{static_cast<SourceId>(id), true}
               : StartupSourceChoice{SourceId::Web, false};
  }
  // Untagged v5/v6 and older v7 records did not have this setting.
  return {SourceId::Web, stored < 0x20U};
}

constexpr uint8_t sourceBit(SourceId source) {
  return static_cast<uint8_t>(1U << static_cast<uint8_t>(source));
}

constexpr uint8_t kCoreSourceMask =
    sourceBit(SourceId::Web);

constexpr uint8_t sourceMaskForCapabilities(bool supportsBluetooth,
                                            bool supportsHa,
                                            bool supportsDlna,
                                            bool supportsLocal) {
  return kCoreSourceMask |
      (supportsBluetooth ? sourceBit(SourceId::Bluetooth) : 0U) |
      (supportsHa ? sourceBit(SourceId::HomeAssistant) : 0U) |
      (supportsDlna ? sourceBit(SourceId::Dlna) : 0U) |
      (supportsLocal ? sourceBit(SourceId::Local) : 0U);
}

constexpr bool sourceIncluded(uint8_t mask, SourceId source) {
  return (mask & sourceBit(source)) != 0;
}

constexpr const char* sourceApiName(SourceId source) {
  return source == SourceId::Web ? "radio" :
         source == SourceId::Bluetooth ? "bt" :
         source == SourceId::HomeAssistant ? "ha" :
         source == SourceId::Dlna ? "dlna" : "local";
}

constexpr const char* sourceMenuLabel(SourceId source) {
  return source == SourceId::Web ? "WEB Radio" :
         source == SourceId::Bluetooth ? "Bluetooth" :
         source == SourceId::HomeAssistant ? "Home Assistant" :
         source == SourceId::Dlna ? "DLNA" : "Karta SD";
}

// Shared idle PLAYER names. Source IDs and persisted selection stay unchanged.
constexpr const char* sourcePlayerIdleLabel(SourceId source) {
  return source == SourceId::Web ? "WEB Radio" :
         source == SourceId::Bluetooth ? "Bluetooth" :
         source == SourceId::HomeAssistant ? "Home Assistant" :
         source == SourceId::Dlna ? "Serwer DLNA" : "Karta SD";
}

inline bool parseSourceId(const char* value, SourceId& source) {
  if (!value) return false;
  if (strcmp(value, "radio") == 0 || strcmp(value, "web") == 0)
    source = SourceId::Web;
  else if (strcmp(value, "bt") == 0)
    source = SourceId::Bluetooth;
  else if (strcmp(value, "ha") == 0)
    source = SourceId::HomeAssistant;
  else if (strcmp(value, "dlna") == 0)
    source = SourceId::Dlna;
  else if (strcmp(value, "local") == 0 || strcmp(value, "sd") == 0)
    source = SourceId::Local;
  else
    return false;
  return true;
}

#endif
