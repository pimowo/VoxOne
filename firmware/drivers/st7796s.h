// ST7796S 320x480 TFT on a write-only 4-wire SPI bus (DC line, optional RST/backlight GPIO).
//
// Transport (M5c): the ESP-IDF SPI master with DMA on SPI2 (FSPI). Commands go out as short
// polling transactions; pixels are copied (with the RGB565 byte swap the panel needs) into two
// internal DMA bounce buffers and queued, so the wire time of a frame runs in the background:
// blitStride() returns once the last chunk is queued, the CPU only pays for the copy. Each call
// that needs the bus for a new command (window, sleep, rotation) first waits for the pixels in
// flight; CS stays low from the address window until those pixels are out.
#pragma once

#include <driver/spi_master.h>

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
  // Returns when every pixel handed to the driver is on the wire.
  void waitIdle();
  // Time spent blocked waiting for the wire (a free bounce buffer or the idle bus), since boot.
  uint64_t waitUs() const { return waitUs_; }
  bool ready() const { return dev_ != nullptr; }

  static constexpr size_t kBouncePixels = 4096;  // 8 KiB each, two buffers in internal DMA RAM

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
  void send(const void* data, size_t len);  // polling, bus idle, DC set by the caller
  uint16_t* takeBuffer();                   // a free bounce buffer (waits for its last transfer)
  void queue(uint16_t* buf, size_t pixels);

  SpiBus bus_;
  PanelSpec spec_;
  gfx::Rotation rotation_;
  spi_device_handle_t dev_ = nullptr;
  uint16_t* bounce_[2] = {nullptr, nullptr};
  spi_transaction_t trans_[2] = {};
  bool busy_[2] = {false, false};
  int next_ = 0;
  bool selected_ = false;
  uint64_t waitUs_ = 0;
  bool pwm_ = false;
  bool asleep_ = false;
  uint32_t sleepEdgeMs_ = 0;  // millis() of the last SLPIN / SLPOUT
};

}  // namespace voxone
