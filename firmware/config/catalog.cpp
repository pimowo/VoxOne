#include "config/catalog.h"

#include <cstring>

namespace voxone::config {

namespace {

using C = Category;
using M = Maturity;

// Stable 1.0 scope (OWNER, VOX-GEN2-08): only items that ship in 1.0. Deferred after Stable and
// therefore absent here (docs/ROADMAP.md): DSPmini, MAX98357A stereo, GC9A01A, ST7920, W5500,
// IR, INA, RGB LED, XSMT/AMP_ENABLE, Hard Power. Status = state of the GEN2 code: Supported only
// with the mechanism built (app/mechanisms.cpp); Planned items name a mechanism that is not built.
constexpr CatalogItem kItems[] = {
    // Displays
    {"st7796s_480x320", "ST7796S 480×320 TFT", C::Display, M::Supported, {"drv.st7796s"}, true, nullptr, true},
    {"ssd1322_256x64", "SSD1322 256×64 OLED", C::Display, M::Planned, {"drv.ssd1322"}, true, nullptr, false},
    {"ssd1306_128x64", "SSD1306 128×64 OLED", C::Display, M::Planned, {"drv.ssd1306"}, true, nullptr, false},
    {"ssd1306_128x32", "SSD1306 128×32 OLED", C::Display, M::Planned, {"drv.ssd1306"}, true, nullptr, false},
    {"ssd1309_128x64", "SSD1309 128×64 OLED", C::Display, M::Planned, {"drv.ssd1309"}, true, nullptr, false},
    {"sh1106_128x64", "SH1106 128×64 OLED", C::Display, M::Planned, {"drv.sh1106"}, true, nullptr, false},
    {"ch1116g_128x64", "CH1116G 128×64 OLED", C::Display, M::Planned, {"drv.ch1116g"}, true, nullptr, false},
    // Audio outputs. PCM5102A: AudioService + ESP32-audioI2S on I2S0 (M3a/M3b-1, L0).
    {"pcm5102a", "PCM5102A (DAC I2S stereo)", C::AudioOutput, M::Supported, {"svc.audio_i2s"}, true, nullptr, true},
    {"max98357a_mono", "MAX98357A mono", C::AudioOutput, M::Planned, {"svc.audio_i2s_mono"}, true, nullptr, false},
    {"audio_none", "Brak wyjścia audio", C::AudioOutput, M::Supported, {}, false, nullptr, false},
    // Local inputs. EC11 / Buttons3: input/ (1 ms sampling, one recognizer for both, M5b).
    {"ec11", "Enkoder EC11", C::Input, M::Supported, {"drv.ec11"}, true, nullptr, true},
    {"buttons3", "3 przyciski", C::Input, M::Supported, {"drv.buttons3"}, true, nullptr, false},
    {"input_none", "Brak wejścia lokalnego", C::Input, M::Supported, {}, false, nullptr, false},
    // Yes/no hardware options (default: no). Enabling one is the user's declaration that the
    // hardware is present, so no board-fitted requirement.
    {"sd_card", "Karta SD", C::Option, M::Planned, {"drv.sd"}, false, nullptr, false},
    {"rtc_ds3231", "Zegar RTC DS3231", C::Option, M::Planned, {"drv.ds3231"}, false, nullptr, false},
    // Power modes
    // SOFT_STANDBY: core/power_state + the UI / panel handling in app/ (M5b).
    {"soft_standby", "Soft standby", C::Power, M::Supported, {"svc.power"}, false, nullptr, true},
    {"mute_only", "Tylko wyciszenie", C::Power, M::Planned, {"svc.audio_mute"}, false, nullptr, false},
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
