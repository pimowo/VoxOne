#include <algorithm>
#include <array>
#include <cassert>
#include <cctype>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <string>
#include <vector>

#ifndef PROGMEM
#define PROGMEM
#endif

#include "../src/core/carousel_list_window.h"
#include "../src/displays/ssd1322_hifi_renderer.h"
#include "../src/displays/ssd1322_layout.h"

namespace {

// Adafruit GFX's public-domain 5x7 glyphs, restricted to ASCII 0x20..0x5f.
// Preview strings are upper-case; lower-case input is folded before lookup.
constexpr uint8_t kFont[] = {
  0x00,0x00,0x00,0x00,0x00, 0x00,0x00,0x5f,0x00,0x00,
  0x00,0x07,0x00,0x07,0x00, 0x14,0x7f,0x14,0x7f,0x14,
  0x24,0x2a,0x7f,0x2a,0x12, 0x23,0x13,0x08,0x64,0x62,
  0x36,0x49,0x56,0x20,0x50, 0x00,0x00,0x07,0x00,0x00,
  0x00,0x1c,0x22,0x41,0x00, 0x00,0x41,0x22,0x1c,0x00,
  0x14,0x08,0x3e,0x08,0x14, 0x08,0x08,0x3e,0x08,0x08,
  0x00,0xa0,0x60,0x00,0x00, 0x08,0x08,0x08,0x08,0x08,
  0x00,0x60,0x60,0x00,0x00, 0x20,0x10,0x08,0x04,0x02,
  0x3e,0x51,0x49,0x45,0x3e, 0x44,0x42,0x7f,0x40,0x40,
  0x42,0x61,0x51,0x49,0x46, 0x21,0x41,0x45,0x4b,0x31,
  0x18,0x14,0x12,0x7f,0x10, 0x27,0x45,0x45,0x45,0x39,
  0x3c,0x4a,0x49,0x49,0x30, 0x01,0x71,0x09,0x05,0x03,
  0x36,0x49,0x49,0x49,0x36, 0x06,0x49,0x49,0x29,0x1e,
  0x00,0x6c,0x6c,0x00,0x00, 0x00,0xac,0x6c,0x00,0x00,
  0x08,0x14,0x22,0x41,0x00, 0x14,0x14,0x14,0x14,0x14,
  0x00,0x41,0x22,0x14,0x08, 0x02,0x01,0x51,0x09,0x06,
  0x3e,0x41,0x5d,0x55,0x5e, 0x7c,0x12,0x11,0x12,0x7c,
  0x7f,0x49,0x49,0x49,0x36, 0x3e,0x41,0x41,0x41,0x22,
  0x7f,0x41,0x41,0x22,0x1c, 0x7f,0x49,0x49,0x49,0x41,
  0x7f,0x09,0x09,0x09,0x01, 0x3e,0x41,0x49,0x49,0x7a,
  0x7f,0x08,0x08,0x08,0x7f, 0x00,0x41,0x7f,0x41,0x00,
  0x20,0x40,0x41,0x3f,0x01, 0x7f,0x08,0x14,0x22,0x41,
  0x7f,0x40,0x40,0x40,0x60, 0x7f,0x02,0x0c,0x02,0x7f,
  0x7f,0x04,0x08,0x10,0x7f, 0x3e,0x41,0x41,0x41,0x3e,
  0x7f,0x09,0x09,0x09,0x06, 0x3e,0x41,0x51,0x21,0x5e,
  0x7f,0x09,0x19,0x29,0x46, 0x46,0x49,0x49,0x49,0x31,
  0x03,0x01,0x7f,0x01,0x03, 0x3f,0x40,0x40,0x40,0x3f,
  0x1f,0x20,0x40,0x20,0x1f, 0x3f,0x40,0x3c,0x40,0x3f,
  0x63,0x14,0x08,0x14,0x63, 0x07,0x08,0x70,0x08,0x07,
  0x61,0x51,0x49,0x45,0x43, 0x00,0x7f,0x41,0x41,0x00,
  0x02,0x04,0x08,0x10,0x20, 0x00,0x41,0x41,0x7f,0x00,
  0x04,0x02,0x01,0x02,0x04, 0x40,0x40,0x40,0x40,0x40,
};

class FrameBuffer {
 public:
  static constexpr uint16_t width = 256;
  static constexpr uint16_t height = 64;
  static constexpr size_t bytes = width * height / 2;

  void clear() {
    pixels.fill(0);
    printed.clear();
  }

  void drawPixel(int16_t x, int16_t y, uint16_t color) {
    assert(x >= 0 && x < width && y >= 0 && y < height);
    const size_t offset = static_cast<size_t>(y) * width / 2 + x / 2;
    const uint8_t value = static_cast<uint8_t>(color & 0x0f);
    if ((x & 1) == 0)
      pixels[offset] = static_cast<uint8_t>((pixels[offset] & 0x0f) |
                                            (value << 4));
    else
      pixels[offset] = static_cast<uint8_t>((pixels[offset] & 0xf0) | value);
  }

  uint8_t pixel(uint16_t x, uint16_t y) const {
    const uint8_t packed = pixels[static_cast<size_t>(y) * width / 2 + x / 2];
    return (x & 1) ? packed & 0x0f : packed >> 4;
  }

  void fillRect(int16_t x, int16_t y, int16_t w, int16_t h,
                uint16_t color) {
    assert(w >= 0 && h >= 0 && x >= 0 && y >= 0 && x + w <= width &&
           y + h <= height);
    for (int16_t yy = y; yy < y + h; ++yy)
      for (int16_t xx = x; xx < x + w; ++xx) drawPixel(xx, yy, color);
  }

  void drawRect(int16_t x, int16_t y, int16_t w, int16_t h,
                uint16_t color) {
    assert(w > 0 && h > 0);
    fillRect(x, y, w, 1, color);
    fillRect(x, y + h - 1, w, 1, color);
    fillRect(x, y, 1, h, color);
    fillRect(x + w - 1, y, 1, h, color);
  }

  void drawLine(int16_t x0, int16_t y0, int16_t x1, int16_t y1,
                uint16_t color) {
    const int16_t dx = std::abs(x1 - x0), sx = x0 < x1 ? 1 : -1;
    const int16_t dy = -std::abs(y1 - y0), sy = y0 < y1 ? 1 : -1;
    int16_t error = dx + dy;
    while (true) {
      drawPixel(x0, y0, color);
      if (x0 == x1 && y0 == y1) break;
      const int16_t twice = 2 * error;
      if (twice >= dy) { error += dy; x0 += sx; }
      if (twice <= dx) { error += dx; y0 += sy; }
    }
  }

  void fillTriangle(int16_t x0, int16_t y0, int16_t x1, int16_t y1,
                    int16_t x2, int16_t y2, uint16_t color) {
    const int16_t minX = std::min(x0, std::min(x1, x2));
    const int16_t maxX = std::max(x0, std::max(x1, x2));
    const int16_t minY = std::min(y0, std::min(y1, y2));
    const int16_t maxY = std::max(y0, std::max(y1, y2));
    auto edge = [](int16_t ax, int16_t ay, int16_t bx, int16_t by,
                   int16_t px, int16_t py) {
      return (px - ax) * (by - ay) - (py - ay) * (bx - ax);
    };
    for (int16_t y = minY; y <= maxY; ++y) {
      for (int16_t x = minX; x <= maxX; ++x) {
        const int e0 = edge(x0, y0, x1, y1, x, y);
        const int e1 = edge(x1, y1, x2, y2, x, y);
        const int e2 = edge(x2, y2, x0, y0, x, y);
        if ((e0 >= 0 && e1 >= 0 && e2 >= 0) ||
            (e0 <= 0 && e1 <= 0 && e2 <= 0)) drawPixel(x, y, color);
      }
    }
  }

  void setFont() {}
  void setTextSize(uint8_t value) { scale = value; }
  void setTextColor(uint16_t foreground, uint16_t background) {
    fg = foreground;
    bg = background;
  }
  void setCursor(int16_t x, int16_t y) { cursorX = x; cursorY = y; }

  void print(const char* value) {
    const std::string source = value ? value : "";
    printed.push_back(source);
    drawText(cursorX, cursorY, source.c_str(), scale, fg, bg, width);
    cursorX += static_cast<int16_t>(source.size() * 6U * scale);
  }

  void drawText(int16_t x, int16_t y, const char* value, uint8_t textScale,
                uint16_t foreground, uint16_t background,
                uint16_t clipRight) {
    for (const unsigned char* p = reinterpret_cast<const unsigned char*>(value);
         p && *p; ++p) {
      unsigned char character = static_cast<unsigned char>(std::toupper(*p));
      if (character < 0x20 || character > 0x5f) character = '?';
      for (uint8_t column = 0; column < 6; ++column) {
        const uint8_t bits = column < 5
            ? kFont[(character - 0x20) * 5U + column] : 0;
        for (uint8_t row = 0; row < 8; ++row) {
          const uint16_t color = (bits & (1U << row)) ? foreground : background;
          const int16_t px = x + column * textScale;
          const int16_t py = y + row * textScale;
          if (px >= 0 && py >= 0 && px + textScale <= clipRight &&
              py + textScale <= height)
            fillRect(px, py, textScale, textScale, color);
        }
      }
      x += 6 * textScale;
      if (x >= clipRight) break;
    }
  }

  bool containsPrint(const char* value) const {
    return std::find(printed.begin(), printed.end(), value) != printed.end();
  }

  unsigned countColor(uint16_t left, uint16_t top, uint16_t w, uint16_t h,
                      uint8_t color) const {
    unsigned count = 0;
    for (uint16_t y = top; y < top + h; ++y)
      for (uint16_t x = left; x < left + w; ++x)
        if (pixel(x, y) == color) ++count;
    return count;
  }

  void writePgm(const std::string& path) const {
    std::ofstream output(path, std::ios::binary);
    assert(output.good());
    output << "P5\n256 64\n255\n";
    for (uint16_t y = 0; y < height; ++y)
      for (uint16_t x = 0; x < width; ++x) {
        const uint8_t value = static_cast<uint8_t>(pixel(x, y) * 17U);
        output.write(reinterpret_cast<const char*>(&value), 1);
      }
  }

  std::array<uint8_t, bytes> pixels{};
  std::vector<std::string> printed;
  int16_t cursorX = 0;
  int16_t cursorY = 0;
  uint8_t scale = 1;
  uint16_t fg = 15;
  uint16_t bg = 0;
};

PlayerDisplayView baseView(DisplaySourceKind source,
                           DisplayPlaybackState playback) {
  PlayerDisplayView view{};
  view.source = source;
  view.playback = playback;
  view.userVolume = 72;
  view.btConnected = source == DisplaySourceKind::Bluetooth;
  view.wifiLevel = 3;
  return view;
}

SourceVuView vu(SourceVuValueState state, uint8_t left, uint8_t right,
                 bool playing) {
  SourceVuView view{};
  view.state = state;
  view.left = left;
  view.right = right;
  view.playing = playing;
  return view;
}

void renderPlayer(FrameBuffer& frame, const PlayerDisplayView& view,
                  const char* station, const char* artist, const char* title,
                  const char* eq = "ROCK") {
  frame.clear();
  voxone::ssd1322_hifi::render(frame, view, eq);
  frame.drawText(1, 12, station, 2, 15, 0, 206);
  frame.drawText(1, 29, artist, 1, 7, 0, 206);
  frame.drawText(1, 38, title, 1, 3, 0, 206);
}

void renderCarousel(FrameBuffer& frame) {
  frame.clear();
  frame.drawText(94, 0, "STACJE", 1, 15, 0, 256);
  constexpr const char* stations[] = {
      "RADIO NOWY SWIAT", "TOK FM", "VOX FM", "ROCK RADIO",
      "RADIO 357", "POLSKIE RADIO 3", "JAZZ RADIO", "RADIO PARADISE"};
  constexpr uint16_t selected = 4;
  const auto window = voxone::carousel::listWindow(8, selected, 6);
  assert(window.count == 6);
  for (uint16_t row = 0; row < window.count; ++row) {
    const uint16_t index = window.first + row;
    const uint16_t y = 8 + row * 8;
    if (index + 1 == selected) frame.fillRect(0, y + 1, 2, 6, 15);
    frame.drawText(index + 1 == selected ? 4 : 2, y, stations[index], 1,
                   index + 1 == selected ? 15 : 7, 0, 232);
    if (index == 1) frame.drawText(232, y, "GRA", 1, 7, 0, 256);
  }
  frame.drawText(116, 56, "4/8", 1, 7, 0, 256);
}

void writePreviewSet(const char* directory) {
  FrameBuffer frame;
  auto save = [&](const char* name) {
    frame.writePgm(std::string(directory) + "/" + name + ".pgm");
  };

  auto radio = baseView(DisplaySourceKind::Radio,
                        DisplayPlaybackState::Playing);
  radio.audioInfo.bitrateState = DisplayAudioInfo::ValueState::Known;
  radio.audioInfo.codecState = DisplayAudioInfo::ValueState::Known;
  radio.audioInfo.bitrateKbps = 320;
  radio.audioInfo.codec = "MP3";
  radio.vu = vu(SourceVuValueState::Known, 78, 61, true);
  renderPlayer(frame, radio, "RADIO NOWY SWIAT", "MAANAM",
               "KRAKOWSKI SPLEEN");
  save("radio");

  auto bt = baseView(DisplaySourceKind::Bluetooth,
                     DisplayPlaybackState::Playing);
  bt.vu = vu(SourceVuValueState::Known, 52, 86, true);
  renderPlayer(frame, bt, "PIXEL 9 PRO", "DIRE STRAITS",
               "MONEY FOR NOTHING", "FLAT");
  save("bt");

  auto dlna = baseView(DisplaySourceKind::Dlna,
                       DisplayPlaybackState::Playing);
  dlna.audioInfo.bitrateState = DisplayAudioInfo::ValueState::Known;
  dlna.audioInfo.codecState = DisplayAudioInfo::ValueState::Known;
  dlna.audioInfo.bitrateKbps = 918;
  dlna.audioInfo.codec = "FLAC";
  dlna.vu = vu(SourceVuValueState::Known, 68, 70, true);
  renderPlayer(frame, dlna, "DLNA", "PINK FLOYD", "TIME", "USER");
  save("dlna");

  auto aux = baseView(DisplaySourceKind::Aux,
                      DisplayPlaybackState::Playing);
  aux.vu = vu(SourceVuValueState::Unavailable, 0, 0, false);
  renderPlayer(frame, aux, "AUX", "", "", "FLAT");
  save("aux");

  auto stop = radio;
  stop.playback = DisplayPlaybackState::Stopped;
  stop.audioInfo.bitrateState = DisplayAudioInfo::ValueState::Stale;
  stop.audioInfo.codecState = DisplayAudioInfo::ValueState::Stale;
  stop.vu = vu(SourceVuValueState::Stale, 78, 61, false);
  renderPlayer(frame, stop, "WEB RADIO", "", "", "ROCK");
  save("stop");

  renderCarousel(frame);
  save("carousel");
}

}  // namespace

int main(int argc, char** argv) {
  static_assert(FrameBuffer::bytes == 8192,
                "SSD1322 framebuffer must be exactly 8192 bytes");
  using namespace voxone::ssd1322_hifi;
  assert(voxone::ssd1322_layout::meta.widget.top == 12);
  assert(voxone::ssd1322_layout::meta.width == kTextWidth);
  assert(voxone::ssd1322_layout::title1.widget.top + 8 <=
         voxone::ssd1322_layout::title2.widget.top);
  assert(voxone::ssd1322_layout::title2.widget.top + 8 <= kBitrateTop);

  FrameBuffer frame;
  auto radio = baseView(DisplaySourceKind::Radio,
                        DisplayPlaybackState::Playing);
  radio.audioInfo.bitrateState = DisplayAudioInfo::ValueState::Known;
  radio.audioInfo.codecState = DisplayAudioInfo::ValueState::Known;
  radio.audioInfo.bitrateKbps = 320;
  radio.audioInfo.codec = "MP3";
  radio.vu = vu(SourceVuValueState::Known, 100, 50, true);
  renderPlayer(frame, radio, "A VERY LONG RADIO STATION NAME",
               "A VERY LONG ARTIST NAME", "A VERY LONG TRACK TITLE");
  assert(frame.containsPrint("WEB") && frame.containsPrint("ROCK"));
  assert(frame.containsPrint("72%") && frame.containsPrint("WIFI"));
  assert(frame.containsPrint("320") && frame.containsPrint("MP3"));
  const unsigned activeVu = frame.countColor(kVuLeft, kVuTop, kVuWidth,
                                             kVuHeight, 15);

  radio.audioInfo.bitrateState = DisplayAudioInfo::ValueState::Stale;
  radio.audioInfo.codecState = DisplayAudioInfo::ValueState::Stale;
  radio.vu = vu(SourceVuValueState::Stale, 100, 100, false);
  renderPlayer(frame, radio, "WEB RADIO", "", "");
  assert(!frame.containsPrint("320") && !frame.containsPrint("MP3"));
  const unsigned neutralVu = frame.countColor(kVuLeft, kVuTop, kVuWidth,
                                              kVuHeight, 15);
  assert(activeVu > neutralVu);

  auto bt = baseView(DisplaySourceKind::Bluetooth,
                     DisplayPlaybackState::Paused);
  bt.muted = true;
  renderPlayer(frame, bt, "BLUETOOTH", "ARTIST", "TITLE", "FLAT");
  assert(frame.containsPrint("BT") && frame.containsPrint("MUTE"));
  assert(!frame.containsPrint("320"));
  bt.muted = false;
  bt.lineOutEnabled = true;
  bt.playback = DisplayPlaybackState::Stopped;
  renderPlayer(frame, bt, "BLUETOOTH", "", "", "USER");
  assert(frame.containsPrint("LINE"));

  auto dlna = baseView(DisplaySourceKind::Dlna,
                       DisplayPlaybackState::Playing);
  dlna.audioInfo.bitrateState = DisplayAudioInfo::ValueState::Known;
  dlna.audioInfo.codecState = DisplayAudioInfo::ValueState::Known;
  dlna.audioInfo.bitrateKbps = 1411;
  dlna.audioInfo.codec = "FLAC";
  renderPlayer(frame, dlna, "DLNA", "ARTIST", "TITLE");
  assert(frame.containsPrint("DLNA") && frame.containsPrint("1411") &&
         frame.containsPrint("FLAC"));
  dlna.audioInfo.bitrateState = DisplayAudioInfo::ValueState::Unavailable;
  renderPlayer(frame, dlna, "DLNA", "ARTIST", "TITLE");
  assert(!frame.containsPrint("1411") && frame.containsPrint("FLAC"));

  auto aux = baseView(DisplaySourceKind::Aux,
                      DisplayPlaybackState::Playing);
  renderPlayer(frame, aux, "AUX", "", "");
  assert(frame.containsPrint("AUX") && !frame.containsPrint("1411"));
  for (const std::string& value : frame.printed) {
    assert(value.find("192.168.") == std::string::npos);
    assert(value.find(":") == std::string::npos);
  }

  renderCarousel(frame);
  assert(frame.pixel(0, 33) == 15);  // selected-row marker

  if (argc == 2) writePreviewSet(argv[1]);
  return 0;
}
