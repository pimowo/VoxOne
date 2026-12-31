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

  // M5b. Backlight 0..100 % (LEDC PWM on the backlight GPIO; 0 = off). No backlight pin: no-op.
  void setBacklight(uint8_t percent);
  // SOFT_STANDBY: DISPOFF + SLPIN (GRAM kept, panel driver off) / SLPOUT + DISPON. Waking waits
  // the 120 ms the controller needs after SLPOUT; the caller keeps the backlight off meanwhile.
  void sleep(bool on);
  bool asleep() const { return asleep_; }

 private:
  void command(uint8_t cmd, const uint8_t* data = nullptr, size_t len = 0);
  void window(uint16_t x0, uint16_t y0, uint16_t x1, uint16_t y1);
  void select();
  void deselect();

  SpiBus bus_;
  PanelSpec spec_;
  gfx::Rotation rotation_;
  SPIClass spi_;
  bool pwm_ = false;
  bool asleep_ = false;
  uint32_t sleepEdgeMs_ = 0;  // millis() of the last SLPIN / SLPOUT
};

}  // namespace voxone
