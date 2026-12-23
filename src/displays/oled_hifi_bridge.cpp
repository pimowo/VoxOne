#include "../core/options.h"

#if VOXONE_MULTI_DISPLAY_RUNTIME
#include <WiFi.h>

#include "dspcore.h"
#include "compact_hifi_128x64.h"
#include "micro_hifi_128x32.h"
#include "../core/config.h"
#include "../core/display.h"
#include "../core/player_display_view.h"
#include "../core/ssd1322_audio_badge.h"
#include "../core/display_scroll.h"
#include "../core/ui_state.h"

namespace {
struct CompactFrameKey {
  char source[8], eq[8], station[170], artist[170], title[170];
  char bitrate[11], codec[6];
  uint16_t stationScroll, metadataScroll;
  uint8_t volume, volumeMode, playback, wifi, btConnected, btTx;
  uint8_t vuAvailable, vuLeft, vuRight;
};
struct MicroFrameKey {
  char source[8], eq[8], text[512], audio[20];
  uint16_t scroll;
  uint8_t volume, mode, playback, wifi, btConnected;
};
voxone_oled128_two_rows::ScrollRuntime compactScroll;
voxone_din0_micro::ScrollRuntime microScroll;
uint8_t compactPrevious[1024]{};
bool compactFrameValid = false;
CompactFrameKey compactKey{};
bool compactKeyValid = false;
uint8_t microPrevious[512]{};
bool microFrameValid = false;
MicroFrameKey microKey{};
bool microKeyValid = false;

bool presentCompactFrame(RuntimeOled128x64Display& panel, GFXcanvas1& frame) {
  return voxone_oled128_two_rows::presentFrame(
      panel, frame.getBuffer(), compactPrevious, compactFrameValid);
}
}

bool voxoneRenderSmallOledPlayer(RuntimeOled128x64Display& panel, uint32_t now) {
  if (!display.playerPageVisible() || uiState.mode() != PLAYER ||
      config.isScreensaver || (panel.width() != 128) ||
      (panel.height() != 64 && panel.height() != 32)) {
    compactScroll.leave();
    microScroll.leave();
    compactFrameValid = false;
    compactKeyValid = false;
    microFrameValid = false;
    microKeyValid = false;
    return false;
  }

  PlayerDisplayView view{};
  capturePlayerDisplayView(view, WiFi.status() == WL_CONNECTED ? WiFi.RSSI() : -100);
  const bool vuKnown = sourceVuValueKnown(view.vu.state) && view.vu.playing &&
                       view.playback == DisplayPlaybackState::Playing;
  if (panel.activeProfile() == voxone::display_profile::ProfileId::Oled128x64) {
    microScroll.leave();
    microFrameValid = false;
    microKeyValid = false;
    voxone_oled128_two_rows::Model model{};
    model.source = displaySourceLabel(view.source);
    const auto runtime = config.runtimeSnapshot();
    model.eq = eqPresetLabel(runtime.bass, runtime.middle, runtime.treble);
    model.station = view.station;
    model.artist = view.artist;
    model.title = view.title;
    model.volume = view.userVolume;
    model.volumeMode = view.muted ? voxone_oled128_two_rows::VolumeMode::Mute :
        view.lineOutEnabled ? voxone_oled128_two_rows::VolumeMode::Line :
                              voxone_oled128_two_rows::VolumeMode::Normal;
    model.playback = view.playback == DisplayPlaybackState::Playing ?
        voxone_oled128_two_rows::Playback::Play :
        view.playback == DisplayPlaybackState::Paused ?
        voxone_oled128_two_rows::Playback::Pause :
        voxone_oled128_two_rows::Playback::Stop;
    model.wifi = WiFi.status() == WL_CONNECTED ? view.wifiLevel : 0;
    model.btConnected = view.btConnected;
    model.btTx = false;
    model.vuAvailable = vuKnown;
    model.vuLeft = view.vu.left;
    model.vuRight = view.vu.right;
    const Ssd1322AudioBadge audioBadge = ssd1322AudioBadge(view.audioInfo);
    model.bitrate = audioBadge.top;
    model.codec = audioBadge.bottom;
    const auto scrollSettings =
        voxone::display_scroll::scrollSettingsRuntimeConfig().snapshot();
    compactScroll.update(model.station, model.artist, model.title, now,
                         scrollSettings.settings, scrollSettings.source);
    model.stationScroll = compactScroll.offset(0);
    model.metadataScroll = compactScroll.offset(1);
    CompactFrameKey key;
    memset(&key, 0, sizeof(key));
    snprintf(key.source, sizeof(key.source), "%s", model.source ? model.source : "");
    snprintf(key.eq, sizeof(key.eq), "%s", model.eq ? model.eq : "");
    snprintf(key.station, sizeof(key.station), "%s", model.station ? model.station : "");
    snprintf(key.artist, sizeof(key.artist), "%s", model.artist ? model.artist : "");
    snprintf(key.title, sizeof(key.title), "%s", model.title ? model.title : "");
    snprintf(key.bitrate, sizeof(key.bitrate), "%s", model.bitrate ? model.bitrate : "");
    snprintf(key.codec, sizeof(key.codec), "%s", model.codec ? model.codec : "");
    key.stationScroll = model.stationScroll;
    key.metadataScroll = model.metadataScroll;
    key.volume = model.volume;
    key.volumeMode = static_cast<uint8_t>(model.volumeMode);
    key.playback = static_cast<uint8_t>(model.playback);
    key.wifi = model.wifi;
    key.btConnected = model.btConnected;
    key.btTx = model.btTx;
    key.vuAvailable = model.vuAvailable;
    key.vuLeft = model.vuLeft;
    key.vuRight = model.vuRight;
    if (compactFrameValid && compactKeyValid && !panel.framebufferDirty() &&
        memcmp(&key, &compactKey, sizeof(key)) == 0)
      return false;
    static GFXcanvas1 compactFrame(128, 64);
    if (!compactFrame.getBuffer()) return false;
    voxone_oled128_two_rows::render(compactFrame, model);
    // Legacy widgets may have written to the same driver buffer since the
    // previous flush; in that case the cached frame cannot be used as a delta.
    if (panel.framebufferDirty()) compactFrameValid = false;
    compactKey = key;
    compactKeyValid = true;
    return presentCompactFrame(panel, compactFrame);
  }
  if (panel.activeProfile() == voxone::display_profile::ProfileId::Oled128x32) {
    compactScroll.leave();
    compactFrameValid = false;
    compactKeyValid = false;
    voxone_din0_micro::Data model{};
    model.src = displaySourceLabel(view.source);
    const auto runtime = config.runtimeSnapshot();
    model.eq = eqPresetLabel(runtime.bass, runtime.middle, runtime.treble);
    const auto scrollSettings =
        voxone::display_scroll::scrollSettingsRuntimeConfig().snapshot();
    microScroll.update(view.station, view.artist, view.title, now,
                       scrollSettings.settings, scrollSettings.source);
    model.text = microScroll.text();
    model.shift = microScroll.offset();
    model.audio = view.audioText;
    model.percent = view.userVolume;
    model.mode = view.muted ? voxone_din0_micro::Mode::Mute :
        view.lineOutEnabled ? voxone_din0_micro::Mode::Line :
                              voxone_din0_micro::Mode::Normal;
    model.playback = view.playback == DisplayPlaybackState::Playing ?
        voxone_din0_micro::Playback::Play :
        view.playback == DisplayPlaybackState::Paused ?
        voxone_din0_micro::Playback::Pause : voxone_din0_micro::Playback::Stop;
    model.bluetooth = view.btConnected;
    model.wifiBars = WiFi.status() == WL_CONNECTED ? view.wifiLevel : 0;
    MicroFrameKey key{};
    snprintf(key.source, sizeof(key.source), "%s", model.src);
    snprintf(key.eq, sizeof(key.eq), "%s", model.eq);
    snprintf(key.text, sizeof(key.text), "%s", model.text);
    snprintf(key.audio, sizeof(key.audio), "%s", model.audio);
    key.scroll = model.shift;
    key.volume = model.percent;
    key.mode = static_cast<uint8_t>(model.mode);
    key.playback = static_cast<uint8_t>(model.playback);
    key.wifi = model.wifiBars;
    key.btConnected = model.bluetooth;
    if (microFrameValid && microKeyValid && !panel.framebufferDirty() &&
        memcmp(&key, &microKey, sizeof(key)) == 0) return false;
    static GFXcanvas1 microFrame(128, 32);
    if (!microFrame.getBuffer()) return false;
    voxone_din0_micro::render(microFrame, model);
    if (panel.framebufferDirty()) microFrameValid = false;
    microKey = key;
    microKeyValid = true;
    return voxone_din0_micro::presentFrame(
        panel, microFrame.getBuffer(), microPrevious, microFrameValid);
  }
  return false;
}
#endif
