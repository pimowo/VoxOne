#include "app/test_pattern.h"

#include <cstdio>
#include <cstring>

#include "gfx/text.h"

namespace voxone {

namespace {

using gfx::rgb565;

const uint16_t kBackground = rgb565(24, 24, 32);
const uint16_t kWhite = rgb565(255, 255, 255);
const uint16_t kRed = rgb565(255, 0, 0);
const uint16_t kGreen = rgb565(0, 255, 0);
const uint16_t kBlue = rgb565(0, 0, 255);
const uint16_t kYellow = rgb565(255, 255, 0);

constexpr int kBar = 10;          // edge bar thickness
constexpr int kLabelScale = 4;
constexpr int kInfoScale = 2;
constexpr int kTrackHeight = 24;  // moving marker track above the BOTTOM label
constexpr int kMarker = 24;
constexpr int kMarkerStep = 6;

void centeredText(gfx::Panel& p, int y, const char* s, int scale, uint16_t fg) {
  const int w = gfx::textWidth(static_cast<int>(strlen(s)), scale);
  gfx::drawText(p, (p.size().width - w) / 2, y, s, scale, fg, kBackground);
}

int trackY(const gfx::Size& sz) {
  return sz.height - kBar - gfx::textHeight(kLabelScale) - 8 - kTrackHeight;
}

}  // namespace

void TestPattern::drawStatic(const char* buildId) {
  const gfx::Size sz = panel_.size();
  const int w = sz.width;
  const int h = sz.height;
  panel_.fillRect(0, 0, w, h, kBackground);

  // Edges: TOP red, BOTTOM blue, LEFT green, RIGHT yellow.
  panel_.fillRect(0, 0, w, kBar, kRed);
  panel_.fillRect(0, h - kBar, w, kBar, kBlue);
  panel_.fillRect(0, kBar, kBar, h - 2 * kBar, kGreen);
  panel_.fillRect(w - kBar, kBar, kBar, h - 2 * kBar, kYellow);
  // Single corner marker: a white square at the logical origin (top-left) only.
  panel_.fillRect(kBar, kBar, 28, 28, kWhite);

  const int labelH = gfx::textHeight(kLabelScale);
  centeredText(panel_, kBar + 6, "TOP", kLabelScale, kRed);
  centeredText(panel_, h - kBar - labelH, "BOTTOM", kLabelScale, kBlue);
  // LEFT/RIGHT sit in the middle row next to their bars (drawn upright, not rotated).
  const int midY = (h - labelH) / 2;
  gfx::drawText(panel_, kBar + 6, midY, "LEFT", kLabelScale, kGreen, kBackground);
  gfx::drawText(panel_, w - kBar - 6 - gfx::textWidth(5, kLabelScale), midY, "RIGHT", kLabelScale,
                kYellow, kBackground);

  centeredText(panel_, midY - 2 * gfx::textHeight(kInfoScale) - 4, "VOXONE GEN2 M2A", kInfoScale,
               kWhite);
  char line[40];
  snprintf(line, sizeof(line), "%dX%d ROT %u", w, h, static_cast<unsigned>(panel_.rotation()));
  centeredText(panel_, midY - gfx::textHeight(kInfoScale) - 2, line, kInfoScale, kWhite);
  snprintf(line, sizeof(line), "BUILD %.24s", buildId);
  centeredText(panel_, midY + labelH + 6, line, kInfoScale, kWhite);

  // Colour check: R G B swatches must show red, green, blue (no inversion, no BGR swap).
  const int sw = 36;
  const int sy = 2 * kBar + 50;
  const int sx = (w - 3 * sw - 2 * 8) / 2;
  panel_.fillRect(sx, sy, sw, sw / 2, kRed);
  panel_.fillRect(sx + sw + 8, sy, sw, sw / 2, kGreen);
  panel_.fillRect(sx + 2 * (sw + 8), sy, sw, sw / 2, kBlue);

  markerX_ = -1;
}

void TestPattern::drawFrame(uint32_t frame) {
  const gfx::Size sz = panel_.size();
  char line[24];
  snprintf(line, sizeof(line), "FRAME %06lu", static_cast<unsigned long>(frame % 1000000u));
  centeredText(panel_, (sz.height - gfx::textHeight(kLabelScale)) / 2 + gfx::textHeight(kLabelScale) +
                           gfx::textHeight(kInfoScale) + 10,
               line, kInfoScale, kWhite);

  // Marker runs left to right, then restarts at the left: the direction of travel is visible.
  const int left = kBar + 4;
  const int span = sz.width - 2 * left - kMarker;
  const int x = left + static_cast<int>((frame * kMarkerStep) % static_cast<uint32_t>(span));
  const int y = trackY(sz);
  if (markerX_ >= 0) panel_.fillRect(markerX_, y, kMarker, kMarker, kBackground);
  panel_.fillRect(x, y, kMarker, kMarker, kWhite);
  markerX_ = x;
}

void TestPattern::drawNotice(const char* text) {
  const gfx::Size sz = panel_.size();
  const int h = gfx::textHeight(kInfoScale);
  const int y = trackY(sz) - h - 6;
  panel_.fillRect(kBar + 4, y, sz.width - 2 * (kBar + 4), h, kBackground);
  if (text[0] != '\0') centeredText(panel_, y, text, kInfoScale, kYellow);
}

}  // namespace voxone
