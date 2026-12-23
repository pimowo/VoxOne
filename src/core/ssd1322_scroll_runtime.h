#ifndef VOXONE_SSD1322_SCROLL_RUNTIME_H
#define VOXONE_SSD1322_SCROLL_RUNTIME_H

#include <stdint.h>
#include <string.h>

#include "player_scroll_controller.h"
#include "../displays/ssd1322_live_v5.h"

namespace voxone {
namespace ssd1322_scroll {

// DisplayTask owns this scheduler. The pixel renderer retains the text,
// clipping and geometry; only offsets are passed into its Frame.
class Runtime {
 public:
  void update(const char* station, const char* artist, const char* title,
              uint32_t nowMs, const display_scroll::ScrollSettings& settings,
              display_scroll::ScrollSettingsSource source) {
    const bool reconfigured = controller_.configure(
        display_scroll::ScrollRendererProfile::Oled256x64, settings, source);
    const char* values[3] = {station, artist, title};
    const uint8_t scales[3] = {2, 1, 1};
    display_scroll::PlayerScrollRowMetrics metrics[3]{};
    for (uint8_t row = 0; row < 3; ++row) {
      const char* value = values[row] ? values[row] : "";
      if (strncmp(text_[row], value, sizeof(text_[row])) != 0) {
        strncpy(text_[row], value, sizeof(text_[row]) - 1);
        text_[row][sizeof(text_[row]) - 1] = '\0';
        if (++revision_[row] == 0) ++revision_[row];
      }
      const uint16_t pixels = static_cast<uint16_t>(
          voxone_oled_lab_m0::glyphCount(text_[row]) * 6U * scales[row]);
      const uint16_t viewport = row == 0
          ? voxone_oled_lab_m0::kStation.w :
          row == 1 ? voxone_oled_lab_m0::kArtist.w :
                     voxone_oled_lab_m0::kTitle.w;
      metrics[row] = display_scroll::PlayerScrollRowMetrics{
          1, viewport, pixels,
          static_cast<uint16_t>(pixels > viewport
              ? pixels + voxone_oled_lab_m0::kScrollGap : 0),
          revision_[row]};
    }
    (void)controller_.setRows(metrics, 3);
    if (!active_ || reconfigured) {
      controller_.enter(nowMs);
      active_ = true;
    }
    (void)controller_.tick(nowMs);
  }

  uint16_t offset(uint8_t row) const {
    return row < 3 ? controller_.offsetPixels(row) : 0;
  }

  void leave() {
    controller_.leave();
    active_ = false;
  }

 private:
  display_scroll::PlayerScrollController controller_{};
  char text_[3][170]{};
  uint32_t revision_[3]{};
  bool active_ = false;
};

}  // namespace ssd1322_scroll
}  // namespace voxone

#endif
