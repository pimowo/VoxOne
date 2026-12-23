#ifndef VOXONE_WEB_STATUS_VIEW_H
#define VOXONE_WEB_STATUS_VIEW_H

#include "display.h"
#include <stdint.h>
#include <string.h>

struct WebStatusView {
  const char* source;
  const char* activeSource;
  const char* name;
  const char* metadata;
  const char* artist;
  const char* title;
  const char* codec;
  const char* playback;
  const char* transport;
  uint32_t bitrate;
  uint32_t sampleRate;
  uint32_t pcmFrames;
  uint32_t pcmBytes;
  bool btConnected;
};

inline const char* webTransportState(DisplayPlaybackState playback) {
  switch (playback) {
    case DisplayPlaybackState::Playing: return "playing";
    case DisplayPlaybackState::Paused: return "paused";
    case DisplayPlaybackState::Stopped: return "stopped";
    case DisplayPlaybackState::Error: return "error";
    case DisplayPlaybackState::None: return "unavailable";
  }
  return "unavailable";
}

inline WebStatusView selectWebStatusView(const DisplaySourceView& source,
                                         const char* radioStation,
                                         const char* radioMetadata,
                                         const char* radioArtist,
                                         const char* radioTitle,
                                         const char* radioCodec,
                                         uint16_t radioBitrate,
                                         uint32_t radioSampleRate = 0,
                                         const char* mediaCodec = "",
                                         uint32_t mediaBitrate = 0,
                                         uint32_t mediaSampleRate = 0,
                                         uint32_t mediaPcmFrames = 0,
                                         uint32_t mediaPcmBytes = 0) {
  const bool content = displayMediaContentActive(source.playback);
  const char* station = displayPlayerStationText(source, radioStation);
  const char* artist = displayPlayerArtistText(source);
  const char* title = displayPlayerTitleText(source);
  if (source.kind == DisplaySourceKind::Bluetooth) {
    return {"BT", "bt", station, "", artist, title, "",
            source.connected ? displayPlaybackLabel(source.playback) : "",
            source.connected ? webTransportState(source.playback) : "unavailable",
            0, content && source.connected ? source.sampleRate : 0, 0, 0,
            source.connected};
  }
  if (source.kind == DisplaySourceKind::HomeAssistant) {
    return {"HA", "ha", station, "", artist, title,
            content ? mediaCodec : "", displayPlaybackLabel(source.playback),
            webTransportState(source.playback), content ? mediaBitrate : 0,
            content ? mediaSampleRate : 0, content ? mediaPcmFrames : 0,
            content ? mediaPcmBytes : 0, false};
  }
  if (source.kind == DisplaySourceKind::Dlna) {
    return {"DLNA", "dlna", station, "", artist, title,
            content ? mediaCodec : "", displayPlaybackLabel(source.playback),
            webTransportState(source.playback), content ? mediaBitrate : 0,
            content ? mediaSampleRate : 0, content ? mediaPcmFrames : 0,
            content ? mediaPcmBytes : 0, false};
  }
  if (source.kind == DisplaySourceKind::Local) {
    return {"SD", "local", station, "", artist, title,
            content ? mediaCodec : "",
            displayPlaybackLabel(source.playback),
            webTransportState(source.playback), content ? mediaBitrate : 0,
            content ? mediaSampleRate : 0, content ? mediaPcmFrames : 0,
            content ? mediaPcmBytes : 0, false};
  }
  return {"WEB", "radio", station, content ? radioMetadata : "",
          content ? radioArtist : "", content ? radioTitle : "",
          content && strcmp(radioCodec, "bitrate") != 0 ? radioCodec : "",
          displayPlaybackLabel(source.playback), webTransportState(source.playback),
          content ? static_cast<uint32_t>(radioBitrate) : 0U,
          content ? radioSampleRate : 0,
          content ? mediaPcmFrames : 0,
          content ? mediaPcmBytes : 0,
          false};
}

#endif
