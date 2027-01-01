// Board descriptor: the only place where GPIO numbers and bus assignments live.
#pragma once

#include <cstddef>
#include <cstdint>

#include "gfx/orientation.h"

namespace voxone {

constexpr int8_t kNoPin = -1;

struct SpiBus {
  int8_t sck;
  int8_t mosi;
  int8_t miso;  // kNoPin when nothing on the bus reads back
};

struct PanelSpec {
  int8_t cs;
  int8_t dc;
  int8_t rst;        // kNoPin: software reset only
  int8_t backlight;  // kNoPin: always on; otherwise active-high GPIO
  uint32_t spiHz;
  gfx::Rotation defaultRotation;
};

struct I2sOut {
  int8_t bclk;
  int8_t lrck;
  int8_t dout;
};

// Local input connector (HARDWARE_TARGETS: A / LEFT, B / RIGHT, KEY / OK, GND) and POWER.
// A/B/KEY have external pull-ups and filtering on the module (plain INPUT); POWER is a NO contact
// to GND with the internal pull-up enabled as well. Which device is on A/B/KEY (EC11, Buttons3 or
// nothing) is the hardware config, not the board.
struct LocalInputPins {
  int8_t a;
  int8_t b;
  int8_t key;
  int8_t power;
  bool encoderReverse;    // swap the EC11 direction for this board's wiring
  bool encoderRestBoth;   // EC11 variant with two transitions per detent
  bool activeLow;         // A/B/KEY: pressed / contact closed = low
  bool powerActiveLow;
  bool powerPullup;       // internal pull-up on POWER
};

// VoxOneBT module connector (M4f): PROTO2 UART (921600 8N1) and the module's I2S master output
// into the S3 (I2S1 RX slave). All kNoPin: no connector, BT is never offered as a source.
struct BtModulePins {
  int8_t uartRx;  // S3 RX <- module TX
  int8_t uartTx;  // S3 TX -> module RX
  int8_t i2sBclk;
  int8_t i2sWs;
  int8_t i2sDin;
};

struct BoardDescriptor {
  const char* name;
  uint32_t psramBytes;  // PSRAM size the chip must report
  SpiBus displayBus;
  PanelSpec panel;
  I2sOut audioOut;  // no audio service yet (M3); part of the conflict check already
  LocalInputPins input;
  BtModulePins btModule;
  // Catalog ids of devices physically fitted on this board (input to the capability catalog).
  const char* const* fitted;
  size_t fittedCount;
};

// Board compiled into this image (one board source per env via build_src_filter).
const BoardDescriptor& board();

}  // namespace voxone
