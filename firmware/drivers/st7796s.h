// ST7796S 320x480 TFT on a write-only 4-wire SPI bus (DC line, optional RST/backlight GPIO).
#pragma once

#include <SPI.h>

#include "board/board.h"
#include "gfx/panel.h"

namespace voxone {

class St7796s final : public gfx::Panel {
 public:
  St7796s(const SpiBus& bus, const PanelSpec& spec);

  // Resets and configures the controller, applies spec.defaultRotation, clears to black and
  // switches the backlight on.
  void begin();

  gfx::Size size() const override { return gfx::logicalSize(rotation_); }
  gfx::Rotation rotation() const override { return rotation_; }
  void setRotation(gfx::Rotation r) override;
  void fillRect(int x, int y, int w, int h, uint16_t rgb565) override;
  void blit(int x, int y, int w, int h, const uint16_t* rgb565) override;
  void blitStride(int x, int y, int w, int h, const uint16_t* rgb565, int stride) override;

 private:
  void command(uint8_t cmd, const uint8_t* data = nullptr, size_t len = 0);
  void window(uint16_t x0, uint16_t y0, uint16_t x1, uint16_t y1);
  void select();
  void deselect();

  SpiBus bus_;
  PanelSpec spec_;
  gfx::Rotation rotation_;
  SPIClass spi_;
};

}  // namespace voxone
