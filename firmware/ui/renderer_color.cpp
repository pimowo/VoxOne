// COLOR480x320 presentation (ST7796S, L0). Dark, readable, an evolution of the GEN1 TFT layout
// (station band on top, title lines, VU, status bar at the bottom), not a copy of it.
#include <cstdio>

#include "ui/renderers.h"

namespace voxone::ui {

namespace {

using namespace assets;

constexpr Rgb kBg{11, 17, 24};
constexpr Rgb kBar{18, 27, 38};
constexpr Rgb kTrack{28, 40, 55};
constexpr Rgb kText{244, 248, 252};
constexpr Rgb kDim{138, 155, 176};
constexpr Rgb kArtist{150, 200, 245};
constexpr Rgb kAccent{0, 170, 239};
constexpr Rgb kAccent2{35, 124, 247};
constexpr Rgb kOk{61, 220, 132};
constexpr Rgb kWarn{255, 176, 32};
constexpr Rgb kErr{255, 90, 95};

constexpr int kW = 480, kH = 320, kPad = 16;

// Region ids (keys_ slots).
enum : int { kTop, kStation, kArtistR, kTitle, kVuL, kVuR, kVuLabels, kStatus, kHeader, kCenter, kFooter, kSetup };

const Rect kTopR{0, 0, kW, 40};
const Rect kStationR{0, 46, kW, 44};
const Rect kArtistRect{0, 94, kW, 34};
const Rect kTitleR{kPad, 130, kW - 2 * kPad, 42};
const Rect kVuLR{44, 194, kW - 44 - kPad, 24};
const Rect kVuRR{44, 228, kW - 44 - kPad, 24};
const Rect kVuLabelR{0, 190, 44, 66};
const Rect kStatusR{0, 280, kW, 40};
const Rect kSetupR{0, 256, kW, 24};
const Rect kOverlayR{60, 120, kW - 120, 80};

const Rect kHeaderR{0, 0, kW, 64};
const Rect kCenterR{0, 64, kW, 192};
const Rect kFooterR{0, 256, kW, 64};

Rgb mix(Rgb a, Rgb b, int num, int den) {
  return Rgb{static_cast<uint8_t>(a.r + (b.r - a.r) * num / den), static_cast<uint8_t>(a.g + (b.g - a.g) * num / den),
             static_cast<uint8_t>(a.b + (b.b - a.b) * num / den)};
}

Rgb toneColor(ViewModel::Tone t) {
  switch (t) {
    case ViewModel::Tone::Ok: return kOk;
    case ViewModel::Tone::Busy: return kWarn;
    case ViewModel::Tone::Error: return kErr;
    case ViewModel::Tone::Idle: break;
  }
  return kDim;
}

void centered(Rgb565Canvas& c, const Font& f, int y, const std::string& s, Rgb col, int maxW = kW - 2 * kPad) {
  const std::string t = fitText(f, s, maxW);
  c.text(f, (kW - textWidth(f, t)) / 2, y, t, col);
}

// Speaker (volume) and Wi-Fi marks from rectangles only.
void speaker(Rgb565Canvas& c, int x, int y, Rgb col) {
  c.fill(Rect{x, y + 6, 5, 8}, col);
  for (int i = 0; i < 7; ++i) c.fill(Rect{x + 5 + i, y + 6 - i, 1, 8 + 2 * i}, col);
}

void wifi(Rgb565Canvas& c, int x, int y, bool up) {
  const Rgb on = up ? kText : kTrack;
  for (int i = 0; i < 4; ++i) c.fill(Rect{x + i * 6, y + 14 - 4 * i - 2, 4, 4 * i + 4}, on);
  if (!up) {
    for (int i = 0; i < 20; ++i) c.fill(Rect{x + i, y + i * 18 / 20, 2, 2}, kErr);
  }
}

void chevron(Rgb565Canvas& c, int x, int y, int dir, Rgb col) {  // filled triangle 14x28, dir -1 = left
  for (int i = 0; i < 28; ++i) {
    const int w = 1 + (i < 14 ? i : 27 - i);
    c.fill(Rect{dir < 0 ? x + 14 - w : x, y + i, w, 1}, col);
  }
}

void vuBar(Rgb565Canvas& c, const Rect& r, uint8_t level, uint8_t peak) {
  c.fill(r, kTrack);
  const int len = r.w * level / 255;
  for (int x = 0; x < len; ++x) {  // brand gradient, amber and red near full scale
    const int pos = x * 100 / r.w;
    const Rgb col = pos < 78 ? mix(kAccent2, kAccent, pos, 78) : pos < 90 ? kWarn : kErr;
    c.fill(Rect{r.x + x, r.y, 1, r.h}, col);
  }
  if (peak > 0) {
    const int px = r.x + (r.w - 3) * peak / 255;
    c.fill(Rect{px, r.y, 3, r.h}, kText);
  }
}

}  // namespace

bool ColorRenderer::region(int id, uint64_t key, const Rect& r) {
  if (valid_ && keys_[id] == key) return false;
  keys_[id] = key;
  c_.setClip(r);
  c_.markDirty(r);
  ++stats_.regionsDrawn;
  return true;
}

void ColorRenderer::render(const ViewModel& vm) {
  ++stats_.frames;
  if (vm.screen != screen_) valid_ = false;
  // An overlay appearing or going away redraws the screen once (rare).
  if (vm.overlay != overlay_) {
    overlay_ = vm.overlay;
    valid_ = false;
  }
  if (!valid_) {
    ++stats_.fullRedraws;
    c_.resetClip();
    c_.fill(Rect{0, 0, kW, kH}, kBg);
    c_.markDirty(Rect{0, 0, kW, kH});
  }
  screen_ = vm.screen;
  switch (vm.screen) {
    case Screen::Boot:
    case Screen::Goodbye: boot(vm); break;
    case Screen::Player: player(vm); break;
    default: threeZone(vm); break;
  }
  c_.resetClip();
  valid_ = true;
}

void ColorRenderer::boot(const ViewModel& vm) {
  if (!region(kCenter, Key().add(vm.center).add(vm.demo).add(vm.footerLeft).value(), Rect{0, 0, kW, kH})) return;
  c_.fill(Rect{0, 0, kW, kH}, kBg);
  const ColorImage& logo = kLogoColor;
  const int y = vm.screen == Screen::Goodbye ? 80 : 104;
  c_.image((kW - logo.w) / 2, y, logo);
  if (vm.screen == Screen::Goodbye) centered(c_, kB26, 250, vm.center, kText);
  if (vm.demo) centered(c_, kR18, 300, "TEST WYŚWIETLACZA — dane syntetyczne", kWarn);
  else if (!vm.footerLeft.empty()) centered(c_, kR18, 300, vm.footerLeft, kDim);  // firmware (build)
}

void ColorRenderer::player(const ViewModel& vm) {
  bool drew = false;
  // Top bar: source, network, volume / MUTE / LINE.
  char vol[16];
  std::snprintf(vol, sizeof(vol), "%u%%", static_cast<unsigned>(vm.volume));
  const std::string level = vm.line ? "LINE" : vm.muted ? "MUTE" : vol;
  if (region(kTop, Key().add(vm.sourceShort).add(vm.network).add(level).add(vm.demo).value(), kTopR)) {
    drew = true;
    c_.fill(kTopR, kBar);
    int x = c_.text(kR18, kPad, 27, vm.sourceShort, kAccent);
    if (vm.demo) c_.text(kR18, x + 14, 27, "TEST", kWarn);
    const int lw = textWidth(kR18, level);
    const Rgb lc = vm.muted ? kWarn : vm.line ? kAccent : kText;
    c_.text(kR18, kW - kPad - lw, 27, level, lc);
    if (!vm.line) speaker(c_, kW - kPad - lw - 22, 10, lc);
    wifi(c_, kW - kPad - lw - 64, 12, vm.network);
  }
  if (region(kStation, Key().add(vm.station).value(), kStationR)) {
    drew = true;
    c_.fill(kStationR, kBg);
    if (vm.station.empty()) {
      c_.text(kB30, kPad, kStationR.y + 32, "Brak stacji", kDim);
    } else {
      c_.text(kB30, kPad, kStationR.y + 32, fitText(kB30, vm.station, kW - 2 * kPad), kText);
    }
  }
  if (region(kArtistR, Key().add(vm.artist).value(), kArtistRect)) {
    drew = true;
    c_.fill(kArtistRect, kBg);
    c_.text(kR24, kPad, kArtistRect.y + 25, fitText(kR24, vm.artist, kW - 2 * kPad), kArtist);
  }
  // Title: the active centre zone, the only scrolling text on PLAYER (UX-SCR-005).
  const int tw = textWidth(kR28, vm.title);
  const int off = marqueeOffset(tw, kTitleR.w, vm.nowMs - vm.titleSinceMs, kScrollPxPerS, kScrollPauseMs);
  if (region(kTitle, Key().add(vm.title).add(static_cast<uint64_t>(off)).value(), kTitleR)) {
    drew = true;
    c_.fill(kTitleR, kBg);
    c_.text(kR28, kTitleR.x - off, kTitleR.y + 30, vm.title, kText);
  }
  if (region(kVuLabels, 1, kVuLabelR)) {
    c_.fill(kVuLabelR, kBg);
    c_.text(kR18, kPad, kVuLR.y + 19, "L", kDim);
    c_.text(kR18, kPad, kVuRR.y + 19, "P", kDim);
  }
  if (region(kVuL, Key().add(vm.vu.left).add(vm.vu.peakLeft).value(), kVuLR)) {
    drew = true;
    vuBar(c_, kVuLR, vm.vu.left, vm.vu.peakLeft);
  }
  if (region(kVuR, Key().add(vm.vu.right).add(vm.vu.peakRight).value(), kVuRR)) {
    drew = true;
    vuBar(c_, kVuRR, vm.vu.right, vm.vu.peakRight);
  }
  if (region(kSetup, Key().add(vm.setupCode).value(), kSetupR)) {
    c_.fill(kSetupR, kBg);
    if (!vm.setupCode.empty()) centered(c_, kR18, kSetupR.y + 19, "SETUP " + vm.setupCode, kWarn);
  }
  if (region(kStatus, Key().add(vm.state).add(static_cast<uint64_t>(vm.tone)).add(vm.format).value(), kStatusR)) {
    drew = true;
    c_.fill(kStatusR, kBar);
    const Rgb tc = toneColor(vm.tone);
    c_.fill(Rect{kPad, kStatusR.y + 15, 10, 10}, tc);
    const int fw = textWidth(kR18, vm.format);
    c_.text(kR18, kPad + 18, kStatusR.y + 26, fitText(kR18, vm.state, kW - 3 * kPad - 18 - fw), tc);
    c_.text(kR18, kW - kPad - fw, kStatusR.y + 26, vm.format, kDim);
  }
  if (!vm.overlay.empty() && drew) overlay(vm);
}

void ColorRenderer::overlay(const ViewModel& vm) {
  c_.setClip(kOverlayR);
  c_.markDirty(kOverlayR);
  c_.fill(kOverlayR, kAccent);
  const Rect in{kOverlayR.x + 3, kOverlayR.y + 3, kOverlayR.w - 6, kOverlayR.h - 6};
  c_.fill(in, kBar);
  centered(c_, kB26, kOverlayR.y + 50, vm.overlay, kText, kOverlayR.w - 24);
}

void ColorRenderer::threeZone(const ViewModel& vm) {
  const bool error = vm.screen == Screen::Error;
  if (region(kHeader, Key().add(vm.header).add(vm.demo).value(), kHeaderR)) {
    c_.fill(kHeaderR, kBar);
    centered(c_, kB26, 42, vm.header, error ? kErr : kText);
    if (vm.demo) c_.text(kR18, kPad, 40, "TEST", kWarn);  // synthetic feed marker
  }
  uint64_t ckey;
  int off = 0;
  if (vm.centerNumber) {
    ckey = Key().add(vm.center).add(vm.slider).value();
  } else {
    const int tw = textWidth(kB40, vm.center);
    off = marqueeOffset(tw, kW - 2 * 44, vm.nowMs - vm.centerSinceMs, kScrollPxPerS, kScrollPauseMs);
    ckey = Key().add(vm.center).add(static_cast<uint64_t>(off)).add(vm.hasPrev).add(vm.hasNext).value();
  }
  if (region(kCenter, ckey, kCenterR)) {
    c_.fill(kCenterR, kBg);
    if (vm.centerNumber) {
      const bool mute = vm.center == "MUTE";
      centered(c_, kB96, 186, vm.center, mute ? kWarn : kText);
      const Rect track{60, 214, kW - 120, 12};
      c_.fill(track, kTrack);
      c_.fill(Rect{track.x, track.y, track.w * vm.slider / 100, track.h}, mute ? kDim : kAccent);
    } else {
      const int boxW = kW - 2 * 44;
      const int tw = textWidth(kB40, vm.center);
      Rect box{44, kCenterR.y, boxW, kCenterR.h};
      c_.setClip(intersect(box, kCenterR));
      const int x = tw <= boxW ? 44 + (boxW - tw) / 2 : 44 - off;
      c_.text(kB40, x, 176, vm.center, kText);
      c_.setClip(kCenterR);
      if (vm.hasPrev) chevron(c_, 14, 146, -1, kDim);
      if (vm.hasNext) chevron(c_, kW - 26, 146, +1, kDim);
    }
  }
  if (region(kFooter, Key().add(vm.footerLeft).add(vm.footerRight).value(), kFooterR)) {
    c_.fill(kFooterR, kBar);
    c_.text(kR24, kPad, kFooterR.y + 40, vm.footerLeft, kDim);
    if (!vm.footerRight.empty()) {  // badge: GRA / AKTYWNE
      const int bw = textWidth(kB26, vm.footerRight) + 24;
      const Rect badge{kW - kPad - bw, kFooterR.y + 14, bw, 36};
      c_.fill(badge, kOk);
      c_.text(kB26, badge.x + 12, badge.y + 28, vm.footerRight, kBg);
    }
  }
}

}  // namespace voxone::ui
