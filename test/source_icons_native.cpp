#include "../src/core/source_icons.h"

#include <cassert>
#include <cstring>

int main() {
  const DisplaySourceKind sources[] = {
      DisplaySourceKind::Radio, DisplaySourceKind::Bluetooth,
      DisplaySourceKind::HomeAssistant, DisplaySourceKind::Dlna,
      DisplaySourceKind::Local};
  // Each source keeps its own bitmap after the retired AUX/SPDIF icons were
  // removed: no identity may pick up a neighbour's pixels.
  const SourceIconKind icons[] = {
      SourceIconKind::WebRadio, SourceIconKind::Bluetooth,
      SourceIconKind::HomeAssistant, SourceIconKind::Dlna,
      SourceIconKind::Local};
  const uint8_t expected[][8] = {
      {0x24, 0x42, 0x18, 0x18, 0x7E, 0x42, 0x5A, 0x7E},
      {0x10, 0x18, 0x14, 0x52, 0x34, 0x52, 0x14, 0x18},
      {0x18, 0x3C, 0x7E, 0x42, 0x5A, 0x66, 0x42, 0x7E},
      {0x70, 0x50, 0x5C, 0x54, 0x56, 0x54, 0x5C, 0x70},
      {0x7C, 0x46, 0x5E, 0x5E, 0x42, 0x5A, 0x42, 0x7E}};
  static_assert(sizeof(kSourceIconBitmaps) / sizeof(kSourceIconBitmaps[0]) ==
                    sizeof(sources) / sizeof(sources[0]),
                "one icon per displayed source kind");
  for (unsigned i = 0; i < sizeof(sources) / sizeof(sources[0]); ++i) {
    assert(sourceIconFor(sources[i]) == icons[i]);
    assert(static_cast<unsigned>(icons[i]) == i);
    assert(std::memcmp(sourceIconBitmap(icons[i]).rows, expected[i], 8) == 0);
  }
  for (const auto source : sources) {
    const auto icon = sourceIconFor(source);
    const auto& bitmap = sourceIconBitmap(icon);
    uint8_t pixels = 0;
    for (uint8_t row : bitmap.rows) pixels |= row;
    assert(pixels != 0);
  }
  assert(sourceIconFor(DisplaySourceKind::Radio) !=
         sourceIconFor(DisplaySourceKind::Bluetooth));
  assert(sourceIconFor(DisplaySourceKind::HomeAssistant) !=
         sourceIconFor(DisplaySourceKind::Dlna));
  assert(sourceIconFor(DisplaySourceKind::Dlna) !=
         sourceIconFor(DisplaySourceKind::Local));
}
