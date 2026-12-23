#ifndef VOXONE_DISPLAY_AUDIO_INFO_H
#define VOXONE_DISPLAY_AUDIO_INFO_H

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

#include "display.h"
#include "audio_pcm_telemetry.h"
#include "../displays/widgets/widgetsconfig.h"

inline const char* bluetoothSampleRateTop(uint32_t sampleRate) {
  switch (sampleRate) {
    case 44100: return "44.1";
    case 48000: return "48";
    default: return "";
  }
}

inline void formatDisplaySampleRate(char* output, size_t capacity,
                                    uint32_t sampleRate,
                                    bool includeUnit = true) {
  if (!output || capacity == 0) return;
  const unsigned long whole = static_cast<unsigned long>(sampleRate / 1000U);
  const uint32_t remainder = sampleRate % 1000U;
  const char* unit = includeUnit ? " kHz" : "";
  if (remainder == 0)
    snprintf(output, capacity, "%lu%s", whole, unit);
  else if (remainder % 100U == 0)
    snprintf(output, capacity, "%lu.%lu%s", whole,
             static_cast<unsigned long>(remainder / 100U), unit);
  else if (remainder % 10U == 0)
    snprintf(output, capacity, "%lu.%02lu%s", whole,
             static_cast<unsigned long>(remainder / 10U), unit);
  else
    snprintf(output, capacity, "%lu.%03lu%s", whole,
             static_cast<unsigned long>(remainder), unit);
}

inline const char* displayRadioFormatLabel(BitrateFormat format) {
  switch (format) {
    case BF_MP3: return "MP3";
    case BF_AAC: return "AAC";
    case BF_FLAC: return "FLAC";
    case BF_OGG: return "OGG";
    case BF_WAV: return "WAV";
    default: return "";
  }
}

struct DisplayAudioInfo {
  enum class ValueState : uint8_t { Unavailable, Known, Stale };

  ValueState streamState = ValueState::Unavailable;
  ValueState codecState = ValueState::Unavailable;
  ValueState bitrateState = ValueState::Unavailable;
  ValueState sampleRateState = ValueState::Unavailable;
  const char* codec = "";
  uint32_t bitrateKbps = 0;
  uint32_t sampleRate = 0;
  bool bluetooth = false;
  bool custom = false;
  uint16_t radioBitrate = 0;
  BitrateFormat radioFormat = BF_UNKNOWN;
  char top[12]{};
  char bottom[5]{};
};

inline bool displayAudioValueKnown(DisplayAudioInfo::ValueState state) {
  return state == DisplayAudioInfo::ValueState::Known;
}

inline DisplayAudioInfo::ValueState displayAudioValueState(bool available,
                                                            bool current) {
  return !available ? DisplayAudioInfo::ValueState::Unavailable
                    : current ? DisplayAudioInfo::ValueState::Known
                              : DisplayAudioInfo::ValueState::Stale;
}

inline DisplayAudioInfo selectDisplayAudioInfo(const DisplaySourceView& source,
                                               uint16_t radioBitrate,
                                               BitrateFormat radioFormat,
                                               AudioPcmTelemetry pcm = {},
                                               bool sourceMediaActive = false) {
  DisplayAudioInfo info{};
  info.bluetooth = source.kind == DisplaySourceKind::Bluetooth;
  if (info.bluetooth) {
    info.custom = true;
    const bool current = source.connected &&
        (source.playback == DisplayPlaybackState::Playing ||
         source.playback == DisplayPlaybackState::Paused);
    info.streamState = !source.connected
                           ? DisplayAudioInfo::ValueState::Unavailable
                           : current ? DisplayAudioInfo::ValueState::Known
                                     : DisplayAudioInfo::ValueState::Stale;
    info.sampleRate = source.sampleRate;
    info.sampleRateState = displayAudioValueState(source.sampleRate != 0,
                                                   current);
    if (displayAudioValueKnown(info.sampleRateState)) {
      formatDisplaySampleRate(info.top, sizeof(info.top), info.sampleRate,
                              false);
      snprintf(info.bottom, sizeof(info.bottom), "kHz");
    }
  } else if (source.kind == DisplaySourceKind::Radio) {
    const bool current = source.playback == DisplayPlaybackState::Playing;
    info.streamState = current ? DisplayAudioInfo::ValueState::Known
                               : DisplayAudioInfo::ValueState::Stale;
    info.codec = displayRadioFormatLabel(radioFormat);
    info.bitrateKbps = radioBitrate;
    info.sampleRate = pcm.sampleRate;
    info.codecState = displayAudioValueState(info.codec[0] != '\0', current);
    info.bitrateState = displayAudioValueState(radioBitrate != 0, current);
    info.sampleRateState = displayAudioValueState(pcm.sampleRate != 0, current);
    if (current) {
      info.radioBitrate = radioBitrate;
      info.radioFormat = radioFormat;
      if (pcm.sampleRate && (!radioBitrate || !info.codec[0])) {
        info.custom = true;
        if (radioBitrate)
          snprintf(info.top, sizeof(info.top), "%u", radioBitrate);
        else
          formatDisplaySampleRate(info.top, sizeof(info.top), pcm.sampleRate,
                                  false);
        snprintf(info.bottom, sizeof(info.bottom), "%.4s",
                 info.codec[0] ? info.codec : "kHz");
      }
    }
  }
  if (source.kind == DisplaySourceKind::HomeAssistant ||
      source.kind == DisplaySourceKind::Dlna ||
      source.kind == DisplaySourceKind::Local) {
    info.custom = true;
    const bool current = sourceMediaActive &&
                         source.playback == DisplayPlaybackState::Playing;
    info.streamState = current ? DisplayAudioInfo::ValueState::Known
                               : DisplayAudioInfo::ValueState::Stale;
    info.codec = decodedAudioCodecName(pcm.codec);
    info.bitrateKbps = pcm.bitrate / 1000U;
    info.sampleRate = pcm.sampleRate;
    info.codecState = displayAudioValueState(info.codec[0] != '\0', current);
    info.bitrateState = displayAudioValueState(pcm.bitrate != 0, current);
    info.sampleRateState = displayAudioValueState(pcm.sampleRate != 0, current);
    if (displayAudioValueKnown(info.bitrateState))
      snprintf(info.top, sizeof(info.top), "%lu",
               static_cast<unsigned long>(info.bitrateKbps));
    else if (displayAudioValueKnown(info.sampleRateState))
      formatDisplaySampleRate(info.top, sizeof(info.top), info.sampleRate,
                              false);
    if (displayAudioValueKnown(info.codecState))
      snprintf(info.bottom, sizeof(info.bottom), "%.4s", info.codec);
    else if (displayAudioValueKnown(info.sampleRateState))
      snprintf(info.bottom, sizeof(info.bottom), "kHz");
  }
  return info;
}

inline const char* bluetoothSampleRateLabel(uint32_t sampleRate) {
  switch (sampleRate) {
    case 44100: return "44.1 kHz";
    case 48000: return "48 kHz";
    default: return "";
  }
}

inline void formatDisplayAudioInfo(char* output, size_t capacity,
                                   const DisplaySourceView& source,
                                   uint16_t radioBitrate, BitrateFormat radioFormat,
                                   AudioPcmTelemetry pcm = {},
                                   bool sourceMediaActive = false) {
  if (!output || capacity == 0) return;
  const DisplayAudioInfo info = selectDisplayAudioInfo(
      source, radioBitrate, radioFormat, pcm, sourceMediaActive);
  if (source.kind == DisplaySourceKind::Bluetooth) {
    if (displayAudioValueKnown(info.sampleRateState))
      formatDisplaySampleRate(output, capacity, info.sampleRate);
    else
      output[0] = '\0';
    return;
  }
  const bool codecKnown = displayAudioValueKnown(info.codecState);
  const bool bitrateKnown = displayAudioValueKnown(info.bitrateState);
  if (codecKnown && bitrateKnown)
    snprintf(output, capacity, "%s %lu", info.codec,
             static_cast<unsigned long>(info.bitrateKbps));
  else if (codecKnown)
    snprintf(output, capacity, "%s", info.codec);
  else if (bitrateKnown)
    snprintf(output, capacity, "%lu",
             static_cast<unsigned long>(info.bitrateKbps));
  else if (displayAudioValueKnown(info.sampleRateState))
    formatDisplaySampleRate(output, capacity, info.sampleRate);
  else
    output[0] = '\0';
}

inline void formatDisplayAudioDetails(char* output, size_t capacity,
                                      const DisplayAudioInfo& info) {
  if (!output || capacity == 0) return;
  const bool codecKnown = displayAudioValueKnown(info.codecState);
  const bool bitrateKnown = displayAudioValueKnown(info.bitrateState);
  const bool sampleRateKnown = displayAudioValueKnown(info.sampleRateState);
  if (codecKnown && bitrateKnown) {
    snprintf(output, capacity, "%s %lu kbps", info.codec,
             static_cast<unsigned long>(info.bitrateKbps));
  } else if (codecKnown) {
    snprintf(output, capacity, "%s", info.codec);
  } else if (bitrateKnown) {
    snprintf(output, capacity, "%lu kbps",
             static_cast<unsigned long>(info.bitrateKbps));
  } else if (sampleRateKnown) {
    formatDisplaySampleRate(output, capacity, info.sampleRate);
  } else {
    output[0] = '\0';
  }
}

#endif
