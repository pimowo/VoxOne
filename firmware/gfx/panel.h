// Minimal graphics output interface implemented by panel drivers.
// Colours are RGB565; coordinates are logical (after rotation) and clipped by the driver.
#pragma once

#include <cstddef>
#include <cstdint>

#include "gfx/orientation.h"

namespace voxone::gfx {

class Panel {
 public:
  virtual ~Panel() = default;

  virtual Size size() const = 0;
  virtual Rotation rotation() const = 0;
  // Runtime orientation change; the content must be redrawn afterwards.
  virtual void setRotation(Rotation r) = 0;

  virtual void fillRect(int x, int y, int w, int h, uint16_t rgb565) = 0;
  // Writes a w*h block of row-major RGB565 pixels; the block must lie inside the panel.
  virtual void blit(int x, int y, int w, int h, const uint16_t* rgb565) = 0;
  // Writes the w*h block at (x, y) of a larger frame whose rows are `stride` pixels apart
  // (dirty rectangles of a frame buffer). Default: one blit per row.
  virtual void blitStride(int x, int y, int w, int h, const uint16_t* rgb565, int stride) {
    for (int r = 0; r < h; ++r) blit(x, y + r, w, 1, rgb565 + static_cast<size_t>(r) * stride);
  }
};

constexpr uint16_t rgb565(uint8_t r, uint8_t g, uint8_t b) {
  return static_cast<uint16_t>(((r & 0xF8u) << 8) | ((g & 0xFCu) << 3) | (b >> 3));
}

}  // namespace voxone::gfx
