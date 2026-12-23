#include <array>
#include <cassert>
#include <cstdint>
#include <cstring>

#include "../src/SSD1322/ssd1322_dirty_rows.h"
#include "../src/displays/ssd1322_live_v5.h"

using namespace voxone_oled_lab_m0;

struct Canvas {
  std::array<uint8_t, 256 * 64> pixels{};
  std::array<uint8_t, 256 * 64> touched{};
  unsigned fullClears = 0;
  void fillScreen(uint16_t color) {
    pixels.fill(static_cast<uint8_t>(color));
    touched.fill(1);
    ++fullClears;
  }
  void fillRect(int16_t x, int16_t y, int16_t w, int16_t h, uint16_t color) {
    for (int row = y; row < y + h; ++row)
      for (int col = x; col < x + w; ++col) {
        assert(col >= 0 && col < 256 && row >= 0 && row < 64);
        pixels[row * 256 + col] = static_cast<uint8_t>(color);
        touched[row * 256 + col] = 1;
      }
  }
  void resetTouches() { touched.fill(0); }
  uint8_t at(int x, int y) const { return pixels[y * 256 + x]; }
};

static void assertTouchedOnly(const Canvas& canvas, Rect rect) {
  for (int y = 0; y < 64; ++y)
    for (int x = 0; x < 256; ++x)
      if (canvas.touched[y * 256 + x])
        assert(x >= rect.x && x < rect.x + rect.w &&
               y >= rect.y && y < rect.y + rect.h);
}

static void assertSameAsFull(const Canvas& incremental, const Frame& frame) {
  Canvas full;
  render(full, frame);
  assert(incremental.pixels == full.pixels);
}

static std::array<uint8_t, 256 * 64 / 2> pack(
    const std::array<uint8_t, 256 * 64>& pixels) {
  std::array<uint8_t, 256 * 64 / 2> bytes{};
  for (int y = 0; y < 64; ++y)
    for (int x = 0; x < 256; x += 2)
      bytes[y * 128 + x / 2] = static_cast<uint8_t>(
          (pixels[y * 256 + x] << 4) | pixels[y * 256 + x + 1]);
  return bytes;
}

int main() {
  Frame frame{};
  frame.station = "A very long station name used for clipping tests";
  frame.artist = "An artist with a long enough name to scroll across screen";
  frame.title = "A long song title that reaches the viewport edge";
  frame.bitrate = "320";
  frame.codec = "MP3";
  frame.vuLeft = 70;
  frame.vuRight = 30;
  frame.playback = Playing;
  IncrementalRenderer renderer;
  Canvas canvas;
  renderer.render(canvas, frame);
  assert(canvas.fullClears == 1);
  assertSameAsFull(canvas, frame);

  canvas.resetTouches();
  renderer.render(canvas, frame);
  assert(canvas.fullClears == 1);
  for (uint8_t touched : canvas.touched) assert(touched == 0);

  const auto beforeScroll = pack(canvas.pixels);
  frame.stationScroll = 43;
  canvas.resetTouches();
  renderer.render(canvas, frame);
  assert(canvas.fullClears == 1);
  assertTouchedOnly(canvas, kStation);
  assertSameAsFull(canvas, frame);
  const auto afterScroll = pack(canvas.pixels);
  unsigned stationRows = 0;
  const uint32_t stationBytes = voxone::ssd1322::changedRows(
      afterScroll.data(), beforeScroll.data(), 256, 64,
      [&](uint16_t row, uint16_t first, uint16_t last,
          const uint8_t*, uint16_t) {
        assert(row >= kStation.y && row < kStation.y + kStation.h);
        assert(first >= kStation.x / 4);
        assert(last <= (kStation.x + kStation.w - 1) / 4);
        ++stationRows;
      });
  assert(stationRows > 0 && stationBytes > 0 && stationBytes < 2048);

  frame.artistScroll = 21;
  canvas.resetTouches();
  renderer.render(canvas, frame);
  assertTouchedOnly(canvas, kArtist);
  assertSameAsFull(canvas, frame);

  frame.title = "Different title";
  frame.titleScroll = 0;
  canvas.resetTouches();
  renderer.render(canvas, frame);
  assertTouchedOnly(canvas, kTitle);
  assertSameAsFull(canvas, frame);

  frame.vuLeft = 0;
  canvas.resetTouches();
  renderer.render(canvas, frame);
  assertTouchedOnly(canvas, kVuLeft);
  assertSameAsFull(canvas, frame);

  frame.vuRight = 0;
  frame.playback = Stopped;
  canvas.resetTouches();
  renderer.render(canvas, frame);
  assert(canvas.fullClears == 1);
  assertSameAsFull(canvas, frame);

  frame.station = "Changed station";
  frame.artist = "";
  frame.title = "";
  frame.stationScroll = frame.artistScroll = frame.titleScroll = 0;
  renderer.render(canvas, frame);
  assertSameAsFull(canvas, frame);

  frame.source = "BT";
  frame.genre = "JAZZ";
  frame.volume = 63;
  frame.volumeMode = Muted;
  frame.btRole = "RX";
  frame.wifi = 4;
  frame.bitrate = "1411";
  frame.codec = "FLAC";
  frame.playback = Paused;
  renderer.render(canvas, frame);
  assertSameAsFull(canvas, frame);
  frame.btRole = "";
  frame.wifi = 0;
  frame.volumeMode = LineOut;
  renderer.render(canvas, frame);
  assertSameAsFull(canvas, frame);

  // A BT sample-rate update repaints only the existing two-row badge.
  frame.bitrate = "44.1";
  frame.codec = "kHz";
  canvas.resetTouches();
  renderer.render(canvas, frame);
  assert(canvas.fullClears == 1);
  assertTouchedOnly(canvas, kBitrate);
  assertSameAsFull(canvas, frame);
  frame.bitrate = "----";
  frame.codec = "----";
  canvas.resetTouches();
  renderer.render(canvas, frame);
  assertTouchedOnly(canvas, kBitrate);
  assertSameAsFull(canvas, frame);

  renderer.invalidate();
  renderer.render(canvas, frame);
  assert(canvas.fullClears == 2);
  assertSameAsFull(canvas, frame);

  // Pager clears the framebuffer on a page switch. Returning to PLAYER with
  // unchanged data must reconstruct every region, then resume dirty updates.
  canvas.fillScreen(0);
  renderer.invalidate();
  renderer.render(canvas, frame);
  assert(canvas.fullClears == 4);
  assertSameAsFull(canvas, frame);
  canvas.resetTouches();
  renderer.render(canvas, frame);
  for (uint8_t touched : canvas.touched) assert(touched == 0);

  std::array<uint8_t, 256 * 64 / 2> previous{};
  auto current = previous;
  unsigned spans = 0;
  assert(voxone::ssd1322::changedRows(current.data(), previous.data(),
                                      256, 64,
                                      [&](uint16_t, uint16_t, uint16_t,
                                          const uint8_t*, uint16_t) {
                                        ++spans;
                                      }) == 0);
  assert(spans == 0);
  // Pixels 5 and 201 occupy SSD1322 columns 1 and 50 on row 12.
  current[12 * 128 + 2] = 0xA0;
  current[12 * 128 + 100] = 0x0F;
  uint32_t transferred = voxone::ssd1322::changedRows(
      current.data(), previous.data(), 256, 64,
      [&](uint16_t row, uint16_t first, uint16_t last,
          const uint8_t* pixels, uint16_t count) {
        assert(row == 12 && first == 1 && last == 50);
        assert(count == 100 && pixels == current.data() + 12 * 128 + 2);
        std::memcpy(previous.data() + row * 128 + first * 2, pixels, count);
        ++spans;
      });
  assert(spans == 1 && transferred == 100 && previous == current);
  assert(voxone::ssd1322::changedRows(current.data(), previous.data(),
                                      256, 64,
                                      [&](uint16_t, uint16_t, uint16_t,
                                          const uint8_t*, uint16_t) {
                                        ++spans;
                                      }) == 0);
}
