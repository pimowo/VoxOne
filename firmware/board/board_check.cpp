#include "board/board_check.h"

#include <cstddef>

namespace voxone {

namespace {

struct Signal {
  const char* name;
  int8_t pin;
  bool required;
};

bool exists(int8_t pin) { return (pin >= 0 && pin <= 21) || (pin >= 26 && pin <= 48); }

// N16R8: GPIO26-32 quad flash, GPIO33-37 octal PSRAM; GPIO19/20 native USB (log console);
// GPIO0/3/45/46 strapping pins.
bool reserved(int8_t pin) {
  return (pin >= 26 && pin <= 37) || pin == 19 || pin == 20 || pin == 0 || pin == 3 ||
         pin == 45 || pin == 46;
}

}  // namespace

BoardCheck checkBoard(const BoardDescriptor& b) {
  const Signal signals[] = {
      {"display.sck", b.displayBus.sck, true},  {"display.mosi", b.displayBus.mosi, true},
      {"display.miso", b.displayBus.miso, false}, {"panel.cs", b.panel.cs, true},
      {"panel.dc", b.panel.dc, true},           {"panel.rst", b.panel.rst, false},
      {"panel.backlight", b.panel.backlight, false}, {"audio.bclk", b.audioOut.bclk, true},
      {"audio.lrck", b.audioOut.lrck, true},    {"audio.dout", b.audioOut.dout, true},
      {"input.a", b.input.a, false},            {"input.b", b.input.b, false},
      {"input.key", b.input.key, false},        {"input.power", b.input.power, false},
      {"bt.uart_rx", b.btModule.uartRx, false}, {"bt.uart_tx", b.btModule.uartTx, false},
      {"bt.i2s_bclk", b.btModule.i2sBclk, false}, {"bt.i2s_ws", b.btModule.i2sWs, false},
      {"bt.i2s_din", b.btModule.i2sDin, false},
  };
  constexpr size_t kCount = sizeof(signals) / sizeof(signals[0]);

  for (size_t i = 0; i < kCount; ++i) {
    const Signal& s = signals[i];
    if (s.pin == kNoPin) {
      if (s.required) return {BoardError::MissingPin, kNoPin, s.name};
      continue;
    }
    if (!exists(s.pin)) return {BoardError::InvalidPin, s.pin, s.name};
    if (reserved(s.pin)) return {BoardError::ReservedPin, s.pin, s.name};
    for (size_t j = 0; j < i; ++j) {
      if (signals[j].pin == s.pin) return {BoardError::PinConflict, s.pin, s.name};
    }
  }
  // 80 MHz is the ESP32-S3 GPSPI maximum; the bench value (40 MHz) was validated in the spike.
  if (b.panel.spiHz == 0 || b.panel.spiHz > 80'000'000) {
    return {BoardError::BadPanelClock, kNoPin, "panel.spiHz"};
  }
  return {BoardError::None, kNoPin, nullptr};
}

const char* boardErrorName(BoardError e) {
  switch (e) {
    case BoardError::None:
      return "ok";
    case BoardError::MissingPin:
      return "missing-pin";
    case BoardError::InvalidPin:
      return "invalid-pin";
    case BoardError::ReservedPin:
      return "reserved-pin";
    case BoardError::PinConflict:
      return "pin-conflict";
    case BoardError::BadPanelClock:
      return "bad-panel-clock";
  }
  return "unknown";
}

}  // namespace voxone
