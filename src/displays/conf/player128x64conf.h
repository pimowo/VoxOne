#ifndef VOXONE_PLAYER128X64CONF_H
#define VOXONE_PLAYER128X64CONF_H

#include <stdint.h>
#include "../widgets/widgetsconfig.h"

// OLED 128x64 STARTUP coordinates shared by SSD1306 and SSD1309.
// The official bitmap occupies the top half; progress and attempted SSID keep
// their existing independent bands below it.
namespace startup128x64 {
constexpr WidgetConfig progress = {0, 36, 1, WA_CENTER};
constexpr WidgetConfig ssid = {0, 52, 1, WA_CENTER};
constexpr uint16_t maxSsidChars = 21;
constexpr uint16_t ssidBufferSize = maxSsidChars + 1;
}

// OLED 128x64 AP/setup coordinates shared by FIRST BOOT, Wi-Fi Recovery and
// SECURITY Recovery. The SSID uses the existing scrolling widget so a full
// 32-character AP name remains readable without splitting a word across rows.
namespace setup128x64 {
constexpr ScrollConfig title = {{1, 0, 2, WA_CENTER}, 140, 126, 0, 2, 35};
constexpr WidgetConfig product = {0, 18, 1, WA_CENTER};
constexpr ScrollConfig ssid = {{0, 26, 1, WA_CENTER}, 33, 128, 1200, 2, 35};
constexpr WidgetConfig detailLabel = {0, 37, 1, WA_CENTER};
constexpr WidgetConfig detailValue = {0, 45, 1, WA_CENTER};
constexpr ScrollConfig footer = {{1, 57, 1, WA_LEFT}, 140, 126, 0, 2, 15};
constexpr uint16_t visibleCharacters = 21;
}

// OLED 128x64 PLAYER coordinates shared by SSD1306 and SSD1309.
namespace player128x64 {
constexpr ScrollConfig station = {{0, 0, 1, WA_LEFT}, 140, 128, 5000, 2, 35};
constexpr ScrollConfig artist = {{0, 10, 1, WA_LEFT}, 140, 128, 5000, 2, 35};
constexpr ScrollConfig title = {{0, 20, 1, WA_LEFT}, 140, 128, 5000, 2, 35};
constexpr WidgetConfig wifi = {0, 56, 1, WA_RIGHT};
constexpr WidgetConfig volumeNumber = {0, 24, 0, WA_CENTER};
constexpr WidgetConfig volumeIp = {0, 56, 1, WA_CENTER};
constexpr WidgetConfig screensaverClock = {6, 36, 0, WA_CENTER};
constexpr uint16_t clockDigitTop = 33;
constexpr uint16_t clockColonLeft = 59;
// In the classic 5x7 font at size 2, digits occupy bitmap rows 0..6 while
// ':' occupies rows 2..6. Moving its cursor up by two pixels aligns the
// centers of the visible pixels without moving HH or MM.
constexpr uint16_t clockColonTop = 31;
}

// OLED 128x64 STATIONS coordinates shared by SSD1306 and SSD1309.
namespace stations128x64 {
constexpr WidgetConfig header = {0, 0, 1, WA_CENTER};
constexpr ScrollConfig selected = {{0, 24, 2, WA_CENTER}, 140, 128, 1200, 2, 35};
constexpr WidgetConfig playing = {2, 56, 1, WA_RIGHT};
constexpr WidgetConfig counter = {0, 56, 1, WA_CENTER};
}

// OLED 128x64 Bluetooth transport. Metadata keeps the same scrolling behavior
// as PLAYER, while the bottom half makes every encoder gesture explicit.
namespace btTransport128x64 {
constexpr WidgetConfig header = {0, 0, 1, WA_CENTER};
constexpr ScrollConfig artist = {{0, 10, 1, WA_LEFT}, 140, 128, 1200, 2, 35};
constexpr ScrollConfig title = {{0, 20, 2, WA_CENTER}, 140, 128, 1200, 2, 35};
constexpr WidgetConfig previous = {2, 36, 2, WA_LEFT};
constexpr WidgetConfig playback = {0, 40, 1, WA_CENTER};
constexpr WidgetConfig next = {2, 36, 2, WA_RIGHT};
constexpr WidgetConfig hint = {0, 56, 1, WA_CENTER};
}

// OLED 128x64 UPDATE coordinates shared by SSD1306 and SSD1309.
namespace update128x64 {
constexpr WidgetConfig title = {0, 0, 1, WA_CENTER};
constexpr WidgetConfig target = {0, 10, 1, WA_CENTER};
constexpr WidgetConfig percent = {0, 20, 2, WA_CENTER};
constexpr WidgetConfig activity = {0, 54, 1, WA_CENTER};
constexpr uint16_t barLeft = 4;
constexpr uint16_t barTop = 39;
constexpr uint16_t barWidth = 120;
constexpr uint16_t barHeight = 10;
constexpr uint16_t barInset = 2;
constexpr uint16_t barInteriorWidth = barWidth - 2 * barInset;
constexpr uint16_t barInteriorHeight = barHeight - 2 * barInset;
constexpr uint16_t indeterminateWidth = 18;
constexpr uint16_t indeterminateStep = 4;
}

#endif
