#include "options.h"
#include "player_display_view.h"
#include "config.h"
#include "player.h"
#if VOXONE_HAS_BT && VOXONE_PIN_MAP_COMPLETE
#include "source_manager.h"
#endif

void capturePlayerDisplayView(PlayerDisplayView& out, int rssi) {
  DisplaySourceView source{};
  if (!getDisplaySourceView || !getDisplaySourceView(source)) {
    source.kind = DisplaySourceKind::Radio;
    source.playback = player.isRunning() ? DisplayPlaybackState::Playing
                                         : DisplayPlaybackState::Stopped;
  }
  bool btConnected = false;
#if VOXONE_HAS_BT && VOXONE_PIN_MAP_COMPLETE
  btConnected = bluetoothPhysicallyConnected();
#endif
  const MuteOutputSnapshot output = player.outputSnapshot();
  const AudioPcmTelemetry pcm = player.pcmTelemetry();
  const auto runtime = config.runtimeSnapshot();
  makePlayerDisplayView(out, source, config.station.name, config.station.title,
                        config.station.metadataMode == STATION_META_SWAP,
                        output.userVolume, output.muted, btConnected, rssi,
                        config.station.bitrate, config.configFmt,
                        runtime.lineOutEnabled, runtime.lineOutVolume,
                        pcm, player.sourceMediaActive());
#if VOXONE_HAS_BT && VOXONE_PIN_MAP_COMPLETE
  out.vu = sourceManagerDisplayVu();
#endif
}
