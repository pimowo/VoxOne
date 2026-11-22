#ifndef VOXONE_DISPLAY_PROFILE_H
#define VOXONE_DISPLAY_PROFILE_H

#include <stdint.h>

#include "../hardware/hardware_descriptor.h"

// Numeric values are intentionally available to the preprocessor. Renderer
// code uses the layout profile, while dspcore and controller drivers keep
// using their technical backend compile gates.
#define VOXONE_DISPLAY_PROFILE_NONE 0
#define VOXONE_DISPLAY_PROFILE_OLED_128X64 1
#define VOXONE_DISPLAY_PROFILE_ST7789_284X76 2
#define VOXONE_DISPLAY_PROFILE_ST7796_480X320 3
#define VOXONE_DISPLAY_PROFILE_OLED_128X32 4
#define VOXONE_DISPLAY_PROFILE_OLED_256X64 5
#define VOXONE_DISPLAY_PROFILE_GC9A01_240X240 6
#define VOXONE_DISPLAY_PROFILE_ST7920_128X64 7

#define VOXONE_DISPLAY_PROFILE_IS_SMALL_OLED \
  (VOXONE_DISPLAY_PROFILE == VOXONE_DISPLAY_PROFILE_OLED_128X64 || \
   VOXONE_DISPLAY_PROFILE == VOXONE_DISPLAY_PROFILE_OLED_128X32)

// Neutral runtime facades are selected by controller/layout technology. The
// set of controllers they may activate comes from HardwareDescriptor.
#define VOXONE_MULTI_DISPLAY_RUNTIME \
  (VOXONE_DISPLAY_PROFILE_IS_SMALL_OLED || \
   VOXONE_DISPLAY_PROFILE == VOXONE_DISPLAY_PROFILE_ST7796_480X320)
#define VOXONE_MULTI_DISPLAY_HAS_ST7796 \
  (VOXONE_DISPLAY_PROFILE == VOXONE_DISPLAY_PROFILE_ST7796_480X320)
#define VOXONE_MULTI_DISPLAY_HAS_SSD1322 VOXONE_MULTI_DISPLAY_HAS_ST7796
#define VOXONE_DISPLAY_COMPILES_SMALL_OLED VOXONE_MULTI_DISPLAY_RUNTIME
#define VOXONE_DISPLAY_COMPILES_ST7796 VOXONE_MULTI_DISPLAY_HAS_ST7796
#define VOXONE_DISPLAY_COMPILES_SSD1322 \
  (VOXONE_MULTI_DISPLAY_HAS_SSD1322 || \
   VOXONE_DISPLAY_PROFILE == VOXONE_DISPLAY_PROFILE_OLED_256X64)

#define VOXONE_DISPLAY_CONTROLLER_NONE 0
#define VOXONE_DISPLAY_CONTROLLER_SSD1306 1
#define VOXONE_DISPLAY_CONTROLLER_SSD1309 2
#define VOXONE_DISPLAY_CONTROLLER_ST7789 3
#define VOXONE_DISPLAY_CONTROLLER_ST7796 4
#define VOXONE_DISPLAY_CONTROLLER_SH1106 5
#define VOXONE_DISPLAY_CONTROLLER_CH1116G 6
#define VOXONE_DISPLAY_CONTROLLER_SSD1322 7
#define VOXONE_DISPLAY_CONTROLLER_GC9A01 8
#define VOXONE_DISPLAY_CONTROLLER_ST7920 9

#if defined(VOXONE_DISPLAY_PROFILE) != defined(VOXONE_DISPLAY_CONTROLLER)
#error "Display profile and controller must be selected together"
#endif

namespace voxone {
namespace display_profile {

enum class ProfileId : uint8_t {
  None = VOXONE_DISPLAY_PROFILE_NONE,
  Oled128x64 = VOXONE_DISPLAY_PROFILE_OLED_128X64,
  St7789_284x76 = VOXONE_DISPLAY_PROFILE_ST7789_284X76,
  St7796_480x320 = VOXONE_DISPLAY_PROFILE_ST7796_480X320,
  Oled128x32 = VOXONE_DISPLAY_PROFILE_OLED_128X32,
  Oled256x64 = VOXONE_DISPLAY_PROFILE_OLED_256X64,
  Gc9a01_240x240 = VOXONE_DISPLAY_PROFILE_GC9A01_240X240,
  St7920_128x64 = VOXONE_DISPLAY_PROFILE_ST7920_128X64
};

enum class ControllerId : uint8_t {
  None = VOXONE_DISPLAY_CONTROLLER_NONE,
  Ssd1306 = VOXONE_DISPLAY_CONTROLLER_SSD1306,
  Ssd1309 = VOXONE_DISPLAY_CONTROLLER_SSD1309,
  St7789 = VOXONE_DISPLAY_CONTROLLER_ST7789,
  St7796 = VOXONE_DISPLAY_CONTROLLER_ST7796,
  Sh1106 = VOXONE_DISPLAY_CONTROLLER_SH1106,
  Ch1116g = VOXONE_DISPLAY_CONTROLLER_CH1116G,
  Ssd1322 = VOXONE_DISPLAY_CONTROLLER_SSD1322,
  Gc9a01 = VOXONE_DISPLAY_CONTROLLER_GC9A01,
  St7920 = VOXONE_DISPLAY_CONTROLLER_ST7920
};

struct Descriptor {
  ProfileId id;
  uint16_t width;
  uint16_t height;
  bool monochrome;
};

constexpr ProfileId profileFor(hardware::DisplayKind kind) {
  return kind == hardware::DisplayKind::None ? ProfileId::None :
      kind == hardware::DisplayKind::Ssd1306_128x32 ? ProfileId::Oled128x32 :
      (kind == hardware::DisplayKind::Ssd1306_128x64 ||
       kind == hardware::DisplayKind::Ssd1309_128x64 ||
       kind == hardware::DisplayKind::Sh1106_128x64 ||
       kind == hardware::DisplayKind::Ch1116g_128x64) ? ProfileId::Oled128x64 :
      kind == hardware::DisplayKind::St7789_284x76 ? ProfileId::St7789_284x76 :
      kind == hardware::DisplayKind::St7796_480x320 ?
          ProfileId::St7796_480x320 :
      kind == hardware::DisplayKind::St7920_128x64 ? ProfileId::St7920_128x64 :
      kind == hardware::DisplayKind::Ssd1322_256x64 ?
          ProfileId::Oled256x64 : ProfileId::Gc9a01_240x240;
}

constexpr ControllerId controllerFor(hardware::DisplayKind kind) {
  return kind == hardware::DisplayKind::None ? ControllerId::None :
      (kind == hardware::DisplayKind::Ssd1306_128x32 ||
       kind == hardware::DisplayKind::Ssd1306_128x64) ? ControllerId::Ssd1306 :
      kind == hardware::DisplayKind::Ssd1309_128x64 ? ControllerId::Ssd1309 :
      kind == hardware::DisplayKind::Sh1106_128x64 ? ControllerId::Sh1106 :
      kind == hardware::DisplayKind::Ch1116g_128x64 ? ControllerId::Ch1116g :
      kind == hardware::DisplayKind::St7789_284x76 ? ControllerId::St7789 :
      kind == hardware::DisplayKind::St7796_480x320 ? ControllerId::St7796 :
      kind == hardware::DisplayKind::St7920_128x64 ? ControllerId::St7920 :
      kind == hardware::DisplayKind::Ssd1322_256x64 ? ControllerId::Ssd1322 :
      ControllerId::Gc9a01;
}

constexpr Descriptor descriptor(ProfileId id) {
  return id == ProfileId::None ? Descriptor{id, 0, 0, false} :
      id == ProfileId::Oled128x32 ? Descriptor{id, 128, 32, true} :
      id == ProfileId::Oled128x64 ? Descriptor{id, 128, 64, true} :
      id == ProfileId::St7789_284x76 ? Descriptor{id, 284, 76, false} :
      id == ProfileId::St7796_480x320 ? Descriptor{id, 480, 320, false} :
      id == ProfileId::Oled256x64 ? Descriptor{id, 256, 64, true} :
      id == ProfileId::St7920_128x64 ? Descriptor{id, 128, 64, true} :
      Descriptor{id, 240, 240, false};
}

static_assert(profileFor(hardware::DisplayKind::Ssd1306_128x64) ==
                  ProfileId::Oled128x64,
              "SSD1306 must use the shared OLED 128x64 layout");
static_assert(profileFor(hardware::DisplayKind::Ssd1309_128x64) ==
                  ProfileId::Oled128x64,
              "SSD1309 must use the shared OLED 128x64 layout");
static_assert(profileFor(hardware::DisplayKind::Ssd1306_128x32) ==
                  ProfileId::Oled128x32,
              "SSD1306 128x32 must use the compact OLED layout");
static_assert(profileFor(hardware::DisplayKind::Sh1106_128x64) ==
                  ProfileId::Oled128x64,
              "SH1106 must use the shared OLED 128x64 layout");
static_assert(profileFor(hardware::DisplayKind::Ch1116g_128x64) ==
                  ProfileId::Oled128x64,
              "CH1116G must use the shared OLED 128x64 layout");
static_assert(controllerFor(hardware::DisplayKind::Ssd1306_128x64) !=
                  controllerFor(hardware::DisplayKind::Ssd1309_128x64),
              "OLED controllers remain distinct physical backends");
static_assert(profileFor(hardware::DisplayKind::Ssd1322_256x64) ==
                  ProfileId::Oled256x64,
              "SSD1322 must use the 256x64 OLED layout");
static_assert(controllerFor(hardware::DisplayKind::Gc9a01_240x240) ==
                  ControllerId::Gc9a01,
              "GC9A01 requires its own controller backend");

#if defined(VOXONE_DISPLAY_PROFILE)
constexpr ProfileId activeProfile() {
  return static_cast<ProfileId>(VOXONE_DISPLAY_PROFILE);
}
constexpr ControllerId activeController() {
  return static_cast<ControllerId>(VOXONE_DISPLAY_CONTROLLER);
}
constexpr Descriptor activeDescriptor() { return descriptor(activeProfile()); }
#endif

}  // namespace display_profile
}  // namespace voxone

#endif
