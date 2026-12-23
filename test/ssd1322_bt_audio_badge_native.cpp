#include "../src/core/ssd1322_audio_badge.h"
#include "../src/core/player_display_view.h"
#include "../src/core/source_manager_state.h"

#include <cassert>
#include <cstring>

static void expect(const DisplaySourceView& source, uint16_t radioBitrate,
                   BitrateFormat radioFormat, const char* top,
                   const char* bottom) {
  const DisplayAudioInfo info = selectDisplayAudioInfo(
      source, radioBitrate, radioFormat);
  const Ssd1322AudioBadge badge = ssd1322AudioBadge(info);
  assert(std::strcmp(badge.top, top) == 0);
  assert(std::strcmp(badge.bottom, bottom) == 0);
}

int main() {
  SourceManagerState manager;
  DisplaySourceView source{};
  manager.displayView(source, true);
  expect(source, 320, BF_MP3, "320", "MP3");
  DisplaySourceView media = source;
  media.kind = DisplaySourceKind::Dlna;
  media.playback = DisplayPlaybackState::Playing;
  const DisplayAudioInfo rateOnly = selectDisplayAudioInfo(
      media, 0, BF_UNKNOWN,
      AudioPcmTelemetry{DecodedAudioCodec::None, 0, 48000, 1, 1024}, true);
  const Ssd1322AudioBadge rateBadge = ssd1322AudioBadge(rateOnly);
  assert(std::strcmp(rateBadge.top, "48") == 0 &&
         std::strcmp(rateBadge.bottom, "kHz") == 0);

  BtLinkState bt{};
  bt.runtimeAvailable = true;
  bt.connected = true;
  bt.playback = BtPlayback::Playing;
  bt.sampleRate = 44100;
  bt.sampleRateFresh = true;
  std::strcpy(bt.artist, "BT Artist");
  std::strcpy(bt.title, "BT Title");
  manager.observe(bt);
  manager.select(ActiveSource::Bluetooth, bt);
  manager.displayView(source, true);
  assert(source.kind == DisplaySourceKind::Bluetooth);
  assert(std::strcmp(source.artist, "BT Artist") == 0);
  assert(std::strcmp(source.title, "BT Title") == 0);
  expect(source, 320, BF_MP3, "44.1", "kHz");
  PlayerDisplayView player{};
  makePlayerDisplayView(player, source, "Old WEB station", "Old WEB title",
                        false, 55, false, true, -62, 320, BF_MP3);
  const Ssd1322AudioBadge playerBadge = ssd1322AudioBadge(player.audioInfo);
  assert(std::strcmp(playerBadge.top, "44.1") == 0);
  assert(std::strcmp(playerBadge.bottom, "kHz") == 0);
  assert(std::strcmp(player.artist, "BT Artist") == 0);
  assert(std::strcmp(player.title, "BT Title") == 0);
  const DisplayAudioInfo btInfo = selectDisplayAudioInfo(source, 320, BF_MP3);
  assert(btInfo.bitrateState == DisplayAudioInfo::ValueState::Unavailable);
  assert(btInfo.codecState == DisplayAudioInfo::ValueState::Unavailable);
  const DisplayAudioInfo unrelatedPcm = selectDisplayAudioInfo(
      source, 320, BF_MP3,
      AudioPcmTelemetry{DecodedAudioCodec::Aac, 256000, 48000, 1, 1024});
  const Ssd1322AudioBadge unrelatedBadge = ssd1322AudioBadge(unrelatedPcm);
  assert(std::strcmp(unrelatedBadge.top, "44.1") == 0);
  assert(std::strcmp(unrelatedBadge.bottom, "kHz") == 0);

  bt.sampleRate = 48000;  // The only reported audio format change is rate.
  manager.observe(bt);
  manager.displayView(source, true);
  expect(source, 320, BF_MP3, "48", "kHz");

  bt.sampleRate = 0;  // Unknown rate must clear the previous value.
  manager.observe(bt);
  manager.displayView(source, true);
  expect(source, 320, BF_MP3, "----", "----");

  bt.sampleRate = 44100;
  bt.playback = BtPlayback::Paused;
  bt.sampleRateFresh = false;
  manager.observe(bt);
  manager.displayView(source, true);
  expect(source, 320, BF_MP3, "----", "----");

  bt.playback = BtPlayback::Stopped;
  manager.observe(bt);
  manager.displayView(source, true);
  expect(source, 320, BF_MP3, "----", "----");

  bt.connected = false;
  bt.sampleRate = 0;
  manager.observe(bt);  // Disconnect keeps BT selected.
  manager.displayView(source, true);
  assert(source.kind == DisplaySourceKind::Bluetooth);
  expect(source, 128, BF_AAC, "----", "----");

  bt.connected = true;
  bt.playback = BtPlayback::Playing;
  bt.sampleRate = 48000;
  bt.sampleRateFresh = true;
  manager.observe(bt);
  manager.displayView(source, true);
  expect(source, 128, BF_AAC, "48", "kHz");

  manager.cycle(bt);  // BT -> WEB while still connected.
  manager.displayView(source, true);
  expect(source, 192, BF_FLAC, "192", "FLAC");
  expect(source, 192, BF_OGG, "192", "OGG");  // Codec change.
}
