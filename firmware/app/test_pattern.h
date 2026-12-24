// Boot orientation test pattern (VOX-GEN2-03 M2a). Asymmetric on purpose: every edge has its own
// label and colour, so a rotated or mirrored image is obvious at a glance.
#pragma once

#include <cstdint>

#include "gfx/panel.h"

namespace voxone {

class TestPattern {
 public:
  explicit TestPattern(gfx::Panel& panel) : panel_(panel) {}

  // Full redraw (after boot or a rotation change).
  void drawStatic(const char* buildId);
  // Updates the frame counter and moves the marker one step.
  void drawFrame(uint32_t frame);
  // One notice line between the frame counter and the marker track (M2c: the one-time setup
  // code); "" clears it.
  void drawNotice(const char* text);

 private:
  gfx::Panel& panel_;
  int markerX_ = -1;
};

}  // namespace voxone
