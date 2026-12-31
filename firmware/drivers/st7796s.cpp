#include "drivers/st7796s.h"

#include <Arduino.h>
#include <esp_heap_caps.h>

#include <algorithm>
#include <cstring>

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

// RGB565 in memory is little-endian; the panel takes the high byte first.
inline uint32_t swapPair(uint32_t v) { return ((v & 0xFF00FF00u) >> 8) | ((v & 0x00FF00FFu) << 8); }

void copySwapped(uint16_t* dst, const uint16_t* src, size_t n) {
  size_t i = 0;
  if (((reinterpret_cast<uintptr_t>(src) | reinterpret_cast<uintptr_t>(dst)) & 3u) == 0) {
    const uint32_t* s32 = reinterpret_cast<const uint32_t*>(src);
    uint32_t* d32 = reinterpret_cast<uint32_t*>(dst);
    for (; i + 1 < n; i += 2) *d32++ = swapPair(*s32++);
  }
  for (; i < n; ++i) dst[i] = static_cast<uint16_t>((src[i] >> 8) | (src[i] << 8));
}

}  // namespace

St7796s::St7796s(const SpiBus& bus, const PanelSpec& spec) : bus_(bus), spec_(spec), rotation_(spec.defaultRotation) {}

void St7796s::begin() {
  pinMode(spec_.cs, OUTPUT);
  pinMode(spec_.dc, OUTPUT);
  digitalWrite(spec_.cs, HIGH);
  digitalWrite(spec_.dc, HIGH);
  if (spec_.backlight != kNoPin) {
    pinMode(spec_.backlight, OUTPUT);
    digitalWrite(spec_.backlight, LOW);
  }
  spi_bus_config_t bc = {};
  bc.mosi_io_num = bus_.mosi;
  bc.miso_io_num = -1;  // write-only panel (MISO is not connected to the LCD)
  bc.sclk_io_num = bus_.sck;
  bc.quadwp_io_num = -1;
  bc.quadhd_io_num = -1;
  bc.max_transfer_sz = static_cast<int>(kBouncePixels * 2);
  spi_device_interface_config_t dc = {};
  dc.clock_speed_hz = static_cast<int>(spec_.spiHz);
  dc.mode = 0;
  dc.spics_io_num = -1;  // CS by GPIO: held for a whole burst of queued chunks
  dc.queue_size = 2;
  dc.flags = SPI_DEVICE_HALFDUPLEX;
  for (uint16_t*& b : bounce_) {
    b = static_cast<uint16_t*>(heap_caps_malloc(kBouncePixels * 2, MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL));
  }
  if (bounce_[0] == nullptr || bounce_[1] == nullptr || spi_bus_initialize(SPI2_HOST, &bc, SPI_DMA_CH_AUTO) != ESP_OK ||
      spi_bus_add_device(SPI2_HOST, &dc, &dev_) != ESP_OK) {
    dev_ = nullptr;
    return;
  }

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
  if (dev_ == nullptr || x0 >= x1 || y0 >= y1) return;
  const uint16_t wire = static_cast<uint16_t>((rgb565 >> 8) | (rgb565 << 8));
  size_t left = static_cast<size_t>(x1 - x0) * (y1 - y0);
  window(x0, y0, x1 - 1, y1 - 1);
  while (left > 0) {
    const size_t n = std::min(left, kBouncePixels);
    uint16_t* b = takeBuffer();
    std::fill_n(b, n, wire);
    queue(b, n);
    left -= n;
  }
}

void St7796s::blit(int x, int y, int w, int h, const uint16_t* rgb565) { blitStride(x, y, w, h, rgb565, w); }

// One address window for the whole rectangle; its rows are packed into the bounce buffers.
void St7796s::blitStride(int x, int y, int w, int h, const uint16_t* rgb565, int stride) {
  const gfx::Size sz = size();
  if (dev_ == nullptr || w <= 0 || h <= 0 || stride < w || x < 0 || y < 0 || x + w > sz.width || y + h > sz.height)
    return;
  window(x, y, x + w - 1, y + h - 1);
  uint16_t* b = nullptr;
  size_t used = 0;
  for (int r = 0; r < h; ++r) {
    const uint16_t* row = rgb565 + static_cast<size_t>(r) * stride;
    size_t done = 0;
    while (done < static_cast<size_t>(w)) {
      if (b == nullptr) {
        b = takeBuffer();
        used = 0;
      }
      const size_t n = std::min(static_cast<size_t>(w) - done, kBouncePixels - used);
      copySwapped(b + used, row + done, n);
      used += n;
      done += n;
      if (used == kBouncePixels) {
        queue(b, used);
        b = nullptr;
      }
    }
  }
  if (b != nullptr && used > 0) queue(b, used);
}

uint16_t* St7796s::takeBuffer() {
  const int i = next_;
  next_ ^= 1;
  if (busy_[i]) {
    const uint32_t t0 = micros();
    // Transactions complete in order: collect results until buffer i is free.
    while (busy_[i]) {
      spi_transaction_t* done = nullptr;
      if (spi_device_get_trans_result(dev_, &done, portMAX_DELAY) != ESP_OK) break;
      for (int k = 0; k < 2; ++k) {
        if (done == &trans_[k]) busy_[k] = false;
      }
    }
    waitUs_ += micros() - t0;
  }
  return bounce_[i];
}

void St7796s::queue(uint16_t* buf, size_t pixels) {
  const int i = buf == bounce_[0] ? 0 : 1;
  spi_transaction_t& t = trans_[i];
  t = spi_transaction_t{};
  t.length = pixels * 16;
  t.tx_buffer = buf;
  if (spi_device_queue_trans(dev_, &t, portMAX_DELAY) == ESP_OK) busy_[i] = true;
}

void St7796s::waitIdle() {
  if (dev_ == nullptr) return;
  const uint32_t t0 = micros();
  bool waited = false;
  while (busy_[0] || busy_[1]) {
    waited = true;
    spi_transaction_t* done = nullptr;
    if (spi_device_get_trans_result(dev_, &done, portMAX_DELAY) != ESP_OK) {
      busy_[0] = busy_[1] = false;
      break;
    }
    for (int k = 0; k < 2; ++k) {
      if (done == &trans_[k]) busy_[k] = false;
    }
  }
  if (waited) waitUs_ += micros() - t0;
  deselect();
}

void St7796s::send(const void* data, size_t len) {
  spi_transaction_t t = {};
  t.length = len * 8;
  if (len <= 4) {
    t.flags = SPI_TRANS_USE_TXDATA;
    std::memcpy(t.tx_data, data, len);
  } else {
    t.tx_buffer = data;  // short command parameters: the driver copies non-DMA memory itself
  }
  spi_device_polling_transmit(dev_, &t);
}

void St7796s::command(uint8_t cmd, const uint8_t* data, size_t len) {
  if (dev_ == nullptr) return;
  waitIdle();
  select();
  digitalWrite(spec_.dc, LOW);
  send(&cmd, 1);
  digitalWrite(spec_.dc, HIGH);
  if (len > 0) send(data, len);
  deselect();
}

// Waits for the pixels in flight, then leaves CS low and DC high for the pixel data that follows.
void St7796s::window(uint16_t x0, uint16_t y0, uint16_t x1, uint16_t y1) {
  waitIdle();
  const uint8_t cols[4] = {static_cast<uint8_t>(x0 >> 8), static_cast<uint8_t>(x0),
                           static_cast<uint8_t>(x1 >> 8), static_cast<uint8_t>(x1)};
  const uint8_t rows[4] = {static_cast<uint8_t>(y0 >> 8), static_cast<uint8_t>(y0),
                           static_cast<uint8_t>(y1 >> 8), static_cast<uint8_t>(y1)};
  select();
  digitalWrite(spec_.dc, LOW);
  send(&kColumnSet, 1);
  digitalWrite(spec_.dc, HIGH);
  send(cols, sizeof(cols));
  digitalWrite(spec_.dc, LOW);
  send(&kRowSet, 1);
  digitalWrite(spec_.dc, HIGH);
  send(rows, sizeof(rows));
  digitalWrite(spec_.dc, LOW);
  send(&kMemoryWrite, 1);
  digitalWrite(spec_.dc, HIGH);
}

void St7796s::select() {
  if (selected_) return;
  digitalWrite(spec_.cs, LOW);
  selected_ = true;
}

void St7796s::deselect() {
  if (!selected_) return;
  digitalWrite(spec_.cs, HIGH);
  selected_ = false;
}

}  // namespace voxone
