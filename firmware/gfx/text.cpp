#include "gfx/text.h"

#include <algorithm>

#include "gfx/font5x7.h"

namespace voxone::gfx {

void drawText(Panel& panel, int x, int y, const char* text, int scale, uint16_t fg, uint16_t bg) {
  scale = std::clamp(scale, 1, kMaxTextScale);
  const int cw = 6 * scale;
  const int ch = 8 * scale;
  const Size sz = panel.size();
  uint16_t cell[6 * kMaxTextScale * 8 * kMaxTextScale];

  for (; *text != '\0'; ++text, x += cw) {
    if (x < 0 || y < 0 || x + cw > sz.width || y + ch > sz.height) continue;
    const uint8_t* rows = glyph(*text);
    for (int py = 0; py < ch; ++py) {
      const int gy = py / scale;
      const uint8_t bits = (rows != nullptr && gy < kGlyphHeight) ? rows[gy] : 0;
      for (int px = 0; px < cw; ++px) {
        const int gx = px / scale;
        const bool on = gx < kGlyphWidth && (bits & (0x10 >> gx)) != 0;
        cell[py * cw + px] = on ? fg : bg;
      }
    }
    panel.blit(x, y, cw, ch, cell);
  }
}

}  // namespace voxone::gfx
