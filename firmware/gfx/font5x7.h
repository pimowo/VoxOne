// 5x7 bitmap font for diagnostic text (own drawing, VOX-GEN2-03).
#pragma once

#include <cstdint>

namespace voxone::gfx {

constexpr int kGlyphWidth = 5;
constexpr int kGlyphHeight = 7;

// Rows top to bottom; bit 4 is the leftmost column. Unknown characters return nullptr.
// Lower-case letters map to upper case.
const uint8_t* glyph(char c);

}  // namespace voxone::gfx
