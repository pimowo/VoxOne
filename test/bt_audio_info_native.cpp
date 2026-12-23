#include "../src/core/display_audio_info.h"
#include "../src/core/source_manager_state.h"

#include <cassert>
#include <cstring>

static void expectRadio(const DisplaySourceView& view, uint16_t bitrate,
                        BitrateFormat format, const char* text) {
  const DisplayAudioInfo info = selectDisplayAudioInfo(view, bitrate, format);
  assert(!info.bluetooth);
  assert(info.radioBitrate == bitrate && info.radioFormat == format);
  assert(info.codecState == DisplayAudioInfo::ValueState::Known);
  assert(info.bitrateState == (bitrate ? DisplayAudioInfo::ValueState::Known
                                      : DisplayAudioInfo::ValueState::Unavailable));
  char buffer[20];
  formatDisplayAudioInfo(buffer, sizeof(buffer), view, bitrate, format);
  assert(std::strcmp(buffer, text) == 0);
}

static void expectBluetooth(const DisplaySourceView& view, const char* top,
                            const char* text) {
  const DisplayAudioInfo info = selectDisplayAudioInfo(view, 320, BF_MP3);
  assert(info.bluetooth);
  assert(std::strcmp(info.top, top) == 0);
  assert(std::strcmp(info.bottom, top[0] ? "kHz" : "") == 0);
  assert(info.radioBitrate == 0);
  char buffer[20];
  formatDisplayAudioInfo(buffer, sizeof(buffer), view, 320, BF_MP3);
  assert(std::strcmp(buffer, text) == 0);
}

int main() {
  SourceManagerState sources;
  BtLinkState bt{};
  DisplaySourceView view{};

  sources.displayView(view, true);
  view.playback = DisplayPlaybackState::Playing;
  expectRadio(view, 320, BF_MP3, "MP3 320");
  expectRadio(view, 128, BF_AAC, "AAC 128");
  expectRadio(view, 0, BF_FLAC, "FLAC");
  view.kind = DisplaySourceKind::Dlna;
  DisplayAudioInfo unimplemented = selectDisplayAudioInfo(view, 128, BF_AAC);
  assert(!unimplemented.bluetooth && unimplemented.radioBitrate == 0 &&
         unimplemented.radioFormat == BF_UNKNOWN);
  char emptyInfo[20];
  formatDisplayAudioInfo(emptyInfo, sizeof(emptyInfo), view, 128, BF_AAC);
  assert(emptyInfo[0] == '\0');
  view.kind = DisplaySourceKind::HomeAssistant;
  unimplemented = selectDisplayAudioInfo(view, 128, BF_AAC);
  assert(unimplemented.custom && !unimplemented.bluetooth &&
         unimplemented.top[0] == '\0');
  formatDisplayAudioInfo(emptyInfo, sizeof(emptyInfo), view, 128, BF_AAC);
  assert(emptyInfo[0] == '\0');
  sources.displayView(view, true);
  expectRadio(view, 999, BF_FLAC, "FLAC 999");
  expectRadio(view, 1000, BF_FLAC, "FLAC 1000");
  expectRadio(view, 1411, BF_FLAC, "FLAC 1411");

  view.playback = DisplayPlaybackState::Stopped;
  DisplayAudioInfo stopped = selectDisplayAudioInfo(
      view, 320, BF_MP3, AudioPcmTelemetry{DecodedAudioCodec::Mp3, 320000,
                                           44100, 10, 100});
  assert(stopped.codecState == DisplayAudioInfo::ValueState::Stale);
  assert(stopped.bitrateState == DisplayAudioInfo::ValueState::Stale);
  assert(stopped.sampleRateState == DisplayAudioInfo::ValueState::Stale);
  assert(stopped.streamState == DisplayAudioInfo::ValueState::Stale);
  assert(stopped.radioBitrate == 0 && stopped.radioFormat == BF_UNKNOWN);
  char stoppedText[20];
  formatDisplayAudioInfo(stoppedText, sizeof(stoppedText), view, 320, BF_MP3);
  assert(stoppedText[0] == '\0');

  bt.runtimeAvailable = true;
  bt.connected = true;
  bt.playback = BtPlayback::Playing;
  bt.sampleRate = 44100;
  bt.sampleRateFresh = true;
  SourceUpdate update = sources.observe(bt);
  assert(update.btConnected && !update.activeChanged);
  update = sources.select(ActiveSource::Bluetooth, bt);
  assert(update.activeChanged && update.audioInfoChanged);
  sources.displayView(view, true);
  assert(view.kind == DisplaySourceKind::Bluetooth);
  assert(view.sampleRate == 44100);
  expectBluetooth(view, "44.1", "44.1 kHz");
  view.playback = DisplayPlaybackState::Paused;
  view.sampleRate = 0;
  DisplayAudioInfo pausedBt = selectDisplayAudioInfo(view, 0, BF_UNKNOWN);
  assert(pausedBt.streamState == DisplayAudioInfo::ValueState::Known);
  assert(pausedBt.sampleRateState == DisplayAudioInfo::ValueState::Unavailable);
  view.playback = DisplayPlaybackState::Stopped;
  DisplayAudioInfo stoppedBt = selectDisplayAudioInfo(view, 0, BF_UNKNOWN);
  assert(stoppedBt.streamState == DisplayAudioInfo::ValueState::Stale);
  assert(stoppedBt.sampleRateState == DisplayAudioInfo::ValueState::Unavailable);
  char stoppedBtText[20];
  formatDisplayAudioInfo(stoppedBtText, sizeof(stoppedBtText), view, 0,
                         BF_UNKNOWN);
  assert(stoppedBtText[0] == '\0');
  sources.displayView(view);

  bt.sampleRate = 48000;
  update = sources.observe(bt);
  assert(!update.activeChanged && update.audioInfoChanged);
  sources.displayView(view);
  expectBluetooth(view, "48", "48 kHz");

  bt.sampleRate = 0;
  update = sources.observe(bt);
  assert(update.audioInfoChanged);
  sources.displayView(view);
  expectBluetooth(view, "", "");  // No stale RADIO frame.
  bt.sampleRate = 96000;
  update = sources.observe(bt);
  assert(update.audioInfoChanged);
  sources.displayView(view);
  expectBluetooth(view, "96", "96 kHz");

  update = sources.cycle(bt);  // BT -> RADIO while connected.
  assert(update.activeChanged && update.audioInfoChanged);
  sources.displayView(view, true);
  expectRadio(view, 320, BF_MP3, "MP3 320");

  update = sources.cycle(bt);  // RADIO -> BT while connected.
  assert(update.activeChanged && update.audioInfoChanged);
  sources.displayView(view);
  expectBluetooth(view, "96", "96 kHz");

  bt.connected = false;
  bt.sampleRate = 0;
  update = sources.observe(bt);  // BT remains selected after disconnect.
  assert(!update.activeChanged && update.audioInfoChanged);
  sources.displayView(view, true);
  assert(view.kind == DisplaySourceKind::Bluetooth && view.sampleRate == 0);
  update = sources.select(ActiveSource::Radio, bt);
  assert(update.activeChanged);
  sources.displayView(view, true);
  expectRadio(view, 128, BF_AAC, "AAC 128");

  view.kind = DisplaySourceKind::Dlna;
  view.connected = true;
  view.playback = DisplayPlaybackState::Playing;
  const AudioPcmTelemetry dlnaPcm{DecodedAudioCodec::Flac, 918000, 48000,
                                  100, 4096};
  DisplayAudioInfo dlna = selectDisplayAudioInfo(
      view, 320, BF_MP3, dlnaPcm, true);
  assert(dlna.codecState == DisplayAudioInfo::ValueState::Known);
  assert(dlna.bitrateState == DisplayAudioInfo::ValueState::Known);
  assert(dlna.sampleRateState == DisplayAudioInfo::ValueState::Known);
  char details[40];
  formatDisplayAudioDetails(details, sizeof(details), dlna);
  assert(std::strcmp(details, "FLAC 918 kbps") == 0);
  formatDisplayAudioInfo(details, sizeof(details), view, 0, BF_UNKNOWN,
                         dlnaPcm, true);
  assert(std::strcmp(details, "FLAC 918") == 0);
  const AudioPcmTelemetry rateOnly{DecodedAudioCodec::None, 0, 48000,
                                   100, 4096};
  const DisplayAudioInfo rateFallback = selectDisplayAudioInfo(
      view, 0, BF_UNKNOWN, rateOnly, true);
  assert(std::strcmp(rateFallback.top, "48") == 0 &&
         std::strcmp(rateFallback.bottom, "kHz") == 0);
  formatDisplayAudioInfo(details, sizeof(details), view, 0, BF_UNKNOWN,
                         rateOnly, true);
  assert(std::strcmp(details, "48 kHz") == 0);
  assert(std::strcmp(dlna.top, "918") == 0 &&
         std::strcmp(dlna.bottom, "FLAC") == 0);
  view.kind = DisplaySourceKind::HomeAssistant;
  DisplayAudioInfo ha = selectDisplayAudioInfo(view, 0, BF_UNKNOWN,
                                               dlnaPcm, true);
  assert(std::strcmp(ha.top, "918") == 0 &&
         std::strcmp(ha.bottom, "FLAC") == 0);
  formatDisplayAudioInfo(details, sizeof(details), view, 0, BF_UNKNOWN,
                         dlnaPcm, true);
  assert(std::strcmp(details, "FLAC 918") == 0);
  view.kind = DisplaySourceKind::Local;
  DisplayAudioInfo sd = selectDisplayAudioInfo(view, 0, BF_UNKNOWN,
                                               dlnaPcm, true);
  assert(std::strcmp(sd.top, "918") == 0 &&
         std::strcmp(sd.bottom, "FLAC") == 0);
  formatDisplayAudioInfo(details, sizeof(details), view, 0, BF_UNKNOWN,
                         dlnaPcm, true);
  assert(std::strcmp(details, "FLAC 918") == 0);
  view.kind = DisplaySourceKind::Dlna;

  view.playback = DisplayPlaybackState::Stopped;
  dlna = selectDisplayAudioInfo(view, 0, BF_UNKNOWN, dlnaPcm, false);
  assert(dlna.codecState == DisplayAudioInfo::ValueState::Stale);
  assert(dlna.bitrateState == DisplayAudioInfo::ValueState::Stale);
  assert(dlna.sampleRateState == DisplayAudioInfo::ValueState::Stale);
  assert(dlna.streamState == DisplayAudioInfo::ValueState::Stale);
  formatDisplayAudioDetails(details, sizeof(details), dlna);
  assert(details[0] == '\0');
  formatDisplayAudioInfo(details, sizeof(details), view, 0, BF_UNKNOWN,
                         dlnaPcm, false);
  assert(details[0] == '\0');

  dlna = selectDisplayAudioInfo(view, 0, BF_UNKNOWN, AudioPcmTelemetry{},
                                false);
  assert(dlna.streamState == DisplayAudioInfo::ValueState::Stale);
  assert(dlna.codecState == DisplayAudioInfo::ValueState::Unavailable);
  assert(dlna.bitrateState == DisplayAudioInfo::ValueState::Unavailable);
  assert(dlna.sampleRateState == DisplayAudioInfo::ValueState::Unavailable);
}
