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

// A marquee text rendered once into an off-screen strip (RGB565, the region's background); a
// scroll step copies the visible window of the rows that hold ink into the frame and marks only
// those rows dirty. The pixels equal drawing the text at the offset on the background (M5c: used
// by the PLAYER title and by the scrolling centre text of the list / menu screens).
class TextStrip {
 public:
  // (Re)renders when text, font or colours differ. Returns false when the text is too wide for a
  // strip (the caller draws it directly).
  bool prepare(const assets::Font& f, const std::string& text, int boxW, int h, int baseline, Rgb fg, Rgb bg);
  // Copies the window at `off` into box (x, y, w = boxW used at prepare, h). allRows: every row
  // (first draw), otherwise only the ink rows. Returns the rectangle written (empty: nothing).
  Rect blit(Rgb565Canvas& c, int x, int y, int off, bool allRows) const;
  int textWidth() const { return textW_; }
  bool valid() const { return w_ > 0; }
  void reset();

 private:
  std::vector<uint16_t> px_;
  std::string text_;
  const assets::Font* font_ = nullptr;
  uint16_t fg_ = 0, bg_ = 0;
  int w_ = 0, h_ = 0, boxW_ = 0, textW_ = 0, inkTop_ = 0, inkRows_ = 0;
};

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
  void netSetup(const ViewModel& vm);  // M4e: NET_SETUP (AP name, password, portal address)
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
  TextStrip titleStrip_;
  std::string titleText_;
  int titleTextW_ = 0;
  bool titleDrawn_ = false;
  int titleOff_ = -1;
  // centre marquee of the three-zone screens (station list, sources, menu)
  TextStrip centerStrip_;
  int centerOff_ = -1;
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
  void netSetup(const ViewModel& vm);

  Gray4Canvas& c_;
  bool valid_ = false;
  Screen screen_ = Screen::Boot;
  uint64_t keys_[kMaxRegions] = {};
  std::string overlay_;
  RenderStats stats_;
};

}  // namespace voxone::ui
