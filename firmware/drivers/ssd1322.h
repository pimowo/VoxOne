// SSD1322 256x64 OLED, 16 grey levels, write-only 4-wire SPI (DC line, optional RST).
// Own driver (VOX-GEN2-20) from the controller datasheet; the register values (clock, multiplex,
// remap, enhancement, phase, precharge, VCOMH, column offset 28 for a 256-column glass) are the
// ones proven on the M0 panel by GEN1 (gen1-r11c-hw07, profiles/m0.h, src/SSD1322); no GEN1 code.
// Frame format: Gray4Canvas order (two pixels per byte, high nibble = even x), the same as the
// controller's nibble-remapped GDDRAM, so a rectangle goes out row by row without conversion.
#pragma once

#include <SPI.h>

#include <cstddef>
#include <cstdint>
#include <initializer_list>

namespace voxone {

struct Ssd1322Pins {
  int sck = -1, mosi = -1, cs = -1, dc = -1, rst = -1;  // rst -1 = not wired (power-on reset)
  uint32_t spiHz = 8000000;                               // datasheet max 10 MHz (100 ns cycle)
};

class Ssd1322 {
 public:
  static constexpr int kWidth = 256;
  static constexpr int kHeight = 64;

  explicit Ssd1322(const Ssd1322Pins& pins) : pins_(pins), spi_(FSPI) {}
  void begin();
  // Sends the rectangle (x, y, w, h) of a 256x64 4 bpp frame; x and w are widened to the
  // controller's 4-pixel column units.
  void flush(const uint8_t* frame, int x, int y, int w, int h);
  void setContrast(uint8_t current);   // C1h, 0..255 (GEN1 default 0x7F)
  void setInverted(bool on);           // A7h / A6h
  void setSleep(bool on);              // AEh / AFh
  uint32_t bytesSent() const { return bytes_; }

 private:
  void command(uint8_t c);
  void data(const uint8_t* d, size_t n);
  void cmd(uint8_t c, std::initializer_list<uint8_t> args);

  Ssd1322Pins pins_;
  SPIClass spi_;
  uint32_t bytes_ = 0;
};

}  // namespace voxone
