#ifndef VOXONE_SSD1322_AUDIO_BADGE_H
#define VOXONE_SSD1322_AUDIO_BADGE_H

#include "display_audio_info.h"

// Values for the two existing four-character rows of the M0 Hi-Fi v5 badge.
// Bluetooth reports a sample rate, not a bitrate or negotiated codec.
struct Ssd1322AudioBadge {
  char top[11] = "----";
  char bottom[6] = "----";
};

inline Ssd1322AudioBadge ssd1322AudioBadge(const DisplayAudioInfo& info) {
  Ssd1322AudioBadge badge{};
  if (info.bluetooth) {
    if (displayAudioValueKnown(info.sampleRateState) && info.top[0] &&
        info.bottom[0]) {
      snprintf(badge.top, sizeof(badge.top), "%.4s", info.top);
      snprintf(badge.bottom, sizeof(badge.bottom), "%.4s", info.bottom);
    }
    return badge;
  }
  if (displayAudioValueKnown(info.bitrateState))
    snprintf(badge.top, sizeof(badge.top), "%lu",
             static_cast<unsigned long>(info.bitrateKbps));
  else if (displayAudioValueKnown(info.sampleRateState)) {
    char rate[20]{};
    formatDisplaySampleRate(rate, sizeof(rate), info.sampleRate, false);
    snprintf(badge.top, sizeof(badge.top), "%.4s", rate);
  }
  if (displayAudioValueKnown(info.codecState))
    snprintf(badge.bottom, sizeof(badge.bottom), "%.4s", info.codec);
  else if (displayAudioValueKnown(info.sampleRateState))
    snprintf(badge.bottom, sizeof(badge.bottom), "kHz");
  return badge;
}

#endif
