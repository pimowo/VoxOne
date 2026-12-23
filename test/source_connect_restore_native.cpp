#include "../src/core/bt_audio_route_state.h"
#include "../src/core/radio_source_policy.h"
#include "../src/core/source_manager_state.h"

#include <cassert>

int main() {
  BtLinkState bt{};
  bt.runtimeAvailable = true;
  bt.connected = true;
  bt.playback = BtPlayback::Playing;
  bt.sampleRate = 48000;

  SourceManagerState source;
  source.recordRadioCommand(true, 17);
  SourceUpdate update = source.observe(bt);
  assert(update.btConnected && !update.activeChanged);
  assert(source.active() == ActiveSource::Radio);
  assert(!source.radioActions(update, true).suspend);

  update = source.select(ActiveSource::Bluetooth, bt);
  assert(update.activeChanged && update.reason == SourceChangeReason::Manual);
  assert(source.radioActions(update, true).suspend);
  assert(source.radioPlayIntent());
  assert(btAudioRouteTarget(true, true, true, 48000, 44100).btOutput);

  bt.connected = false;
  update = source.observe(bt);
  assert(update.btDisconnected && !update.activeChanged);
  assert(source.active() == ActiveSource::Bluetooth);
  assert(!source.radioActions(update, false).resume);
  assert(!source.bluetoothAudioOutputAllowed());

  bt.runtimeAvailable = false;
  update = source.observe(bt);
  assert(!update.activeChanged && source.active() == ActiveSource::Bluetooth);
  update = source.select(ActiveSource::Radio, bt);
  assert(update.activeChanged && update.reason == SourceChangeReason::Manual);
  assert(source.radioActions(update, false).resume);
  assert(source.radioStationForResume(3) == 17);
  assert(!radioStopUpdatesSmartStart(RadioStopReason::SourceSwitch, false));

  SourceManagerState stopped;
  bt.runtimeAvailable = true;
  bt.connected = true;
  assert(!stopped.observe(bt).activeChanged);
  update = stopped.select(ActiveSource::Bluetooth, bt);
  assert(!stopped.radioActions(update, false).resume);
  bt.connected = false;
  assert(!stopped.observe(bt).activeChanged);
  update = stopped.select(ActiveSource::Radio, bt);
  assert(!stopped.radioActions(update, false).resume);
  assert(!stopped.radioPlayIntent());

  assert(radioWifiReconnectShouldPlay(true, true, true));
  assert(!radioWifiReconnectShouldPlay(true, false, true));
  assert(!radioWifiReconnectShouldPlay(false, true, true));
  assert(!radioWifiReconnectShouldPlay(true, true, false));
}
