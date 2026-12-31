#include "ui/canvas.h"

#include <algorithm>

namespace voxone::ui {

namespace assets {
const Glyph* findGlyph(const Font& f, uint32_t code) {
  size_t lo = 0, hi = f.count;
  while (lo < hi) {
    const size_t mid = (lo + hi) / 2;
    if (f.glyphs[mid].code < code) {
      lo = mid + 1;
    } else {
      hi = mid;
    }
  }
  return lo < f.count && f.glyphs[lo].code == code ? &f.glyphs[lo] : nullptr;
}
}  // namespace assets

Rect intersect(const Rect& a, const Rect& b) {
  const int x0 = std::max(a.x, b.x), y0 = std::max(a.y, b.y);
  const int x1 = std::min(a.x + a.w, b.x + b.w), y1 = std::min(a.y + a.h, b.y + b.h);
  return x1 > x0 && y1 > y0 ? Rect{x0, y0, x1 - x0, y1 - y0} : Rect{};
}

Rect unite(const Rect& a, const Rect& b) {
  if (a.empty()) return b;
  if (b.empty()) return a;
  const int x0 = std::min(a.x, b.x), y0 = std::min(a.y, b.y);
  const int x1 = std::max(a.x + a.w, b.x + b.w), y1 = std::max(a.y + a.h, b.y + b.h);
  return Rect{x0, y0, x1 - x0, y1 - y0};
}

uint32_t nextCodePoint(const std::string& s, size_t& i) {
  const auto b = [&s](size_t k) { return static_cast<uint8_t>(s[k]); };
  const uint8_t c = b(i);
  int n = c < 0x80 ? 0 : (c & 0xE0) == 0xC0 ? 1 : (c & 0xF0) == 0xE0 ? 2 : (c & 0xF8) == 0xF0 ? 3 : -1;
  if (n < 0 || i + n >= s.size() + (n == 0 ? 1 : 0)) {
    ++i;
    return 0xFFFD;
  }
  uint32_t cp = n == 0 ? c : n == 1 ? (c & 0x1F) : n == 2 ? (c & 0x0F) : (c & 0x07);
  for (int k = 1; k <= n; ++k) {
    if (i + k >= s.size() || (b(i + k) & 0xC0) != 0x80) {
      ++i;
      return 0xFFFD;
    }
    cp = (cp << 6) | (b(i + k) & 0x3F);
  }
  i += n + 1;
  return cp;
}

namespace {

const assets::Glyph* glyphOrFallback(const assets::Font& f, uint32_t cp) {
  const assets::Glyph* g = assets::findGlyph(f, cp);
  return g != nullptr ? g : assets::findGlyph(f, '?');
}

template <typename Draw>
int forEachGlyph(const assets::Font& f, int x, const std::string& s, Draw draw) {
  for (size_t i = 0; i < s.size();) {
    const assets::Glyph* g = glyphOrFallback(f, nextCodePoint(s, i));
    if (g == nullptr) continue;
    draw(*g, x);
    x += g->advance;
  }
  return x;
}

}  // namespace

int textWidth(const assets::Font& f, const std::string& s) {
  return forEachGlyph(f, 0, s, [](const assets::Glyph&, int) {});
}

std::string fitText(const assets::Font& f, const std::string& s, int maxWidth) {
  if (textWidth(f, s) <= maxWidth) return s;
  static const std::string kEllipsis = "…";
  const int limit = maxWidth - textWidth(f, kEllipsis);
  int w = 0;
  size_t cut = 0;
  for (size_t i = 0; i < s.size();) {
    const size_t start = i;
    const assets::Glyph* g = glyphOrFallback(f, nextCodePoint(s, i));
    const int adv = g ? g->advance : 0;
    if (w + adv > limit) break;
    w += adv;
    cut = i;
    (void)start;
  }
  std::string out = s.substr(0, cut);
  while (!out.empty() && out.back() == ' ') out.pop_back();
  return out + kEllipsis;
}

int marqueeOffset(int textW, int boxW, uint32_t ageMs, uint32_t pxPerS, uint32_t pauseMs) {
  if (textW <= boxW || pxPerS == 0) return 0;
  const uint32_t travel = static_cast<uint32_t>(textW - boxW);
  const uint32_t moveMs = travel * 1000u / pxPerS;
  const uint32_t cycle = pauseMs + moveMs + pauseMs;
  const uint32_t t = ageMs % cycle;
  if (t < pauseMs) return 0;
  if (t < pauseMs + moveMs) return static_cast<int>(static_cast<uint64_t>(t - pauseMs) * pxPerS / 1000u);
  return static_cast<int>(travel);
}

void Canvas::markDirty(const Rect& r) {
  const Rect c = intersect(r, Rect{0, 0, w_, h_});
  if (c.empty()) return;
  for (Rect& d : dirty_) {  // merge overlapping rectangles (few regions per frame)
    if (!intersect(d, c).empty()) {
      d = unite(d, c);
      return;
    }
  }
  dirty_.push_back(c);
}

Key& Key::add(const std::string& s) {
  for (unsigned char c : s) {
    h_ ^= c;
    h_ *= 1099511628211ull;
  }
  h_ ^= 0xFF;
  h_ *= 1099511628211ull;
  return *this;
}

Key& Key::add(uint64_t v) {
  for (int i = 0; i < 8; ++i) {
    h_ ^= (v >> (8 * i)) & 0xFF;
    h_ *= 1099511628211ull;
  }
  return *this;
}

// ---------------------------------------------------------------- RGB565

namespace {
inline uint16_t blend565(uint16_t bg, Rgb fg, unsigned a /*0..15*/) {
  if (a == 0) return bg;
  if (a >= 15) return toRgb565(fg);
  const unsigned br = ((bg >> 11) & 0x1F) * 255 / 31, bgg = ((bg >> 5) & 0x3F) * 255 / 63, bb = (bg & 0x1F) * 255 / 31;
  const Rgb o{static_cast<uint8_t>(br + (static_cast<int>(fg.r) - static_cast<int>(br)) * static_cast<int>(a) / 15),
              static_cast<uint8_t>(bgg + (static_cast<int>(fg.g) - static_cast<int>(bgg)) * static_cast<int>(a) / 15),
              static_cast<uint8_t>(bb + (static_cast<int>(fg.b) - static_cast<int>(bb)) * static_cast<int>(a) / 15)};
  return toRgb565(o);
}
inline unsigned nibble(const uint8_t* row, int x) { return (x & 1) ? (row[x >> 1] & 0x0F) : (row[x >> 1] >> 4); }
}  // namespace

void Rgb565Canvas::fill(const Rect& r, Rgb c) {
  const Rect a = intersect(r, clip_);
  if (a.empty()) return;
  const uint16_t v = toRgb565(c);
  const uint32_t v2 = (static_cast<uint32_t>(v) << 16) | v;
  for (int y = a.y; y < a.y + a.h; ++y) {
    uint16_t* d = px_ + y * w_ + a.x;
    int n = a.w;
    // 32-bit stores for the aligned middle (M5c: half the stores into the PSRAM frame on L0).
    if ((reinterpret_cast<uintptr_t>(d) & 2u) != 0 && n > 0) {
      *d++ = v;
      --n;
    }
    if ((reinterpret_cast<uintptr_t>(d) & 3u) == 0) {
      uint32_t* d32 = reinterpret_cast<uint32_t*>(d);
      std::fill_n(d32, n / 2, v2);
      d += (n / 2) * 2;
      n &= 1;
    }
    std::fill_n(d, n, v);
  }
}

// Text is drawn mostly on one background colour: the blend of (background, alpha) is kept for
// the last background seen (M5c), so a glyph costs one table lookup per pixel instead of the
// colour conversions and divisions of blend565. Same arithmetic, identical pixels.
void Rgb565Canvas::mask(int x, int y, int w, int h, const uint8_t* a4, int stride, Rgb c) {
  const Rect a = intersect(Rect{x, y, w, h}, clip_);
  const uint16_t full = toRgb565(c);
  uint16_t cacheBg = 0;
  uint16_t table[16];
  uint32_t known = 0;  // bit al: table[al] holds blend565(cacheBg, c, al)
  for (int yy = a.y; yy < a.y + a.h; ++yy) {
    const uint8_t* row = a4 + (yy - y) * stride;
    uint16_t* dst = px_ + yy * w_;
    for (int xx = a.x; xx < a.x + a.w; ++xx) {
      const unsigned al = nibble(row, xx - x);
      if (al == 0) continue;
      if (al >= 15) {
        dst[xx] = full;
        continue;
      }
      const uint16_t bg = dst[xx];
      if (bg != cacheBg) {
        cacheBg = bg;
        known = 0;
      }
      if ((known & (1u << al)) == 0) {
        table[al] = blend565(bg, c, al);
        known |= 1u << al;
      }
      dst[xx] = table[al];
    }
  }
}

void Rgb565Canvas::image(int x, int y, const assets::ColorImage& img) {
  const Rect a = intersect(Rect{x, y, img.w, img.h}, clip_);
  const int stride = (img.w + 1) / 2;
  for (int yy = a.y; yy < a.y + a.h; ++yy) {
    const uint8_t* arow = img.alpha + (yy - y) * stride;
    const uint16_t* srow = img.rgb565 + (yy - y) * img.w;
    uint16_t* dst = px_ + yy * w_;
    for (int xx = a.x; xx < a.x + a.w; ++xx) {
      const unsigned al = nibble(arow, xx - x);
      if (al == 0) continue;
      const uint16_t s = srow[xx - x];
      const Rgb fg{static_cast<uint8_t>(((s >> 11) & 0x1F) * 255 / 31), static_cast<uint8_t>(((s >> 5) & 0x3F) * 255 / 63),
                   static_cast<uint8_t>((s & 0x1F) * 255 / 31)};
      dst[xx] = blend565(dst[xx], fg, al);
    }
  }
}

int Rgb565Canvas::text(const assets::Font& f, int x, int y, const std::string& s, Rgb c) {
  return forEachGlyph(f, x, s, [&](const assets::Glyph& g, int px) {
    if (g.w) mask(px + g.xoff, y + g.yoff, g.w, g.h, f.bits + g.offset, (g.w + 1) / 2, c);
  });
}

uint64_t Rgb565Canvas::hash() const {
  Key k;
  for (int i = 0; i < w_ * h_; ++i) k.add(static_cast<uint64_t>(px_[i]));
  return k.value();
}

// ---------------------------------------------------------------- GRAY 4 bpp

uint8_t Gray4Canvas::get(int x, int y) const {
  const uint8_t b = px_[(y * w_ + x) >> 1];
  return (x & 1) ? (b & 0x0F) : (b >> 4);
}

void Gray4Canvas::put(int x, int y, uint8_t level) {
  uint8_t& b = px_[(y * w_ + x) >> 1];
  b = (x & 1) ? static_cast<uint8_t>((b & 0xF0) | (level & 0x0F)) : static_cast<uint8_t>((b & 0x0F) | (level << 4));
}

void Gray4Canvas::fill(const Rect& r, uint8_t level) {
  const Rect a = intersect(r, clip_);
  for (int y = a.y; y < a.y + a.h; ++y) {
    for (int x = a.x; x < a.x + a.w; ++x) put(x, y, level);
  }
}

void Gray4Canvas::mask(int x, int y, int w, int h, const uint8_t* a4, int stride, uint8_t level) {
  const Rect a = intersect(Rect{x, y, w, h}, clip_);
  for (int yy = a.y; yy < a.y + a.h; ++yy) {
    const uint8_t* row = a4 + (yy - y) * stride;
    for (int xx = a.x; xx < a.x + a.w; ++xx) {
      const unsigned al = nibble(row, xx - x);
      if (!al) continue;
      const int bg = get(xx, yy);
      put(xx, yy, static_cast<uint8_t>(bg + (static_cast<int>(level) - bg) * static_cast<int>(al) / 15));
    }
  }
}

void Gray4Canvas::image(int x, int y, const assets::GrayImage& img) {
  const Rect a = intersect(Rect{x, y, img.w, img.h}, clip_);
  const int stride = (img.w + 1) / 2;
  for (int yy = a.y; yy < a.y + a.h; ++yy) {
    const uint8_t* row = img.gray + (yy - y) * stride;
    for (int xx = a.x; xx < a.x + a.w; ++xx) {
      const unsigned v = nibble(row, xx - x);
      if (v) put(xx, yy, static_cast<uint8_t>(std::max<unsigned>(v, get(xx, yy))));
    }
  }
}

int Gray4Canvas::text(const assets::Font& f, int x, int y, const std::string& s, uint8_t level) {
  return forEachGlyph(f, x, s, [&](const assets::Glyph& g, int px) {
    if (g.w) mask(px + g.xoff, y + g.yoff, g.w, g.h, f.bits + g.offset, (g.w + 1) / 2, level);
  });
}

uint64_t Gray4Canvas::hash() const {
  Key k;
  for (int i = 0; i < w_ * h_ / 2; ++i) k.add(static_cast<uint64_t>(px_[i]));
  return k.value();
}

}  // namespace voxone::ui
