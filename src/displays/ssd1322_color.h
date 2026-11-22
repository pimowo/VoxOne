#ifndef VOXONE_SSD1322_COLOR_H
#define VOXONE_SSD1322_COLOR_H

#include <stdint.h>

namespace voxone {
namespace ssd1322_color {

inline uint8_t fromRgb565(uint16_t color) {
  if (color <= 0x0f) return static_cast<uint8_t>(color);
  const uint16_t red = (color >> 11) & 0x1f;
  const uint16_t green = (color >> 5) & 0x3f;
  const uint16_t blue = color & 0x1f;
  // Integer Rec. 601 luminance scaled directly to the SSD1322 0..15 range.
  return static_cast<uint8_t>(
      (red * 299u * 15u / 31u + green * 587u * 15u / 63u +
       blue * 114u * 15u / 31u + 500u) /
      1000u);
}

}  // namespace ssd1322_color
}  // namespace voxone

#endif
