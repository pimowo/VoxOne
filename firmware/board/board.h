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

struct BoardDescriptor {
  const char* name;
  uint32_t psramBytes;  // PSRAM size the chip must report
  SpiBus displayBus;
  PanelSpec panel;
  I2sOut audioOut;  // no audio service yet (M3); part of the conflict check already
  // Catalog ids of devices physically fitted on this board (input to the capability catalog).
  const char* const* fitted;
  size_t fittedCount;
};

// Board compiled into this image (one board source per env via build_src_filter).
const BoardDescriptor& board();

}  // namespace voxone
