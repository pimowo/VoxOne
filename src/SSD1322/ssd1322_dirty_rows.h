#ifndef VOXONE_SSD1322_DIRTY_ROWS_H
#define VOXONE_SSD1322_DIRTY_ROWS_H

#include <stdint.h>

namespace voxone {
namespace ssd1322 {

// SSD1322 column addresses cover four pixels (two packed 4 bpp bytes).
// One contiguous span per changed row keeps command traffic bounded while
// preserving the pixels outside that row and span.
template <typename Emit>
inline uint32_t changedRows(const uint8_t* current, const uint8_t* previous,
                            uint16_t width, uint16_t height, Emit emit) {
  if (!current || !previous || width == 0 || (width & 3U) != 0) return 0;
  const uint16_t bytesPerRow = width / 2;
  const uint16_t columns = width / 4;
  uint32_t transmitted = 0;
  for (uint16_t row = 0; row < height; ++row) {
    const uint32_t base = static_cast<uint32_t>(row) * bytesPerRow;
    uint16_t first = columns;
    uint16_t last = 0;
    for (uint16_t col = 0; col < columns; ++col) {
      const uint32_t offset = base + static_cast<uint32_t>(col) * 2;
      if (current[offset] == previous[offset] &&
          current[offset + 1] == previous[offset + 1]) continue;
      if (first == columns) first = col;
      last = col;
    }
    if (first == columns) continue;
    const uint16_t byteCount = static_cast<uint16_t>((last - first + 1) * 2);
    emit(row, first, last, current + base + first * 2, byteCount);
    transmitted += byteCount;
  }
  return transmitted;
}

}  // namespace ssd1322
}  // namespace voxone

#endif
