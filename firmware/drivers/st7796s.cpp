#include "drivers/st7796s.h"

#include <Arduino.h>

#include <algorithm>

namespace voxone {

namespace {

// ST7796S command set (datasheet register names).
constexpr uint8_t kSwReset = 0x01;
constexpr uint8_t kSleepIn = 0x10;
constexpr uint8_t kSleepOut = 0x11;
constexpr uint8_t kDisplayOff = 0x28;
constexpr uint8_t kDisplayOn = 0x29;
constexpr uint32_t kBacklightPwmHz = 10000;
constexpr uint8_t kBacklightBits = 8;
constexpr uint8_t kColumnSet = 0x2A;
constexpr uint8_t kRowSet = 0x2B;
constexpr uint8_t kMemoryWrite = 0x2C;
constexpr uint8_t kMadctl = 0x36;
constexpr uint8_t kPixelFormat = 0x3A;

struct InitStep {
  uint8_t cmd;
  uint8_t len;
  uint8_t data[14];
};

// Panel configuration validated on the bench module (VOX-GEN2-01/02 spike).
// Colour inversion stays off (no INVON); MADCTL is applied separately from the rotation.
constexpr InitStep kInit[] = {
    {0xF0, 1, {0xC3}},                    // CSCON: enable command set part 1
    {0xF0, 1, {0x96}},                    // CSCON: enable command set part 2
    {kPixelFormat, 1, {0x55}},            // 16 bit/pixel RGB565
    {0xB4, 1, {0x01}},                    // DIC: 1-dot drive inversion
    {0xB6, 3, {0x80, 0x02, 0x3B}},        // DFC: display function control
    {0xE8, 8, {0x40, 0x8A, 0x00, 0x00, 0x29, 0x19, 0xA5, 0x33}},  // DOCA: output timing
    {0xC1, 1, {0x06}},                    // PWR2
    {0xC2, 1, {0xA7}},                    // PWR3
    {0xC5, 1, {0x18}},                    // VCMPCTL: VCOM
    {0xE0, 14, {0xF0, 0x09, 0x0B, 0x06, 0x04, 0x15, 0x2F, 0x54, 0x42, 0x3C, 0x17, 0x14, 0x18, 0x1B}},  // PGC
    {0xE1, 14, {0xE0, 0x09, 0x0B, 0x06, 0x04, 0x03, 0x2B, 0x43, 0x42, 0x3B, 0x16, 0x14, 0x17, 0x1B}},  // NGC
    {0xB0, 1, {0x80}},                    // IFMODE: SDA carries data in and out (MISO not used)
    {0xB7, 1, {0xC6}},                    // EM: entry mode
    {0xF0, 1, {0x69}},                    // CSCON: disable command set part 2
    {0xF0, 1, {0x3C}},                    // CSCON: disable command set part 1
};

// Pixels are sent MSB first; one line of the widest orientation per chunk.
constexpr size_t kChunkPixels = gfx::kNativeHeight;

}  // namespace

St7796s::St7796s(const SpiBus& bus, const PanelSpec& spec)
    : bus_(bus), spec_(spec), rotation_(spec.defaultRotation), spi_(FSPI) {}

void St7796s::begin() {
  pinMode(spec_.cs, OUTPUT);
  pinMode(spec_.dc, OUTPUT);
  digitalWrite(spec_.cs, HIGH);
  digitalWrite(spec_.dc, HIGH);
  if (spec_.backlight != kNoPin) {
    pinMode(spec_.backlight, OUTPUT);
    digitalWrite(spec_.backlight, LOW);
  }
  spi_.begin(bus_.sck, bus_.miso, bus_.mosi, kNoPin);

  if (spec_.rst != kNoPin) {
    pinMode(spec_.rst, OUTPUT);
    digitalWrite(spec_.rst, LOW);
    delay(10);
    digitalWrite(spec_.rst, HIGH);
  }
  command(kSwReset);
  delay(150);
  for (const InitStep& s : kInit) command(s.cmd, s.data, s.len);
  command(kSleepOut);
  delay(150);
  setRotation(rotation_);
  const gfx::Size sz = size();
  fillRect(0, 0, sz.width, sz.height, 0x0000);
  command(kDisplayOn);
  delay(50);
  if (spec_.backlight != kNoPin) digitalWrite(spec_.backlight, HIGH);
}

void St7796s::setBacklight(uint8_t percent) {
  if (spec_.backlight == kNoPin) return;
  if (percent > 100) percent = 100;
  if (!pwm_) {
    pwm_ = ledcAttach(spec_.backlight, kBacklightPwmHz, kBacklightBits);
    if (!pwm_) {  // no LEDC channel: on / off only
      digitalWrite(spec_.backlight, percent > 0 ? HIGH : LOW);
      return;
    }
  }
  ledcWrite(spec_.backlight, (static_cast<uint32_t>(percent) * ((1u << kBacklightBits) - 1) + 50) / 100);
}

void St7796s::sleep(bool on) {
  if (on == asleep_) return;
  // Datasheet: 5 ms after SLPIN / SLPOUT before the next command; 120 ms between SLPIN and
  // SLPOUT (either order). The panel sleeps only after the 1.2 s goodbye and wakes on a gesture
  // after the wake guard, so the 120 ms wait below is a bound that practically never blocks; the
  // wake itself costs 5 ms of the loop, not 120.
  const uint32_t since = millis() - sleepEdgeMs_;
  if (since < 120) delay(120 - since);
  if (on) {
    command(kDisplayOff);
    command(kSleepIn);
    delay(5);
  } else {
    command(kSleepOut);
    delay(5);
    command(kDisplayOn);
  }
  sleepEdgeMs_ = millis();
  asleep_ = on;
}

void St7796s::setRotation(gfx::Rotation r) {
  rotation_ = r;
  const uint8_t value = gfx::madctl(r);
  command(kMadctl, &value, 1);
}

void St7796s::fillRect(int x, int y, int w, int h, uint16_t rgb565) {
  const gfx::Size sz = size();
  const int x0 = std::max(x, 0);
  const int y0 = std::max(y, 0);
  const int x1 = std::min(x + w, static_cast<int>(sz.width));
  const int y1 = std::min(y + h, static_cast<int>(sz.height));
  if (x0 >= x1 || y0 >= y1) return;

  const uint8_t pixel[2] = {static_cast<uint8_t>(rgb565 >> 8), static_cast<uint8_t>(rgb565)};
  select();
  window(x0, y0, x1 - 1, y1 - 1);
  spi_.writePattern(pixel, sizeof(pixel), static_cast<uint32_t>(x1 - x0) * (y1 - y0));
  deselect();
}

void St7796s::blit(int x, int y, int w, int h, const uint16_t* rgb565) {
  const gfx::Size sz = size();
  if (w <= 0 || h <= 0 || x < 0 || y < 0 || x + w > sz.width || y + h > sz.height) return;

  uint8_t chunk[kChunkPixels * 2];
  size_t left = static_cast<size_t>(w) * h;
  select();
  window(x, y, x + w - 1, y + h - 1);
  while (left > 0) {
    const size_t n = std::min(left, kChunkPixels);
    for (size_t i = 0; i < n; ++i) {
      chunk[2 * i] = static_cast<uint8_t>(rgb565[i] >> 8);
      chunk[2 * i + 1] = static_cast<uint8_t>(rgb565[i]);
    }
    spi_.writeBytes(chunk, n * 2);
    rgb565 += n;
    left -= n;
  }
  deselect();
}

void St7796s::command(uint8_t cmd, const uint8_t* data, size_t len) {
  select();
  digitalWrite(spec_.dc, LOW);
  spi_.write(cmd);
  digitalWrite(spec_.dc, HIGH);
  if (len > 0) spi_.writeBytes(data, len);
  deselect();
}

// Caller holds the bus (select()).
void St7796s::window(uint16_t x0, uint16_t y0, uint16_t x1, uint16_t y1) {
  const uint8_t cols[4] = {static_cast<uint8_t>(x0 >> 8), static_cast<uint8_t>(x0),
                           static_cast<uint8_t>(x1 >> 8), static_cast<uint8_t>(x1)};
  const uint8_t rows[4] = {static_cast<uint8_t>(y0 >> 8), static_cast<uint8_t>(y0),
                           static_cast<uint8_t>(y1 >> 8), static_cast<uint8_t>(y1)};
  digitalWrite(spec_.dc, LOW);
  spi_.write(kColumnSet);
  digitalWrite(spec_.dc, HIGH);
  spi_.writeBytes(cols, sizeof(cols));
  digitalWrite(spec_.dc, LOW);
  spi_.write(kRowSet);
  digitalWrite(spec_.dc, HIGH);
  spi_.writeBytes(rows, sizeof(rows));
  digitalWrite(spec_.dc, LOW);
  spi_.write(kMemoryWrite);
  digitalWrite(spec_.dc, HIGH);
}

void St7796s::select() {
  spi_.beginTransaction(SPISettings(spec_.spiHz, MSBFIRST, SPI_MODE0));
  digitalWrite(spec_.cs, LOW);
}

void St7796s::deselect() {
  digitalWrite(spec_.cs, HIGH);
  spi_.endTransaction();
}

// One address window for the whole rectangle; rows are packed into the same SPI chunks.
void St7796s::blitStride(int x, int y, int w, int h, const uint16_t* rgb565, int stride) {
  const gfx::Size sz = size();
  if (w <= 0 || h <= 0 || stride < w || x < 0 || y < 0 || x + w > sz.width || y + h > sz.height) return;

  // Fast path (M5b): the SPI FIFO loader swaps the bytes of each pixel (Arduino writePixels, the
  // same wire order as the copy below), so the rows go straight from the frame. It reads 32-bit
  // words: the start of every row must be 4-byte aligned and the width even (the UI flush aligns
  // its rectangles to even x and width).
  if (((reinterpret_cast<uintptr_t>(rgb565) & 3u) == 0) && (stride % 2) == 0 && (w % 2) == 0) {
    select();
    window(x, y, x + w - 1, y + h - 1);
    if (w == stride) {
      spi_.writePixels(rgb565, static_cast<uint32_t>(w) * h * 2);
    } else {
      for (int r = 0; r < h; ++r) spi_.writePixels(rgb565 + static_cast<size_t>(r) * stride, static_cast<uint32_t>(w) * 2);
    }
    deselect();
    return;
  }
  uint8_t chunk[kChunkPixels * 2];
  size_t used = 0;
  select();
  window(x, y, x + w - 1, y + h - 1);
  for (int r = 0; r < h; ++r) {
    const uint16_t* row = rgb565 + static_cast<size_t>(r) * stride;
    for (int i = 0; i < w; ++i) {
      chunk[2 * used] = static_cast<uint8_t>(row[i] >> 8);
      chunk[2 * used + 1] = static_cast<uint8_t>(row[i]);
      if (++used == kChunkPixels) {
        spi_.writeBytes(chunk, used * 2);
        used = 0;
      }
    }
  }
  if (used > 0) spi_.writeBytes(chunk, used * 2);
  deselect();
}

}  // namespace voxone
