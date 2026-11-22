#ifndef VOXONE_SSD1322_LAYOUT_H
#define VOXONE_SSD1322_LAYOUT_H

#include "widgets/widgetsconfig.h"

namespace voxone {
namespace ssd1322_layout {

constexpr uint16_t kWidth = 256;
constexpr uint16_t kFrameWidth = 1;
constexpr uint16_t kMaximumWidth = kWidth - kFrameWidth * 2;
constexpr uint16_t kBootLogoTop = 8;

// Hi-Fi PLAYER geometry shared by fixed M0 and runtime-selected L0.  The
// rightmost 48 px are reserved for vertical VU and transport; the scroll rows
// never overlap those controls.
const ScrollConfig meta PROGMEM =
    {{1, 12, 2, WA_LEFT}, 170, 205, 5000, 2, 25};
const ScrollConfig title1 PROGMEM =
    {{1, 29, 1, WA_LEFT}, 170, 205, 5000, 2, 25};
const ScrollConfig title2 PROGMEM =
    {{1, 38, 1, WA_LEFT}, 170, 205, 5000, 2, 25};
const ScrollConfig playlist PROGMEM =
    {{kFrameWidth, 30, 1, WA_LEFT}, 140, kMaximumWidth, 500, 2, 25};
const ScrollConfig apTitle PROGMEM =
    {{kFrameWidth + 1, kFrameWidth + 1, 1, WA_CENTER},
     140, kMaximumWidth - 2, 0, 2, 25};
const ScrollConfig apSettings PROGMEM =
    {{kFrameWidth, 64 - 7, 1, WA_LEFT},
     140, kMaximumWidth, 0, 2, 25};

const FillConfig metaBackground PROGMEM =
    {{0, 0, 0, WA_LEFT}, 0, 0, false};
const FillConfig metaBackgroundInverse PROGMEM =
    {{0, 18, 0, WA_LEFT}, kWidth, 1, false};
const FillConfig volumeBar PROGMEM =
    {{0, 64 - 1 - 1 - 1, 0, WA_LEFT}, kWidth, 3, true};
const FillConfig playlistBackground PROGMEM =
    {{0, 26, 0, WA_LEFT}, kWidth, 12, false};

const WidgetConfig bootString PROGMEM = {0, 64 - 8, 1, WA_CENTER};
const WidgetConfig bitrate PROGMEM = {0, 45, 1, WA_RIGHT};
const WidgetConfig volumeText PROGMEM = {110, 56, 1, WA_LEFT};
const WidgetConfig ipText PROGMEM = {1, 56, 1, WA_LEFT};
const WidgetConfig rssi PROGMEM = {214, 56, 1, WA_LEFT};
const WidgetConfig number PROGMEM = {0, 45, 1, WA_CENTER};
const WidgetConfig apName PROGMEM = {0, 18, 1, WA_CENTER};
const WidgetConfig apName2 PROGMEM = {0, 26, 1, WA_CENTER};
const WidgetConfig apPasswordWidget PROGMEM = {0, 37, 1, WA_CENTER};
const WidgetConfig apPassword2Widget PROGMEM = {0, 45, 1, WA_CENTER};
const WidgetConfig clock PROGMEM = {0, 22, 1, WA_RIGHT};
const WidgetConfig vu PROGMEM = {1, 28, 1, WA_LEFT};
const WidgetConfig bootWatchdog PROGMEM = {0, 64 - 8 * 2 - 5, 1, WA_CENTER};
const ProgressConfig bootProgress PROGMEM = {90, 10, 4};
const VUBandsConfig bands PROGMEM = {12, 48, 2, 1, 8, 3};
const MoveConfig clockMove PROGMEM = {0, 0, -1};

}  // namespace ssd1322_layout
}  // namespace voxone

#endif
