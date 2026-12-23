// Static validation of a board descriptor (pins exist, are usable on ESP32-S3 N16R8, no conflicts).
#pragma once

#include <cstdint>

#include "board/board.h"

namespace voxone {

enum class BoardError : uint8_t {
  None,
  MissingPin,   // a required signal has no GPIO
  InvalidPin,   // GPIO does not exist on ESP32-S3
  ReservedPin,  // GPIO used by flash/octal PSRAM, native USB or a strapping function
  PinConflict,  // two signals share one GPIO
  BadPanelClock,
};

struct BoardCheck {
  BoardError error;
  int8_t pin;          // offending GPIO, kNoPin if not applicable
  const char* signal;  // offending signal name, nullptr if none
};

BoardCheck checkBoard(const BoardDescriptor& b);

const char* boardErrorName(BoardError e);

}  // namespace voxone
