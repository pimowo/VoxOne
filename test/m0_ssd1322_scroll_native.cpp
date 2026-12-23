#include <array>
#include <cassert>
#include <cstdint>
#include <fstream>
#include <iterator>
#include <string>

#include "../src/core/ssd1322_scroll_runtime.h"

struct Canvas {
  std::array<uint8_t, 256 * 64> pixels{};
  bool outside = false;
  void fillScreen(uint16_t color) { pixels.fill(static_cast<uint8_t>(color)); }
  void fillRect(int16_t x, int16_t y, int16_t w, int16_t h, uint16_t color) {
    for (int row = y; row < y + h; ++row)
      for (int col = x; col < x + w; ++col) {
        if (col < 0 || col >= 256 || row < 0 || row >= 64) {
          outside = true;
        } else {
          pixels[static_cast<size_t>(row * 256 + col)] =
              static_cast<uint8_t>(color);
        }
      }
  }
};

int main() {
  using voxone::ssd1322_scroll::Runtime;
  using voxone::display_scroll::ScrollSettings;
  using voxone::display_scroll::ScrollSettingsSource;
  using voxone::display_scroll::ScrollSpeed;
  const ScrollSettings settings{true, ScrollSpeed::Normal, 1000};
  constexpr auto defaults = ScrollSettingsSource::UserSettings;
  const auto rendererDefaults = voxone::display_scroll::resolveScrollParameters(
      voxone::display_scroll::ScrollRendererProfile::Oled256x64,
      settings, ScrollSettingsSource::RendererDefaults);
  assert(rendererDefaults.enabled && rendererDefaults.pauseMs == 5000 &&
         rendererDefaults.intervalMs == 25 && rendererDefaults.stepPixels == 2);
  const auto userParameters = voxone::display_scroll::resolveScrollParameters(
      voxone::display_scroll::ScrollRendererProfile::Oled256x64,
      settings, defaults);
  assert(userParameters.pauseMs == 1000 && userParameters.intervalMs == 25 &&
         userParameters.stepPixels == 2);
  Runtime scroll;

  for (uint32_t now = 0; now <= 15000; now += 50) {
    scroll.update("Short station", "Short artist", "Short title", now,
                  settings, defaults);
    assert(scroll.offset(0) == 0 && scroll.offset(1) == 0 &&
           scroll.offset(2) == 0);
  }

  const char* station = "A deliberately long radio station name for scrolling";
  const char* artist = "A deliberately long artist name for scrolling";
  const char* title = "A deliberately long song title for scrolling";
  uint16_t maxima[3]{};
  uint32_t movingAt = 0;
  for (uint32_t now = 15050; now <= 80000; now += 50) {
    scroll.update(station, artist, title, now, settings, defaults);
    for (uint8_t row = 0; row < 3; ++row)
      if (scroll.offset(row) > maxima[row]) maxima[row] = scroll.offset(row);
    if (!movingAt && scroll.offset(0) > 0) movingAt = now;
  }
  assert(movingAt > 15050 && maxima[0] > 0 && maxima[1] > 0 &&
         maxima[2] > 0);

  // One long row: initial pause, complete marquee, pause at the origin,
  // then the next cycle. DisplayTask updates the model every 50 ms.
  Runtime oneRow;
  const std::string fifteenGlyphs(15, 'S');  // 180 px + 10 px gap
  for (uint32_t now = 0; now < 1000; now += 50) {
    oneRow.update(fifteenGlyphs.c_str(), "Artist", "Title", now, settings,
                  defaults);
    assert(oneRow.offset(0) == 0);
  }
  oneRow.update(fifteenGlyphs.c_str(), "Artist", "Title", 1000, settings,
                defaults);
  assert(oneRow.offset(0) == 2);
  for (uint32_t now = 1050; now <= 5650; now += 50)
    oneRow.update(fifteenGlyphs.c_str(), "Artist", "Title", now, settings,
                  defaults);
  assert(oneRow.offset(0) == 188);
  oneRow.update(fifteenGlyphs.c_str(), "Artist", "Title", 5700, settings,
                defaults);
  assert(oneRow.offset(0) == 0);
  for (uint32_t now = 5750; now < 6750; now += 50) {
    oneRow.update(fifteenGlyphs.c_str(), "Artist", "Title", now, settings,
                  defaults);
    assert(oneRow.offset(0) == 0);
  }
  oneRow.update(fifteenGlyphs.c_str(), "Artist", "Title", 6750, settings,
                defaults);
  assert(oneRow.offset(0) == 2);

  // Every metadata field must reset independently, including a replacement
  // that keeps the same rendered width.
  for (uint8_t changedRow = 0; changedRow < 3; ++changedRow) {
    Runtime isolated;
    std::string values[3] = {"Station", "Artist", "Title"};
    values[changedRow] = std::string(30, 'A');
    uint32_t now = 0;
    for (; now <= 2000 && isolated.offset(changedRow) == 0; now += 50)
      isolated.update(values[0].c_str(), values[1].c_str(),
                      values[2].c_str(), now, settings, defaults);
    assert(isolated.offset(changedRow) > 0);
    values[changedRow][0] = 'B';
    isolated.update(values[0].c_str(), values[1].c_str(),
                    values[2].c_str(), now, settings, defaults);
    assert(isolated.offset(changedRow) == 0);
  }

  // Same-width replacement must start at the left edge immediately.
  scroll.leave();
  scroll.update(station, "Short artist", "Short title", 90000,
                settings, defaults);
  for (uint32_t now = 90050; now <= 91200; now += 50)
    scroll.update(station, "Short artist", "Short title", now,
                  settings, defaults);
  assert(scroll.offset(0) > 0);
  scroll.update("B deliberately long radio station name for scrolling",
                "Short artist", "Short title", 91250, settings, defaults);
  assert(scroll.offset(0) == 0);
  scroll.update("Short", "Short artist", "Short title", 91300,
                settings, defaults);
  assert(scroll.offset(0) == 0);

  scroll.update(station, artist, title, 91400,
                ScrollSettings{false, ScrollSpeed::Normal, 1000}, defaults);
  for (uint32_t now = 91450; now < 100000; now += 50)
    scroll.update(station, artist, title, now,
                  ScrollSettings{false, ScrollSpeed::Normal, 1000}, defaults);
  assert(scroll.offset(0) == 0 && scroll.offset(1) == 0 &&
         scroll.offset(2) == 0);

  voxone_oled_lab_m0::Frame frame{};
  frame.station = station;
  frame.artist = artist;
  frame.title = title;
  frame.vuLeft = 78;
  frame.vuRight = 45;
  frame.bitrate = "320";
  frame.codec = "MP3";
  Canvas atOrigin, moved, noText;
  voxone_oled_lab_m0::render(atOrigin, frame);
  frame.stationScroll = 25;
  frame.artistScroll = 25;
  frame.titleScroll = 25;
  voxone_oled_lab_m0::render(moved, frame);
  frame.station = frame.artist = frame.title = "";
  frame.stationScroll = frame.artistScroll = frame.titleScroll = 0;
  voxone_oled_lab_m0::render(noText, frame);
  assert(!atOrigin.outside && !moved.outside && !noText.outside);
  bool changedInside[3]{};
  for (int y = 0; y < 64; ++y)
    for (int x = 0; x < 256; ++x) {
      const bool inStation = x >= voxone_oled_lab_m0::kStation.x &&
          x < voxone_oled_lab_m0::kStation.x + voxone_oled_lab_m0::kStation.w &&
          y >= voxone_oled_lab_m0::kStation.y &&
          y < voxone_oled_lab_m0::kStation.y + voxone_oled_lab_m0::kStation.h;
      const bool inArtist = x >= voxone_oled_lab_m0::kArtist.x &&
          x < voxone_oled_lab_m0::kArtist.x + voxone_oled_lab_m0::kArtist.w &&
          y >= voxone_oled_lab_m0::kArtist.y &&
          y < voxone_oled_lab_m0::kArtist.y + voxone_oled_lab_m0::kArtist.h;
      const bool inTitle = x >= voxone_oled_lab_m0::kTitle.x &&
          x < voxone_oled_lab_m0::kTitle.x + voxone_oled_lab_m0::kTitle.w &&
          y >= voxone_oled_lab_m0::kTitle.y &&
          y < voxone_oled_lab_m0::kTitle.y + voxone_oled_lab_m0::kTitle.h;
      const size_t pixel = static_cast<size_t>(y * 256 + x);
      if (inStation || inArtist || inTitle) {
        changedInside[inStation ? 0 : inArtist ? 1 : 2] |=
            atOrigin.pixels[pixel] != moved.pixels[pixel];
      } else {
        assert(atOrigin.pixels[pixel] == moved.pixels[pixel]);
        assert(moved.pixels[pixel] == noText.pixels[pixel]);
      }
    }
  assert(changedInside[0] && changedInside[1] && changedInside[2]);

  // Reuse the same framebuffer after long text disappears: no old glyph may
  // survive in the text fields or elsewhere on the completed next frame.
  voxone_oled_lab_m0::render(moved, frame);
  assert(!moved.outside && moved.pixels == noText.pixels);

  // Bindings must be in the active DisplayTask widget, not only in a model.
  std::ifstream input("src/core/display.cpp");
  const std::string display{std::istreambuf_iterator<char>(input),
                            std::istreambuf_iterator<char>()};
  const size_t begin = display.find("class Ssd1322StatusWidget : public Widget");
  const size_t end = display.find("\n};", begin);
  assert(begin != std::string::npos && end != std::string::npos);
  const std::string widget = display.substr(begin, end - begin);
  assert(widget.find("scroll_.update(frame.station, frame.artist, frame.title") !=
         std::string::npos);
  assert(widget.find("frame.stationScroll = scroll_.offset(0)") !=
         std::string::npos);
  assert(widget.find("scrollOffset(") == std::string::npos);
  assert(display.find("VOXONE_DISPLAY_PROFILE == VOXONE_DISPLAY_PROFILE_OLED_256X64 &&\n"
                      "        ssd1322Active()) && !smallOledBridgePlayer") !=
         std::string::npos);
  assert(display.find("VOXONE_DISPLAY_PROFILE != VOXONE_DISPLAY_PROFILE_OLED_256X64 ||\n"
                      "      !ssd1322Active()") != std::string::npos);
}
