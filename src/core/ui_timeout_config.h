#ifndef VOXONE_UI_TIMEOUT_CONFIG_H
#define VOXONE_UI_TIMEOUT_CONFIG_H

#include <cstdint>
#include <cstdlib>
#include <cstddef>

struct UiTimeoutSettings {
  uint8_t stationListSeconds = 10;
  uint8_t btTransportSeconds = 10;
  uint8_t menuSeconds = 10;
};

inline bool decodeUiTimeoutRecord(const uint8_t* record, size_t size,
                                  UiTimeoutSettings& settings) {
  if (!record) return false;
  if ((size != 3 || record[0] != 1) &&
      (size != 4 || record[0] != 2))
    return false;
  settings.stationListSeconds = record[1];
  settings.btTransportSeconds = record[2];
  settings.menuSeconds = size == 4 ? record[3] : 10;
  return settings.stationListSeconds <= 120 &&
         settings.btTransportSeconds <= 120 && settings.menuSeconds <= 120;
}

inline bool parseUiTimeout(const char* text, uint8_t& seconds) {
  if (!text || !*text) return false;
  unsigned value = 0;
  for (const char* cursor = text; *cursor; ++cursor) {
    if (*cursor < '0' || *cursor > '9') return false;
    value = value * 10 + static_cast<unsigned>(*cursor - '0');
    if (value > 120) return false;
  }
  seconds = static_cast<uint8_t>(value);
  return true;
}

const UiTimeoutSettings& uiTimeoutConfig();
bool uiTimeoutSave(const UiTimeoutSettings& settings);
bool uiTimeoutReset();
bool uiTimeoutReadPersistent(UiTimeoutSettings& settings, bool& found);
bool uiTimeoutWritePersistent(const UiTimeoutSettings& settings);
bool uiTimeoutErasePersistent();

#endif
