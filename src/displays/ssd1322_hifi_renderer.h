#ifndef VOXONE_SSD1322_HIFI_RENDERER_H
#define VOXONE_SSD1322_HIFI_RENDERER_H

#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "../core/player_display_view.h"

namespace voxone {
namespace ssd1322_hifi {

constexpr uint16_t kWidth = 256;
constexpr uint16_t kHeight = 64;
constexpr uint16_t kTopHeight = 11;
constexpr uint16_t kTextWidth = 205;
constexpr uint16_t kVuLeft = 208;
constexpr uint16_t kVuRight = 220;
constexpr uint16_t kVuTop = 12;
constexpr uint16_t kVuWidth = 10;
constexpr uint16_t kVuHeight = 52;
constexpr uint16_t kTransportLeft = 232;
constexpr uint16_t kTransportTop = 12;
constexpr uint16_t kTransportWidth = 24;
constexpr uint16_t kTransportHeight = 34;
constexpr uint16_t kBitrateLeft = 0;
constexpr uint16_t kBitrateTop = 47;
constexpr uint16_t kBitrateWidth = 44;
constexpr uint16_t kBitrateHeight = 17;
constexpr uint8_t kVuSegments = 8;

static_assert(kTextWidth < kVuLeft, "SSD1322 text must not overlap VU");
static_assert(kVuRight + kVuWidth <= kTransportLeft,
              "SSD1322 VU must not overlap transport");
static_assert(kTransportLeft + kTransportWidth == kWidth,
              "SSD1322 transport must end at framebuffer edge");
static_assert(kVuTop + kVuHeight == kHeight,
              "SSD1322 VU must fit framebuffer height");
static_assert(kBitrateTop + kBitrateHeight == kHeight,
              "SSD1322 bitrate must fit framebuffer height");

struct Palette {
  uint16_t background = 0;
  uint16_t foreground = 15;
  uint16_t secondary = 7;
  uint16_t dim = 2;
};

template <typename Gfx>
inline void text(Gfx& gfx, int16_t left, int16_t top, const char* value,
                 uint16_t foreground, uint16_t background) {
  gfx.setFont();
  gfx.setTextSize(1);
  gfx.setTextColor(foreground, background);
  gfx.setCursor(left, top);
  gfx.print(value ? value : "");
}

template <typename Gfx>
inline void centeredText(Gfx& gfx, uint16_t left, uint16_t top,
                         uint16_t width, const char* value,
                         uint16_t foreground, uint16_t background) {
  const size_t count = value ? strlen(value) : 0;
  const uint16_t textWidth = static_cast<uint16_t>(count * 6U);
  const uint16_t x = textWidth < width ? left + (width - textWidth) / 2 : left;
  text(gfx, x, top, value, foreground, background);
}

template <typename Gfx>
inline void drawSpeaker(Gfx& gfx, int16_t left, int16_t top,
                        uint16_t color) {
  gfx.fillRect(left, top + 2, 2, 4, color);
  gfx.fillTriangle(left + 2, top + 2, left + 5, top,
                   left + 5, top + 7, color);
}

template <typename Gfx>
inline void drawBluetooth(Gfx& gfx, int16_t left, int16_t top,
                          uint16_t color) {
  gfx.drawLine(left + 3, top, left + 3, top + 7, color);
  gfx.drawLine(left + 3, top, left + 6, top + 2, color);
  gfx.drawLine(left + 6, top + 2, left + 1, top + 6, color);
  gfx.drawLine(left + 1, top + 1, left + 6, top + 5, color);
  gfx.drawLine(left + 6, top + 5, left + 3, top + 7, color);
}

template <typename Gfx>
inline void drawWifi(Gfx& gfx, int16_t left, int16_t top, uint8_t level,
                     const Palette& palette) {
  for (uint8_t bar = 0; bar < 4; ++bar) {
    const uint8_t height = static_cast<uint8_t>(2 + bar * 2);
    gfx.fillRect(left + bar * 4, top + 8 - height, 2, height,
                 bar < level ? palette.foreground : palette.dim);
  }
}

template <typename Gfx>
inline void drawTop(Gfx& gfx, const PlayerDisplayView& view,
                    const char* eqLabel, const Palette& palette) {
  gfx.fillRect(0, 0, kWidth, kTopHeight, palette.background);
  constexpr uint16_t boxX[] = {0, 44, 88, 156, 186};
  constexpr uint16_t boxW[] = {43, 43, 67, 29, 70};
  for (uint8_t i = 0; i < 5; ++i)
    gfx.drawRect(boxX[i], 0, boxW[i], kTopHeight, palette.secondary);

  centeredText(gfx, boxX[0], 2, boxW[0], displaySourceLabel(view.source),
               palette.foreground, palette.background);
  centeredText(gfx, boxX[1], 2, boxW[1], eqLabel ? eqLabel : "",
               palette.foreground, palette.background);

  char volume[8]{};
  if (view.muted)
    snprintf(volume, sizeof(volume), "MUTE");
  else if (view.lineOutEnabled)
    snprintf(volume, sizeof(volume), "LINE");
  else
    snprintf(volume, sizeof(volume), "%u%%",
             static_cast<unsigned>(view.userVolume));
  drawSpeaker(gfx, 92, 2, view.muted ? palette.dim : palette.foreground);
  centeredText(gfx, 101, 2, 52, volume, palette.foreground,
               palette.background);

  drawBluetooth(gfx, 167, 2,
                view.btConnected ? palette.foreground : palette.dim);
  text(gfx, 190, 2, "WIFI", palette.secondary, palette.background);
  drawWifi(gfx, 226, 1, view.wifiLevel, palette);
}

template <typename Gfx>
inline void drawPlayback(Gfx& gfx, DisplayPlaybackState playback,
                         const Palette& palette) {
  gfx.fillRect(kTransportLeft, kTransportTop, kTransportWidth,
               kTransportHeight, palette.background);
  gfx.drawRect(kTransportLeft, kTransportTop, kTransportWidth,
               kTransportHeight, palette.secondary);
  const uint16_t color = palette.foreground;
  if (playback == DisplayPlaybackState::Playing) {
    gfx.fillTriangle(240, 22, 240, 35, 249, 28, color);
  } else if (playback == DisplayPlaybackState::Paused) {
    gfx.fillRect(239, 22, 3, 13, color);
    gfx.fillRect(247, 22, 3, 13, color);
  } else {
    gfx.drawRect(240, 24, 10, 10, color);
  }
}

template <typename Gfx>
inline void drawBitrate(Gfx& gfx, const DisplayAudioInfo& info,
                        const Palette& palette) {
  gfx.fillRect(kBitrateLeft, kBitrateTop, kBitrateWidth, kBitrateHeight,
               palette.background);
  gfx.drawRect(kBitrateLeft, kBitrateTop, kBitrateWidth, kBitrateHeight,
               palette.secondary);
  if (displayAudioValueKnown(info.bitrateState) &&
      info.bitrateKbps <= 99999U) {
    char bitrate[12]{};
    snprintf(bitrate, sizeof(bitrate), "%lu",
             static_cast<unsigned long>(info.bitrateKbps));
    centeredText(gfx, kBitrateLeft + 1, 48, kBitrateWidth - 2, bitrate,
                 palette.foreground, palette.background);
  }
  if (displayAudioValueKnown(info.codecState))
    centeredText(gfx, kBitrateLeft + 1, 55, kBitrateWidth - 2, info.codec,
                 palette.secondary, palette.background);
}

template <typename Gfx>
inline void drawVuColumn(Gfx& gfx, uint16_t left, const char* label,
                         uint8_t level, bool known, const Palette& palette) {
  gfx.fillRect(left, kVuTop, kVuWidth, kVuHeight, palette.background);
  gfx.drawRect(left, kVuTop, kVuWidth, kVuHeight, palette.secondary);
  centeredText(gfx, left, 14, kVuWidth, label,
               known ? palette.foreground : palette.dim,
               palette.background);
  const uint8_t active = known
      ? static_cast<uint8_t>((static_cast<uint16_t>(level) * kVuSegments +
                              99U) / 100U)
      : 0;
  for (uint8_t segment = 0; segment < kVuSegments; ++segment) {
    const uint16_t y = static_cast<uint16_t>(59 - segment * 5);
    gfx.fillRect(left + 2, y, kVuWidth - 4, 3,
                 segment < active ? palette.foreground : palette.dim);
  }
}

template <typename Gfx>
inline void render(Gfx& gfx, const PlayerDisplayView& view,
                   const char* eqLabel, const Palette& palette = {}) {
  drawTop(gfx, view, eqLabel, palette);
  drawPlayback(gfx, view.playback, palette);
  drawBitrate(gfx, view.audioInfo, palette);
  const bool known = sourceVuValueKnown(view.vu.state) && view.vu.playing;
  drawVuColumn(gfx, kVuLeft, "L", view.vu.left, known, palette);
  drawVuColumn(gfx, kVuRight, "R", view.vu.right, known, palette);
}

}  // namespace ssd1322_hifi
}  // namespace voxone

#endif
