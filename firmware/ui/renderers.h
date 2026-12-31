// Presentations of the UI view model (UI_CORE §7) for COLOR480x320 (ST7796S) and GRAY256x64
// (SSD1322). Layout only: every decision about content and state is in UI Core (ViewModel).
// Each screen is a fixed set of regions; a region is redrawn (and marked dirty on the canvas)
// only when its content key changes, so a turn of the encoder or a VU step touches a few
// rectangles, never the whole panel. A new screen redraws everything once.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "ui/canvas.h"
#include "ui/ui_core.h"

namespace voxone::ui {

struct RenderStats {
  uint32_t frames = 0;         // render() calls
  uint32_t regionsDrawn = 0;   // regions redrawn since boot
  uint32_t fullRedraws = 0;    // screen changes / invalidations
};

constexpr int kMaxRegions = 16;

class ColorRenderer {
 public:
  explicit ColorRenderer(Rgb565Canvas& canvas) : c_(canvas) {}
  void render(const ViewModel& vm);
  void invalidate() { valid_ = false; }
  const RenderStats& stats() const { return stats_; }

  static constexpr uint32_t kScrollPxPerS = 40;
  static constexpr uint32_t kScrollPauseMs = 1500;

 private:
  bool region(int id, uint64_t key, const Rect& r);
  void player(const ViewModel& vm);
  void threeZone(const ViewModel& vm);
  void boot(const ViewModel& vm);
  void overlay(const ViewModel& vm);
  // VU bar: only the columns whose colour changed (level span, old and new peak) are redrawn and
  // marked dirty; the pixels equal a full redraw of the bar.
  bool vuBar(int bar, const Rect& r, uint8_t level, uint8_t peak);
  // PLAYER title: the text is drawn once per title into a strip; a scroll step copies the window
  // and marks only the rows with ink. The pixels equal drawing the text at the offset.
  bool title(const ViewModel& vm);

  Rgb565Canvas& c_;
  bool valid_ = false;
  Screen screen_ = Screen::Boot;
  uint64_t keys_[kMaxRegions] = {};
  std::string overlay_;
  RenderStats stats_;
  // VU state as drawn (valid while valid_ and vuDrawn_)
  bool vuDrawn_[2] = {false, false};
  uint8_t vuLevel_[2] = {0, 0};
  uint8_t vuPeak_[2] = {0, 0};
  std::vector<uint16_t> vuGrad_;  // colour per column of the bar
  // title strip
  std::vector<uint16_t> strip_;
  std::string stripText_;
  int stripW_ = 0;
  int stripTextW_ = 0;
  int inkTop_ = 0, inkRows_ = 0;  // rows of the title region with any text pixel
  bool titleDrawn_ = false;
  int titleOff_ = -1;
};

class GrayRenderer {
 public:
  explicit GrayRenderer(Gray4Canvas& canvas) : c_(canvas) {}
  void render(const ViewModel& vm);
  void invalidate() { valid_ = false; }
  const RenderStats& stats() const { return stats_; }

  static constexpr uint32_t kScrollPxPerS = 24;
  static constexpr uint32_t kScrollPauseMs = 1500;

 private:
  bool region(int id, uint64_t key, const Rect& r);
  void player(const ViewModel& vm);
  void threeZone(const ViewModel& vm);
  void boot(const ViewModel& vm);
  void overlay(const ViewModel& vm);

  Gray4Canvas& c_;
  bool valid_ = false;
  Screen screen_ = Screen::Boot;
  uint64_t keys_[kMaxRegions] = {};
  std::string overlay_;
  RenderStats stats_;
};

}  // namespace voxone::ui
