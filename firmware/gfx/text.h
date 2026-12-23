// Scaled 5x7 text rendering on a Panel (one blit per character cell).
#pragma once

#include <cstdint>

#include "gfx/panel.h"

namespace voxone::gfx {

constexpr int kMaxTextScale = 4;

// Character cell including one column/row of spacing: 6*scale x 8*scale.
constexpr int textWidth(int chars, int scale) { return chars * 6 * scale; }
constexpr int textHeight(int scale) { return 8 * scale; }

// Draws text with its top-left corner at (x, y); characters outside the panel are skipped.
// scale is clamped to 1..kMaxTextScale.
void drawText(Panel& panel, int x, int y, const char* text, int scale, uint16_t fg, uint16_t bg);

}  // namespace voxone::gfx
