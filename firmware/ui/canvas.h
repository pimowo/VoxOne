// Frame canvases of the UI presentations (VOX-GEN2-20): a full frame in memory (COLOR480x320:
// RGB565, 300 KiB in PSRAM on the device; GRAY256x64: 4 bpp in SSD1322 order, 8 KiB) with a clip
// rectangle and a list of dirty rectangles. The backend sends only the dirty rectangles to the
// panel; the host tests hash the whole frame (golden frames) - the same code on both.
// Integer maths only (identical frames on every compiler and ABI).
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "ui/assets.h"

namespace voxone::ui {

struct Rect {
  int x = 0, y = 0, w = 0, h = 0;
  bool empty() const { return w <= 0 || h <= 0; }
};
Rect intersect(const Rect& a, const Rect& b);
Rect unite(const Rect& a, const Rect& b);

struct Rgb {
  uint8_t r, g, b;
};
constexpr uint16_t toRgb565(Rgb c) {
  return static_cast<uint16_t>(((c.r & 0xF8u) << 8) | ((c.g & 0xFCu) << 3) | (c.b >> 3));
}

// Decodes one UTF-8 code point at s[i] and advances i; invalid bytes give U+FFFD.
uint32_t nextCodePoint(const std::string& s, size_t& i);
int textWidth(const assets::Font& f, const std::string& s);
// s cut to maxWidth with "…" at the end when it does not fit.
std::string fitText(const assets::Font& f, const std::string& s, int maxWidth);
// Horizontal marquee offset (UX-SCR-005): 0 during the initial pause, then a smooth move to the
// end, a pause at the end, and again from the start. 0 when the text fits.
int marqueeOffset(int textW, int boxW, uint32_t ageMs, uint32_t pxPerS, uint32_t pauseMs);

class Canvas {
 public:
  Canvas(int w, int h) : w_(w), h_(h), clip_{0, 0, w, h} {}
  virtual ~Canvas() = default;
  int width() const { return w_; }
  int height() const { return h_; }
  void setClip(const Rect& r) { clip_ = intersect(r, Rect{0, 0, w_, h_}); }
  void resetClip() { clip_ = Rect{0, 0, w_, h_}; }
  const Rect& clip() const { return clip_; }

  void markDirty(const Rect& r);
  const std::vector<Rect>& dirty() const { return dirty_; }
  void clearDirty() { dirty_.clear(); }

  // Content hash of the whole frame (FNV-1a 64) for golden tests and the bench console.
  virtual uint64_t hash() const = 0;

 protected:
  int w_, h_;
  Rect clip_;
  std::vector<Rect> dirty_;
};

class Rgb565Canvas final : public Canvas {
 public:
  // buf: w*h pixels owned by the caller (PSRAM on the device).
  Rgb565Canvas(int w, int h, uint16_t* buf) : Canvas(w, h), px_(buf) {}
  uint16_t* pixels() { return px_; }
  const uint16_t* pixels() const { return px_; }

  void fill(const Rect& r, Rgb c);
  // 4 bpp alpha mask (rows of `stride` bytes, high nibble = left pixel) in colour c.
  void mask(int x, int y, int w, int h, const uint8_t* a4, int stride, Rgb c);
  void image(int x, int y, const assets::ColorImage& img);
  // Text with the baseline at y; returns the pen x after the last character.
  int text(const assets::Font& f, int x, int y, const std::string& s, Rgb c);
  uint64_t hash() const override;

 private:
  uint16_t* px_;
};

class Gray4Canvas final : public Canvas {
 public:
  // buf: w*h/2 bytes, two pixels per byte, high nibble = even x (SSD1322 nibble remap).
  Gray4Canvas(int w, int h, uint8_t* buf) : Canvas(w, h), px_(buf) {}
  uint8_t* pixels() { return px_; }
  const uint8_t* pixels() const { return px_; }
  uint8_t get(int x, int y) const;

  void fill(const Rect& r, uint8_t level);
  void mask(int x, int y, int w, int h, const uint8_t* a4, int stride, uint8_t level);
  void image(int x, int y, const assets::GrayImage& img);
  int text(const assets::Font& f, int x, int y, const std::string& s, uint8_t level);
  uint64_t hash() const override;

 private:
  void put(int x, int y, uint8_t level);
  uint8_t* px_;
};

// FNV-1a 64 accumulator for the region content keys of the presentations.
class Key {
 public:
  Key& add(const std::string& s);
  Key& add(uint64_t v);
  uint64_t value() const { return h_; }

 private:
  uint64_t h_ = 1469598103934665603ull;
};

}  // namespace voxone::ui
