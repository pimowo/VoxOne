// COLOR480x320 presentation (ST7796S, L0). Dark, readable, an evolution of the GEN1 TFT layout
// (station band on top, title lines, VU, status bar at the bottom), not a copy of it.
#include <algorithm>
#include <cstdio>
#include <cstring>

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

// The PLAYER panel outside the regions above (test: a full redraw over garbage = a fresh one).
const Rect kPlayerGaps[] = {
    {0, 40, kW, 6},  {0, 90, kW, 4},    {0, 128, kW, 2},   {0, 130, kPad, 42}, {kW - kPad, 130, kPad, 42},
    {0, 172, kW, 18}, {44, 190, 420, 4}, {44, 218, 420, 10}, {44, 252, 420, 4}, {kW - kPad, 190, kPad, 66},
};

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

// VU colour of column x of a bar w wide: brand gradient, amber and red near full scale.
Rgb vuColor(int x, int w) {
  const int pos = x * 100 / w;
  return pos < 78 ? mix(kAccent2, kAccent, pos, 78) : pos < 90 ? kWarn : kErr;
}

constexpr int kStripMargin = 16;   // room for glyphs reaching left of the pen / right of the advance
constexpr int kStripMaxW = 4096;   // wider titles are drawn directly (no strip)

// Centre text band of the three-zone screens: rows that can hold kB40 ink around its baseline.
// M5c: the marquees move at most every 50 ms (20 steps/s; UI_CORE: scroll 20-30 FPS). Each step
// resends the whole text band (on L0 every byte is read from the PSRAM frame), so the step rate,
// not the speed, sets the cost; the VU keeps the 30 FPS frame rate.
constexpr uint32_t kScrollStepMs = 50;
inline uint32_t scrollAge(uint32_t ageMs) { return ageMs / kScrollStepMs * kScrollStepMs; }

constexpr int kCenterBaseline = 176;
constexpr int kCenterBoxX = 44;
constexpr int kCenterBoxW = kW - 2 * 44;
const Rect kCenterBandR{kCenterBoxX, kCenterBaseline - 38 - 6, kCenterBoxW, 38 + 10 + 12};

}  // namespace

void TextStrip::reset() {
  px_.clear();
  px_.shrink_to_fit();
  text_.clear();
  font_ = nullptr;
  w_ = 0;
}

bool TextStrip::prepare(const Font& f, const std::string& text, int boxW, int h, int baseline, Rgb fg, Rgb bg) {
  const uint16_t fg565 = toRgb565(fg), bg565 = toRgb565(bg);
  if (w_ > 0 && font_ == &f && text == text_ && boxW == boxW_ && h == h_ && fg565 == fg_ && bg565 == bg_) return true;
  const int tw = voxone::ui::textWidth(f, text);
  const int w = std::max(tw, boxW) + 2 * kStripMargin;  // the window never leaves the strip
  text_ = text;
  font_ = &f;
  fg_ = fg565;
  bg_ = bg565;
  boxW_ = boxW;
  h_ = h;
  textW_ = tw;
  if (w > kStripMaxW) {
    px_.clear();
    px_.shrink_to_fit();
    w_ = 0;
    return false;
  }
  px_.assign(static_cast<size_t>(w) * h, bg565);
  Rgb565Canvas sc(w, h, px_.data());
  sc.text(f, kStripMargin, baseline, text, fg);
  w_ = w;
  inkTop_ = 0;
  int last = -1;
  for (int y = 0; y < h; ++y) {
    const uint16_t* row = px_.data() + static_cast<size_t>(y) * w;
    if (std::any_of(row, row + w, [bg565](uint16_t p) { return p != bg565; })) {
      if (last < 0) inkTop_ = y;
      last = y;
    }
  }
  inkRows_ = last < 0 ? 0 : last - inkTop_ + 1;
  return true;
}

Rect TextStrip::blit(Rgb565Canvas& c, int x, int y, int off, bool allRows) const {
  if (w_ == 0) return Rect{};
  off = std::max(0, std::min(off, w_ - 2 * kStripMargin - boxW_ + kStripMargin));
  const int y0 = allRows ? 0 : inkTop_;
  const int rows = allRows ? h_ : inkRows_;
  const int stride = c.width();
  // Frame column x of the box shows strip column x + off + margin (the pen sits at the margin).
  for (int r = y0; r < y0 + rows; ++r) {
    std::memcpy(c.pixels() + static_cast<size_t>(y + r) * stride + x,
                px_.data() + static_cast<size_t>(r) * w_ + off + kStripMargin, static_cast<size_t>(boxW_) * 2);
  }
  if (rows <= 0) return Rect{};
  const Rect d{x, y + y0, boxW_, rows};
  c.markDirty(d);
  return d;
}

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
    // Every region fills itself first; only the gaps between the PLAYER regions are filled here
    // (M5c: no second 300 KiB fill of the PSRAM frame, ~9.5 ms on L0).
    if (vm.screen == Screen::Player) {
      for (const Rect& g : kPlayerGaps) c_.fill(g, kBg);
    }
    c_.markDirty(Rect{0, 0, kW, kH});
  }
  screen_ = vm.screen;
  switch (vm.screen) {
    case Screen::Boot:
    case Screen::Goodbye: boot(vm); break;
    case Screen::Player: player(vm); break;
    case Screen::Standby:  // all black: no stale image when the panel comes back (UX-PWR-001)
      if (region(kCenter, 1, Rect{0, 0, kW, kH})) c_.fill(Rect{0, 0, kW, kH}, Rgb{0, 0, 0});
      break;
    case Screen::NetSetup: netSetup(vm); break;
    default: threeZone(vm); break;
  }
  c_.resetClip();
  valid_ = true;
}

// NET_SETUP (M4e): a system screen, nothing scrolls. The password is drawn large in groups of
// four; every line is fitted to the width (an AP name or password never leaves the panel).
void ColorRenderer::netSetup(const ViewModel& vm) {
  if (region(kHeader, Key().add(vm.header).value(), Rect{0, 0, kW, 52})) {
    c_.fill(Rect{0, 0, kW, 52}, kBar);
    centered(c_, kB26, 36, vm.header, kAccent);
  }
  const Rect mid{0, 52, kW, 228};
  if (region(kCenter, Key().add(vm.apSsid).add(vm.apPassword).add(vm.portalUrl).value(), mid)) {
    c_.fill(mid, kBg);
    const int w = kW - 2 * kPad;
    c_.text(kR18, kPad, 80, "1. Połącz telefon z siecią Wi-Fi:", kDim);
    c_.text(kB30, kPad, 116, fitText(kB30, vm.apSsid.empty() ? std::string("uruchamianie…") : vm.apSsid, w), kText);
    c_.text(kR18, kPad, 146, "Hasło (bez spacji):", kDim);
    // B40 when it fits; a password of wide letters (up to 532 px in B40) drops to B30 (<= 392 px).
    const std::string pw = vm.apPassword.empty() ? std::string("—") : vm.apPassword;
    const Font& pf = textWidth(kB40, pw) <= w ? kB40 : kB30;
    c_.text(pf, kPad, 190, fitText(pf, pw, w), kWarn);
    c_.text(kR18, kPad, 226, "2. Otwórz w przeglądarce:", kDim);
    c_.text(kB26, kPad, 262, fitText(kB26, vm.portalUrl, w), kText);
  }
  if (region(kStatus, Key().add(vm.state).add(static_cast<uint64_t>(vm.tone)).value(), kStatusR)) {
    c_.fill(kStatusR, kBar);
    const Rgb tc = toneColor(vm.tone);
    c_.fill(Rect{kPad, kStatusR.y + 15, 10, 10}, tc);
    c_.text(kR18, kPad + 18, kStatusR.y + 26, fitText(kR18, vm.state, kW - 2 * kPad - 18), tc);
  }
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
  if (region(kStation, Key().add(vm.station).add(vm.placeholder).value(), kStationR)) {
    drew = true;
    c_.fill(kStationR, kBg);
    if (vm.station.empty()) {
      c_.text(kB30, kPad, kStationR.y + 32, vm.placeholder, kDim);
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
  if (title(vm)) drew = true;
  if (region(kVuLabels, 1, kVuLabelR)) {
    c_.fill(kVuLabelR, kBg);
    c_.text(kR18, kPad, kVuLR.y + 19, "L", kDim);
    c_.text(kR18, kPad, kVuRR.y + 19, "P", kDim);
  }
  if (vuBar(0, kVuLR, vm.vu.left, vm.vu.peakLeft)) drew = true;
  if (vuBar(1, kVuRR, vm.vu.right, vm.vu.peakRight)) drew = true;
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

bool ColorRenderer::vuBar(int bar, const Rect& r, uint8_t level, uint8_t peak) {
  if (static_cast<int>(vuGrad_.size()) != r.w) {
    vuGrad_.resize(static_cast<size_t>(r.w));
    for (int x = 0; x < r.w; ++x) vuGrad_[static_cast<size_t>(x)] = toRgb565(vuColor(x, r.w));
  }
  const bool full = !valid_ || !vuDrawn_[bar];
  if (!full && vuLevel_[bar] == level && vuPeak_[bar] == peak) return false;
  const uint16_t track = toRgb565(kTrack);
  const uint16_t white = toRgb565(kText);
  const int len = r.w * level / 255;
  const int px = peak > 0 ? (r.w - 3) * peak / 255 : -1000;
  const int stride = c_.width();
  uint16_t* base = c_.pixels() + static_cast<size_t>(r.y) * stride + r.x;
  // Column colour exactly as a full redraw: track, gradient up to the level, peak mark on top.
  auto draw = [&](int x0, int x1) {
    x0 = std::max(x0, 0);
    x1 = std::min(x1, r.w);
    if (x0 >= x1) return;
    for (int x = x0; x < x1; ++x) {
      const uint16_t v = x >= px && x < px + 3 ? white : x < len ? vuGrad_[static_cast<size_t>(x)] : track;
      uint16_t* p = base + x;
      for (int y = 0; y < r.h; ++y, p += stride) *p = v;
    }
    c_.markDirty(Rect{r.x + x0, r.y, x1 - x0, r.h});
  };
  if (full) {
    draw(0, r.w);
  } else {
    const int oldLen = r.w * vuLevel_[bar] / 255;
    const int oldPx = vuPeak_[bar] > 0 ? (r.w - 3) * vuPeak_[bar] / 255 : -1000;
    struct Span {
      int a, b;
    };
    Span span[3] = {{std::min(len, oldLen), std::max(len, oldLen)}, {oldPx, oldPx + 3}, {px, px + 3}};
    std::sort(std::begin(span), std::end(span), [](const Span& l, const Span& r) { return l.a < r.a; });
    Span cur = span[0];
    for (int i = 1; i < 3; ++i) {
      if (span[i].a <= cur.b) {
        cur.b = std::max(cur.b, span[i].b);
      } else {
        draw(cur.a, cur.b);
        cur = span[i];
      }
    }
    draw(cur.a, cur.b);
  }
  vuDrawn_[bar] = true;
  vuLevel_[bar] = level;
  vuPeak_[bar] = peak;
  ++stats_.regionsDrawn;
  return true;
}

bool ColorRenderer::title(const ViewModel& vm) {
  const Rect& r = kTitleR;
  const bool changed = !valid_ || !titleDrawn_ || vm.title != titleText_;
  const int tw = changed ? textWidth(kR28, vm.title) : titleTextW_;
  const int off = marqueeOffset(tw, r.w, scrollAge(vm.nowMs - vm.titleSinceMs), vm.scrollPxPerS, vm.scrollPauseMs);
  if (!changed && off == titleOff_) return false;
  ++stats_.regionsDrawn;
  if (changed) {
    titleText_ = vm.title;
    titleTextW_ = tw;
    titleDrawn_ = true;
    titleStrip_.prepare(kR28, vm.title, r.w, r.h, 30, kText, kBg);
  }
  titleOff_ = off;
  if (!titleStrip_.valid()) {  // very long title: drawn directly at the offset
    c_.setClip(r);
    c_.markDirty(r);
    c_.fill(r, kBg);
    c_.text(kR28, r.x - off, r.y + 30, vm.title, kText);
    c_.resetClip();
    return true;
  }
  titleStrip_.blit(c_, r.x, r.y, off, changed);
  return true;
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
  // Centre: the key holds the content, not the marquee offset; a scroll step of a long centre text
  // copies only the ink rows of its band from a strip (M5c) instead of redrawing the 480x192 zone.
  uint64_t ckey;
  int off = 0;
  bool scrolls = false;
  if (vm.centerNumber) {
    ckey = Key().add(vm.center).add(vm.slider).value();
  } else {
    const int tw = textWidth(kB40, vm.center);
    scrolls = tw > kCenterBoxW;
    off = marqueeOffset(tw, kCenterBoxW, scrollAge(vm.nowMs - vm.centerSinceMs), vm.scrollPxPerS, vm.scrollPauseMs);
    ckey = Key().add(vm.center).add(vm.hasPrev).add(vm.hasNext).value();
  }
  if (region(kCenter, ckey, kCenterR)) {
    c_.fill(kCenterR, kBg);
    if (vm.centerNumber) {
      const bool mute = vm.center == "MUTE";
      centered(c_, kB96, 186, vm.center, mute ? kWarn : kText);
      const Rect track{60, 214, kW - 120, 12};
      c_.fill(track, kTrack);
      c_.fill(Rect{track.x, track.y, track.w * vm.slider / 100, track.h}, mute ? kDim : kAccent);
      centerStrip_.reset();
    } else {  // the strip is made at the first scroll step (a list move does not pay for it)
      const int tw = textWidth(kB40, vm.center);
      c_.setClip(Rect{kCenterBoxX, kCenterR.y, kCenterBoxW, kCenterR.h});
      const int x = tw <= kCenterBoxW ? kCenterBoxX + (kCenterBoxW - tw) / 2 : kCenterBoxX - off;
      c_.text(kB40, x, kCenterBaseline, vm.center, kText);
      centerStrip_.reset();
      centerOff_ = off;
    }
    c_.setClip(kCenterR);
    if (!vm.centerNumber && vm.hasPrev) chevron(c_, 14, 146, -1, kDim);
    if (!vm.centerNumber && vm.hasNext) chevron(c_, kW - 26, 146, +1, kDim);
  } else if (scrolls && off != centerOff_) {
    if (centerStrip_.prepare(kB40, vm.center, kCenterBoxW, kCenterBandR.h, kCenterBaseline - kCenterBandR.y, kText,
                             kBg)) {
      centerStrip_.blit(c_, kCenterBandR.x, kCenterBandR.y, off, false);
    } else {  // too wide for a strip: the text band only, drawn directly
      c_.setClip(kCenterBandR);
      c_.markDirty(kCenterBandR);
      c_.fill(kCenterBandR, kBg);
      c_.text(kB40, kCenterBoxX - off, kCenterBaseline, vm.center, kText);
    }
    centerOff_ = off;
    ++stats_.regionsDrawn;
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
