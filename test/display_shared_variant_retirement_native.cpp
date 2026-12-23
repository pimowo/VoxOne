#include "../src/core/config_format.h"

#include <cassert>
#include <fstream>
#include <iterator>
#include <string>

namespace {
std::string readFile(const char* path) {
  std::ifstream input(path, std::ios::binary);
  assert(input.good());
  return {std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>()};
}
}  // namespace

int main() {
  static_assert(voxone::config_format::kConfigV7SerializedSize == 255,
                "Config v7 layout changed");

  const auto options = readFile("src/core/options.h");
  const auto selectors = readFile("src/displays/dspcore.h");
  const auto coreDisplay = readFile("src/core/display.cpp");
  const auto ssdHeader = readFile("src/displays/displaySSD1306.h");
  const auto ssdSource = readFile("src/displays/displaySSD1306.cpp");
  const auto oledRuntime = readFile("src/displays/displayOLED128x64Runtime.h");
  const auto common = readFile("src/displays/tools/commongfx.h");
  for (const auto& source : {options, selectors, coreDisplay, ssdHeader,
                             ssdSource, oledRuntime, common}) {
    for (const char* token : {"DSP_SSD1306x32", "DSP_SH1107",
                              "displaySSD1306x32conf", "Adafruit_SH1107"}) {
      assert(source.find(token) == std::string::npos);
    }
  }
  assert(!std::ifstream("src/displays/conf/displaySSD1306x32conf.h").good());

  for (const char* token : {"DSP_DUMMY", "DSP_ST7796", "DSP_SSD1306",
                            "DSP_SSD1322", "DSP_GC9A01A", "DSP_ST7920"}) {
    assert(options.find(token) != std::string::npos);
    assert(selectors.find(token) != std::string::npos);
  }
  assert(ssdHeader.find("Adafruit_SSD1306.h") != std::string::npos);
  // SSD1309 and SH1106 stay on the shared OLED runtime and its libraries.
  assert(oledRuntime.find("Adafruit_SSD1305.h") != std::string::npos);
  assert(oledRuntime.find("Adafruit_SSD1305 ssd1309_") != std::string::npos);
  assert(oledRuntime.find("Adafruit_SH110X.h") != std::string::npos);
  assert(oledRuntime.find("Adafruit_SH1106G sh1106_") != std::string::npos);
  for (const char* path : {"src/displays/conf/displaySSD1306conf.h",
                           "src/displays/displayOLED128x64Runtime.cpp",
                           "src/displays/displayST7796.h",
                           "src/displays/displaySSD1322.h",
                           "src/displays/displayGC9A01A.h",
                           "src/displays/displayST7920.h"}) {
    assert(std::ifstream(path).good());
  }
}
