#include <cassert>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <string>
#include "../src/core/system_screen_model.h"

namespace {
std::string readFile(const char* path) {
  std::ifstream input(path, std::ios::binary);
  assert(input.good());
  return {std::istreambuf_iterator<char>(input),
          std::istreambuf_iterator<char>()};
}
}

int main() {
  const std::string display = readFile("src/core/display.cpp");
  const std::string carousel =
      readFile("src/core/unified_carousel_renderer.cpp");
  const std::string displayHeader = readFile("src/core/display.h");
  const std::string oled = readFile(
      "src/displays/displayOLED128x64Runtime.cpp");
  const std::string multi = readFile("src/displays/displayMultiRuntime.cpp");
  const std::string common = readFile("src/displays/tools/commongfx.h");
  const std::string font = readFile("assets/yoradio_glcdfont.c");

  assert(carousel.find("voxone::utf8::ellipsize(") != std::string::npos);
  assert(carousel.find("dsp.setClipping({0, position.top") !=
         std::string::npos);
  assert(carousel.find("const uint16_t itemForeground") != std::string::npos);
  assert(carousel.find("const uint16_t itemBackground") != std::string::npos);
  assert(carousel.find("renderSourceScreen(theme, model") != std::string::npos);
  assert(carousel.find("dsp.fillRect(0, position.top") != std::string::npos);
  assert(std::string(voxone::system_screen::kSourceTitle) == "Źródło");
  assert(std::string(voxone::system_screen::kGoodbye) == "Do widzenia!");
  assert(std::string(voxone::system_screen::bootSsid(nullptr)).empty());
  assert(std::string(voxone::system_screen::bootSsid("Dom")).compare("Dom") == 0);
  assert(std::string(voxone::system_screen::currentIp(false, "192.0.2.1", 64)).empty());
  assert(std::string(voxone::system_screen::currentIp(true, "192.0.2.1", 32)).empty());
  assert(std::string(voxone::system_screen::currentIp(true, "192.0.2.1", 64)) == "192.0.2.1");
  assert(std::string(voxone::system_screen::volumeScreenIp(true, "192.0.2.1")) ==
         "192.0.2.1");
  assert(std::string(voxone::system_screen::volumeScreenIp(false, "192.0.2.1")).empty());
  char volume[8]{};
  voxone::system_screen::volumeScreenPercent(volume, sizeof(volume), 47);
  assert(std::string(volume) == "47%");
  voxone::system_screen::volumeScreenPercent(volume, sizeof(volume), 100);
  assert(std::string(volume) == "100%");
  voxone::system_screen::volumePercent(volume, sizeof(volume), 47, false);
  assert(std::string(volume) == "47%");
  voxone::system_screen::volumePercent(volume, sizeof(volume), 47, true);
  assert(std::string(volume) == "MUTE");
  voxone::system_screen::volumePercent(volume, sizeof(volume), 47, false, true);
  assert(std::string(volume) == "LINE");

  assert(displayHeader.find("_yamahaDrawn") != std::string::npos);
  assert(display.find("voxone::spectrum_preview::render(") !=
         std::string::npos);
  assert(display.find("bootHandoff || !_yamahaDrawn") !=
         std::string::npos);

  assert(oled.find("if (!ready_ || (!dirty_ && !force)) return;") !=
         std::string::npos);
  assert(oled.find("dirty_ = false;") != std::string::npos);
  assert(oled.find("dirty_ = true;") != std::string::npos);
  assert(multi.find("oled_->display(force)") != std::string::npos);
  assert(common.find("flushSelected(force)") != std::string::npos);
  assert(common.find("display(force)") != std::string::npos);

  // The boot logo may be retired only after a forced first-frame commit.
  const std::size_t handoff = display.find(
      "display handoff\\tPLAYER committed");
  const std::size_t forcedFlush = display.rfind("dsp.loop(true);", handoff);
  const std::size_t ready = display.rfind("_bootStep = 2;", handoff);
  assert(handoff != std::string::npos && forcedFlush != std::string::npos);
  assert(ready != std::string::npos && forcedFlush < ready && ready < handoff);
  assert(display.find("void Display::_removeBootPage()") !=
         std::string::npos);
  assert(display.find("if (!_pager || !_pager->removePage(_boot)) delete _boot;") !=
         std::string::npos);
  assert(display.find("void Display::_apScreen() {\n  _removeBootPage();") !=
         std::string::npos);
  assert(display.find("Brak elementów") != std::string::npos);

  // The audited project font already owns all 18 Polish lower/upper slots.
  for (unsigned slot = 0x80; slot <= 0x91; ++slot) {
    char marker[16];
    std::snprintf(marker, sizeof(marker), "// 0x%02X", slot);
    assert(font.find(marker) != std::string::npos);
  }
  return 0;
}
