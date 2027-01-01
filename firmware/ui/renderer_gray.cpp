// GRAY256x64 presentation (SSD1322, 16 grey levels). Same view model and three-zone rules as the
// colour panel; the PLAYER keeps two vertical VU bars at the right edge (evolution of the GEN1
// Hi-Fi v5 layout, the only GEN1 look confirmed on hardware).
#include <cstdio>

#include "ui/renderers.h"

namespace voxone::ui {

namespace {

using namespace assets;

constexpr int kW = 256, kH = 64;
constexpr uint8_t kBlack = 0, kTrack = 2, kDimmer = 5, kDim = 9, kText = 15;
constexpr int kM = 2;        // left margin (edge columns of the glass)
constexpr int kTextW = 232;  // PLAYER text area left of the VU bars

enum : int { kStatusR, kStationR, kTitleR, kBottomR, kVuLR, kVuRR, kHeader, kCenter, kFooter };

const Rect kStatusRect{0, 0, kTextW, 12};
const Rect kStationRect{0, 12, kTextW, 18};
const Rect kTitleRect{kM, 30, kTextW - kM, 17};
const Rect kBottomRect{0, 48, kTextW, 16};
const Rect kVuLRect{238, 0, 8, kH};
const Rect kVuRRect{248, 0, 8, kH};
const Rect kHeaderRect{0, 0, kW, 12};
const Rect kCenterRect{0, 12, kW, 39};
const Rect kFooterRect{0, 51, kW, 13};
const Rect kOverlayRect{24, 14, kW - 48, 36};

void centered(Gray4Canvas& c, const Font& f, int y, const std::string& s, uint8_t level, int maxW = kW - 8) {
  const std::string t = fitText(f, s, maxW);
  c.text(f, (kW - textWidth(f, t)) / 2, y, t, level);
}

void chevron(Gray4Canvas& c, int x, int y, int dir, uint8_t level) {  // filled triangle 5x10
  for (int i = 0; i < 10; ++i) {
    const int w = 1 + (i < 5 ? i : 9 - i);
    c.fill(Rect{dir < 0 ? x + 5 - w : x, y + i, w, 1}, level);
  }
}

void vuBar(Gray4Canvas& c, const Rect& r, uint8_t level, uint8_t peak) {
  c.fill(r, kTrack);
  const int len = r.h * level / 255;
  for (int i = 0; i < len; ++i) {  // brighter towards full scale
    const int y = r.y + r.h - 1 - i;
    c.fill(Rect{r.x, y, r.w, 1}, static_cast<uint8_t>(7 + 8 * i / r.h));
  }
  if (peak > 0) c.fill(Rect{r.x, r.y + r.h - 2 - (r.h - 2) * peak / 255, r.w, 2}, kText);
}

}  // namespace

bool GrayRenderer::region(int id, uint64_t key, const Rect& r) {
  if (valid_ && keys_[id] == key) return false;
  keys_[id] = key;
  c_.setClip(r);
  c_.markDirty(r);
  ++stats_.regionsDrawn;
  return true;
}

void GrayRenderer::render(const ViewModel& vm) {
  ++stats_.frames;
  if (vm.screen != screen_) valid_ = false;
  if (vm.overlay != overlay_) {
    overlay_ = vm.overlay;
    valid_ = false;
  }
  if (!valid_) {
    ++stats_.fullRedraws;
    c_.resetClip();
    c_.fill(Rect{0, 0, kW, kH}, kBlack);
    c_.markDirty(Rect{0, 0, kW, kH});
  }
  screen_ = vm.screen;
  switch (vm.screen) {
    case Screen::Boot:
    case Screen::Goodbye: boot(vm); break;
    case Screen::Player: player(vm); break;
    case Screen::Standby:
      if (region(kCenter, 1, Rect{0, 0, kW, kH})) c_.fill(Rect{0, 0, kW, kH}, kBlack);
      break;
    case Screen::NetSetup: netSetup(vm); break;
    default: threeZone(vm); break;
  }
  c_.resetClip();
  valid_ = true;
}

// NET_SETUP (M4e) on 256x64: AP name, password, address, state; nothing scrolls.
void GrayRenderer::netSetup(const ViewModel& vm) {
  if (!region(kCenter, Key().add(vm.apSsid).add(vm.apPassword).add(vm.portalUrl).add(vm.state).value(),
              Rect{0, 0, kW, kH})) {
    return;
  }
  c_.fill(Rect{0, 0, kW, kH}, kBlack);
  const int w = kW - 2 * kM;
  c_.text(kR13, kM, 12, fitText(kR13, "WI-FI: " + vm.apSsid, w), kText);
  // B16 when it fits; wide letters (label + password up to 289 px in B16) drop to R13 (<= 230 px).
  const std::string pw = "HASŁO: " + vm.apPassword;
  const Font& pf = textWidth(kB16, pw) <= w ? kB16 : kR13;
  c_.text(pf, kM, 29, fitText(pf, pw, w), kText);
  c_.text(kR13, kM, 45, fitText(kR13, vm.portalUrl, w), kDim);
  c_.text(kR10, kM, 61, fitText(kR10, vm.state, w), vm.tone == ViewModel::Tone::Error ? kText : kDim);
}

void GrayRenderer::boot(const ViewModel& vm) {
  if (!region(kCenter, Key().add(vm.center).add(vm.demo).value(), Rect{0, 0, kW, kH})) return;
  c_.fill(Rect{0, 0, kW, kH}, kBlack);
  const GrayImage& logo = kLogoGray;
  if (vm.screen == Screen::Goodbye) {
    c_.image((kW - logo.w) / 2, 0, logo);
    centered(c_, kR10, 62, vm.center, kDim);
  } else {
    c_.image((kW - logo.w) / 2, vm.demo ? 0 : (kH - logo.h) / 2, logo);
    if (vm.demo) centered(c_, kR10, 63, "TEST WYŚWIETLACZA — dane syntetyczne", kDim);
  }
}

void GrayRenderer::player(const ViewModel& vm) {
  bool drew = false;
  char vol[16];
  std::snprintf(vol, sizeof(vol), "%u%%", static_cast<unsigned>(vm.volume));
  const std::string level = vm.line ? "LINE" : vm.muted ? "MUTE" : vol;
  if (region(kStatusR, Key().add(vm.sourceShort).add(vm.state).add(level).add(vm.demo).add(vm.network).value(),
             kStatusRect)) {
    drew = true;
    c_.fill(kStatusRect, kBlack);
    int x = kM;
    if (vm.demo) {  // synthetic feed marker (M0 display tester)
      const int w = textWidth(kR10, "TEST") + 4;
      c_.fill(Rect{kM, 0, w, 11}, kText);
      c_.text(kR10, kM + 2, 9, "TEST", kBlack);
      x = kM + w + 4;
    }
    x = c_.text(kR10, x, 9, vm.sourceShort, kDim) + 6;
    const int lw = textWidth(kR10, level);
    const std::string st = vm.network ? vm.state : vm.state + " · brak Wi-Fi";
    c_.text(kR10, x, 9, fitText(kR10, st, kTextW - x - lw - 6), vm.tone == ViewModel::Tone::Error ? kText : kDim);
    c_.text(kR10, kTextW - lw, 9, level, vm.muted ? kText : kDim);
  }
  if (region(kStationR, Key().add(vm.station).add(vm.placeholder).value(), kStationRect)) {
    drew = true;
    c_.fill(kStationRect, kBlack);
    if (vm.station.empty()) {
      c_.text(kB16, kM, 27, vm.placeholder, kDimmer);
    } else {
      c_.text(kB16, kM, 27, fitText(kB16, vm.station, kTextW - kM), kText);
    }
  }
  const int tw = textWidth(kR13, vm.title);
  const int off = marqueeOffset(tw, kTitleRect.w, vm.nowMs - vm.titleSinceMs, kScrollPxPerS, kScrollPauseMs);
  if (region(kTitleR, Key().add(vm.title).add(static_cast<uint64_t>(off)).value(), kTitleRect)) {
    drew = true;
    c_.fill(kTitleRect, kBlack);
    c_.text(kR13, kM - off, 43, vm.title, kText);
  }
  if (region(kBottomR, Key().add(vm.artist).add(vm.format).add(vm.setupCode).value(), kBottomRect)) {
    drew = true;
    c_.fill(kBottomRect, kBlack);
    if (!vm.setupCode.empty()) {  // first configuration: the code replaces artist / format
      const std::string t = "SETUP " + vm.setupCode;
      const int w = textWidth(kR10, t) + 6;
      c_.fill(Rect{kM, 50, w, 13}, kText);
      c_.text(kR10, kM + 3, 60, t, kBlack);
    } else {
      const int fw = textWidth(kR10, vm.format);
      c_.text(kR10, kM, 60, fitText(kR10, vm.artist, kTextW - kM - fw - 8), kDim);
      c_.text(kR10, kTextW - fw, 60, vm.format, kDimmer);
    }
  }
  if (region(kVuLR, Key().add(vm.vu.left).add(vm.vu.peakLeft).value(), kVuLRect)) {
    drew = true;
    vuBar(c_, kVuLRect, vm.vu.left, vm.vu.peakLeft);
  }
  if (region(kVuRR, Key().add(vm.vu.right).add(vm.vu.peakRight).value(), kVuRRect)) {
    drew = true;
    vuBar(c_, kVuRRect, vm.vu.right, vm.vu.peakRight);
  }
  if (!vm.overlay.empty() && drew) overlay(vm);
}

void GrayRenderer::overlay(const ViewModel& vm) {
  c_.setClip(kOverlayRect);
  c_.markDirty(kOverlayRect);
  c_.fill(kOverlayRect, kDim);
  c_.fill(Rect{kOverlayRect.x + 1, kOverlayRect.y + 1, kOverlayRect.w - 2, kOverlayRect.h - 2}, kBlack);
  centered(c_, kB16, kOverlayRect.y + 24, vm.overlay, kText, kOverlayRect.w - 8);
}

void GrayRenderer::threeZone(const ViewModel& vm) {
  if (region(kHeader, Key().add(vm.header).add(vm.demo).value(), kHeaderRect)) {
    c_.fill(kHeaderRect, kBlack);
    centered(c_, kR10, 9, vm.header, kDim);
    if (vm.demo) {  // synthetic feed marker on every screen (M0 display tester)
      const int w = textWidth(kR10, "TEST") + 4;
      c_.fill(Rect{kM, 0, w, 11}, kText);
      c_.text(kR10, kM + 2, 9, "TEST", kBlack);
    }
  }
  uint64_t ckey;
  int off = 0;
  const int boxX = 14, boxW = kW - 28;
  if (vm.centerNumber) {
    ckey = Key().add(vm.center).add(vm.slider).value();
  } else {
    off = marqueeOffset(textWidth(kB24, vm.center), boxW, vm.nowMs - vm.centerSinceMs, kScrollPxPerS, kScrollPauseMs);
    ckey = Key().add(vm.center).add(static_cast<uint64_t>(off)).add(vm.hasPrev).add(vm.hasNext).value();
  }
  if (region(kCenter, ckey, kCenterRect)) {
    c_.fill(kCenterRect, kBlack);
    if (vm.centerNumber) {
      const bool mute = vm.center == "MUTE";
      centered(c_, kB34, 44, vm.center, kText);
      const Rect track{48, 48, kW - 96, 2};
      c_.fill(track, kTrack);
      if (!mute) c_.fill(Rect{track.x, track.y, track.w * vm.slider / 100, track.h}, kDim);
    } else {
      const int tw = textWidth(kB24, vm.center);
      c_.setClip(Rect{boxX, kCenterRect.y, boxW, kCenterRect.h});
      c_.text(kB24, tw <= boxW ? boxX + (boxW - tw) / 2 : boxX - off, 40, vm.center, kText);
      c_.setClip(kCenterRect);
      if (vm.hasPrev) chevron(c_, 2, 27, -1, kDim);
      if (vm.hasNext) chevron(c_, kW - 7, 27, +1, kDim);
    }
  }
  if (region(kFooter, Key().add(vm.footerLeft).add(vm.footerRight).value(), kFooterRect)) {
    c_.fill(kFooterRect, kBlack);
    c_.text(kR10, kM, 62, vm.footerLeft, kDim);
    if (!vm.footerRight.empty()) {
      const int bw = textWidth(kR10, vm.footerRight) + 6;
      c_.fill(Rect{kW - bw, kFooterRect.y + 1, bw, 12}, kText);
      c_.text(kR10, kW - bw + 3, 62, vm.footerRight, kBlack);
    }
  }
}

}  // namespace voxone::ui
