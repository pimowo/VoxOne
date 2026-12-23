#include "config/catalog.h"

#include <cstring>

namespace voxone::config {

namespace {

using C = Category;
using M = Maturity;

// Status reflects the code in GEN2 M2b: only the ST7796S driver exists. Planned items name the
// mechanism they will need; none of those mechanisms is built yet.
constexpr CatalogItem kItems[] = {
    // Displays
    {"st7796s_480x320", "ST7796S 480×320 TFT", C::Display, M::Supported, {"drv.st7796s"}, true, nullptr, true},
    {"ssd1322_256x64", "SSD1322 256×64 OLED", C::Display, M::Planned, {"drv.ssd1322"}, true, nullptr, false},
    {"ssd1306_128x64", "SSD1306 128×64 OLED", C::Display, M::Planned, {"drv.ssd1306"}, true, nullptr, false},
    {"ssd1306_128x32", "SSD1306 128×32 OLED", C::Display, M::Planned, {"drv.ssd1306"}, true, nullptr, false},
    {"ssd1309_128x64", "SSD1309 128×64 OLED", C::Display, M::Planned, {"drv.ssd1309"}, true, nullptr, false},
    {"sh1106_128x64", "SH1106 128×64 OLED", C::Display, M::Planned, {"drv.sh1106"}, true, nullptr, false},
    {"ch1116g_128x64", "CH1116G 128×64 OLED", C::Display, M::Planned, {"drv.ch1116g"}, true, nullptr, false},
    {"gc9a01a_240x240", "GC9A01A 240×240 TFT okrągły", C::Display, M::Planned, {"drv.gc9a01a"}, true, nullptr, false},
    {"st7920_128x64", "ST7920 128×64 LCD", C::Display, M::Planned, {"drv.st7920"}, true, nullptr, false},
    // Audio outputs
    {"pcm5102a", "PCM5102A (DAC I2S stereo)", C::AudioOutput, M::Planned, {"svc.audio_i2s"}, true, nullptr, true},
    {"max98357a_mono", "MAX98357A mono", C::AudioOutput, M::Planned, {"svc.audio_i2s"}, true, nullptr, false},
    {"max98357a_stereo", "MAX98357A stereo (2 moduły)", C::AudioOutput, M::Planned, {"svc.audio_i2s"}, true, nullptr, false},
    {"adau1701_dspmini", "DSPmini ADAU1701", C::AudioOutput, M::Planned, {"svc.audio_i2s", "drv.adau1701"}, true, nullptr, false},
    {"audio_none", "Brak wyjścia audio", C::AudioOutput, M::Supported, {}, false, nullptr, false},
    // Local inputs
    {"ec11", "Enkoder EC11", C::Input, M::Planned, {"drv.ec11"}, true, nullptr, true},
    {"buttons3", "3 przyciski", C::Input, M::Planned, {"drv.buttons3"}, true, nullptr, false},
    {"input_none", "Brak wejścia lokalnego", C::Input, M::Supported, {}, false, nullptr, false},
    // Yes/no hardware options (default: no). Enabling one is the user's declaration that the
    // hardware is present, so no board-fitted requirement.
    {"ir_receiver", "Odbiornik IR (bezpośredni)", C::Option, M::Planned, {"drv.ir_rx"}, false, nullptr, false},
    {"sd_card", "Karta SD", C::Option, M::Planned, {"drv.sd"}, false, nullptr, false},
    {"rtc_ds3231", "Zegar RTC DS3231", C::Option, M::Planned, {"drv.ds3231"}, false, nullptr, false},
    {"eth_w5500", "Ethernet W5500", C::Option, M::Planned, {"drv.w5500"}, false, nullptr, false},
    {"rgb_led", "Dioda RGB wbudowana w DevKit", C::Option, M::Planned, {"drv.rgb_led"}, false, nullptr, false},
    {"dac_xsmt", "XSMT (wyciszenie DAC)", C::Option, M::Planned, {"drv.dac_xsmt"}, false, nullptr, false},
    {"amp_enable", "AMP_ENABLE (załączanie wzmacniacza)", C::Option, M::Planned, {"drv.amp_enable"}, false, nullptr, false},
    {"hard_power_module", "Zewnętrzny moduł Hard Power", C::Option, M::Planned, {"drv.hard_power"}, false, nullptr, false},
    // Power modes
    {"soft_standby", "Soft standby", C::Power, M::Planned, {"svc.power"}, false, nullptr, true},
    {"hard_power", "Hard power (odcięcie zasilania)", C::Power, M::Planned, {"svc.power", "drv.hard_power"}, false, "hard_power_module", false},
    {"mute_only", "Tylko wyciszenie", C::Power, M::Planned, {"svc.power", "svc.audio_mute"}, false, nullptr, false},
};

constexpr Catalog kCatalog = {kItems, sizeof(kItems) / sizeof(kItems[0])};

}  // namespace

const Catalog& catalog() { return kCatalog; }

const CatalogItem* findItem(const Catalog& c, const char* id) {
  if (id == nullptr) return nullptr;
  for (size_t i = 0; i < c.count; ++i) {
    if (std::strcmp(c.items[i].id, id) == 0) return &c.items[i];
  }
  return nullptr;
}

const char* categoryId(Category c) {
  switch (c) {
    case Category::Display:
      return "display";
    case Category::AudioOutput:
      return "audio_out";
    case Category::Input:
      return "input";
    case Category::Option:
      return "option";
    case Category::Power:
      return "power";
  }
  return "unknown";
}

const char* categoryName(Category c) {
  switch (c) {
    case Category::Display:
      return "Wyświetlacz";
    case Category::AudioOutput:
      return "Wyjście audio";
    case Category::Input:
      return "Wejście lokalne";
    case Category::Option:
      return "Opcje sprzętowe";
    case Category::Power:
      return "Tryb zasilania";
  }
  return "?";
}

const char* maturityId(Maturity m) {
  switch (m) {
    case Maturity::Supported:
      return "supported";
    case Maturity::Experimental:
      return "experimental";
    case Maturity::Planned:
      return "planned";
  }
  return "unknown";
}

}  // namespace voxone::config
