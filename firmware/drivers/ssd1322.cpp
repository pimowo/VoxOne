#include "drivers/ssd1322.h"

#include <Arduino.h>

namespace voxone {

namespace {
constexpr uint8_t kColumnOffset = 28;  // (480 - 256) / 2 / 4: the glass sits in the middle of the 480 columns
}

void Ssd1322::command(uint8_t c) {
  digitalWrite(pins_.dc, LOW);
  digitalWrite(pins_.cs, LOW);
  spi_.transfer(c);
  digitalWrite(pins_.cs, HIGH);
}

void Ssd1322::data(const uint8_t* d, size_t n) {
  digitalWrite(pins_.dc, HIGH);
  digitalWrite(pins_.cs, LOW);
  spi_.writeBytes(d, n);
  digitalWrite(pins_.cs, HIGH);
  bytes_ += n;
}

void Ssd1322::cmd(uint8_t c, std::initializer_list<uint8_t> args) {
  spi_.beginTransaction(SPISettings(pins_.spiHz, MSBFIRST, SPI_MODE3));
  command(c);
  if (args.size() > 0) data(args.begin(), args.size());
  spi_.endTransaction();
}

void Ssd1322::begin() {
  pinMode(pins_.cs, OUTPUT);
  pinMode(pins_.dc, OUTPUT);
  digitalWrite(pins_.cs, HIGH);
  if (pins_.rst >= 0) {
    pinMode(pins_.rst, OUTPUT);
    digitalWrite(pins_.rst, LOW);
    delay(10);
    digitalWrite(pins_.rst, HIGH);
    delay(50);
  }
  spi_.begin(pins_.sck, -1, pins_.mosi, -1);
  cmd(0xFD, {0x12});        // unlock
  cmd(0xAE, {});            // sleep on (display off) during setup
  cmd(0xB3, {0x91});        // front clock divider / oscillator
  cmd(0xCA, {0x3F});        // multiplex 64
  cmd(0xA2, {0x00});        // display offset
  cmd(0xA1, {0x00});        // start line
  cmd(0xA0, {0x14, 0x11});  // nibble remap, COM scan N-1..0, dual COM
  cmd(0xB5, {0x00});        // GPIO off
  cmd(0xAB, {0x01});        // internal VDD regulator
  cmd(0xB4, {0xA0, 0xB5});  // enhancement A: external VSL, normal
  cmd(0xC1, {0x7F});        // contrast current
  cmd(0xC7, {0x0F});        // master contrast
  cmd(0xB9, {});            // linear grey table
  cmd(0xB1, {0xE2});        // phase length
  cmd(0xD1, {0xA2, 0x20});  // enhancement B
  cmd(0xBB, {0x1F});        // precharge voltage
  cmd(0xB6, {0x08});        // second precharge period
  cmd(0xBE, {0x07});        // VCOMH
  cmd(0xA6, {});            // normal display
  cmd(0xA9, {});            // exit partial display
  static uint8_t black[kWidth / 2] = {};
  // Clear the whole GDDRAM window before the panel turns on (no power-on garbage).
  spi_.beginTransaction(SPISettings(pins_.spiHz, MSBFIRST, SPI_MODE3));
  command(0x15);
  const uint8_t cols[2] = {kColumnOffset, static_cast<uint8_t>(kColumnOffset + kWidth / 4 - 1)};
  data(cols, 2);
  command(0x75);
  const uint8_t rows[2] = {0, kHeight - 1};
  data(rows, 2);
  command(0x5C);
  for (int y = 0; y < kHeight; ++y) data(black, sizeof(black));
  spi_.endTransaction();
  cmd(0xAF, {});            // display on
}

void Ssd1322::flush(const uint8_t* frame, int x, int y, int w, int h) {
  if (w <= 0 || h <= 0) return;
  int x0 = x < 0 ? 0 : x & ~3;
  int x1 = x + w > kWidth ? kWidth : ((x + w + 3) & ~3);
  const int y0 = y < 0 ? 0 : y;
  const int y1 = y + h > kHeight ? kHeight : y + h;
  if (x0 >= x1 || y0 >= y1) return;
  spi_.beginTransaction(SPISettings(pins_.spiHz, MSBFIRST, SPI_MODE3));
  command(0x15);
  const uint8_t cols[2] = {static_cast<uint8_t>(kColumnOffset + x0 / 4), static_cast<uint8_t>(kColumnOffset + x1 / 4 - 1)};
  data(cols, 2);
  command(0x75);
  const uint8_t rows[2] = {static_cast<uint8_t>(y0), static_cast<uint8_t>(y1 - 1)};
  data(rows, 2);
  command(0x5C);
  for (int r = y0; r < y1; ++r) data(frame + r * (kWidth / 2) + x0 / 2, static_cast<size_t>((x1 - x0) / 2));
  spi_.endTransaction();
}

void Ssd1322::setContrast(uint8_t current) { cmd(0xC1, {current}); }
void Ssd1322::setInverted(bool on) { cmd(on ? 0xA7 : 0xA6, {}); }
void Ssd1322::setSleep(bool on) { cmd(on ? 0xAE : 0xAF, {}); }

}  // namespace voxone
