#include "../src/core/bt_transport.h"
#include "../src/core/dac_mute.h"
#include "../src/core/mute_state.h"
#include "../src/core/source_manager_state.h"
#include "../src/core/bt_manager.h"

#include <cassert>

int main() {
  SourceManagerState source;
  DisplaySourceView view{};
  MuteState mute;
  mute.set(true);

  source.displayView(view);
  assert(source.active() == ActiveSource::Radio);
  assert(view.playback == DisplayPlaybackState::Stopped);
  assert(!dacXsmtHigh(dacPlaybackForSource(false, false, false,
                                         BtPlayback::Stopped), false));

  BtLinkState bt{};
  bt.runtimeAvailable = true;
  source.observe(bt);
  bt.connected = true;
  bt.playback = BtPlayback::Playing;
  bt.sampleRate = 44100;
  SourceUpdate update = source.observe(bt);
  assert(update.btConnected && !update.activeChanged);
  update = source.select(ActiveSource::Bluetooth, bt);
  assert(update.activeChanged && update.reason == SourceChangeReason::Manual);
  source.displayView(view);
  assert(view.playback == DisplayPlaybackState::Playing);
  assert(source.bluetoothAudioOutputAllowed());
  assert(dacXsmtHigh(dacPlaybackForSource(true, false,
                                        source.bluetoothAudioOutputAllowed(),
                                        bt.playback), false));

  update = source.cycle(bt);  // BT PLAY -> RADIO STOP.
  assert(update.activeChanged && source.active() == ActiveSource::Radio);
  source.displayView(view);
  assert(view.playback == DisplayPlaybackState::Stopped);
  assert(!source.bluetoothAudioOutputAllowed() && mute.active());
  for (int i = 0; i < 10; ++i)
    assert(!source.observe(bt).activeChanged);
  assert(source.active() == ActiveSource::Radio);

  update = source.cycle(bt);  // RADIO -> BT; phone continues playing.
  assert(update.activeChanged && source.active() == ActiveSource::Bluetooth);
  source.displayView(view);
  assert(view.playback == DisplayPlaybackState::Playing);
  assert(source.bluetoothAudioOutputAllowed() && mute.active());
  bt.playback = BtPlayback::Paused;
  source.observe(bt);
  assert(!source.bluetoothAudioOutputAllowed());
  source.displayView(view);
  assert(view.playback == DisplayPlaybackState::Paused);
  bt.playback = BtPlayback::Playing;  // Remote event restores the route.
  source.observe(bt);
  assert(source.bluetoothAudioOutputAllowed());
  source.displayView(view);
  assert(view.playback == DisplayPlaybackState::Playing);

  bt.connected = false;
  bt.playback = BtPlayback::Stopped;
  update = source.observe(bt);
  assert(update.btDisconnected && !update.activeChanged);
  source.displayView(view);
  assert(source.active() == ActiveSource::Bluetooth);
  assert(view.playback == DisplayPlaybackState::None);
  assert(mute.active());

  update = source.select(ActiveSource::Bluetooth, bt);  // Already selected.
  assert(!update.activeChanged && source.active() == ActiveSource::Bluetooth);
  source.displayView(view);
  assert(view.playback == DisplayPlaybackState::None);
  assert(!source.bluetoothAudioOutputAllowed());
  for (int i = 0; i < 10; ++i) {
    assert(!source.observe(bt).activeChanged);
    assert(source.active() == ActiveSource::Bluetooth);
  }
  bt.connected = true;
  bt.playback = BtPlayback::Playing;
  update = source.observe(bt);
  assert(update.btConnected && !update.activeChanged);
  source.displayView(view);
  assert(view.playback == DisplayPlaybackState::Playing);
  assert(source.bluetoothAudioOutputAllowed());

  // With RADIO intent STOP, a lost backend keeps BT selected and the DAC silent.
  bt.runtimeAvailable = false;
  update = source.observe(bt);
  assert(!update.activeChanged);
  assert(source.active() == ActiveSource::Bluetooth);
  source.displayView(view);
  assert(view.playback == DisplayPlaybackState::None);
  assert(!source.bluetoothAudioOutputAllowed() && mute.active());
  assert(!dacXsmtHigh(dacPlaybackForSource(false, false, false,
                                         BtPlayback::Stopped), false));
  assert(source.cycle(bt).activeChanged);
  assert(source.active() == ActiveSource::Radio);

  // Runtime OFF follows the same intent-based fallback.
  BtRuntime runtime(true);
  assert(runtime.start());
  SourceManagerState disabledSource;
  BtLinkState connectedBt{};
  connectedBt.runtimeAvailable = true;
  connectedBt.connected = true;
  connectedBt.playback = BtPlayback::Playing;
  assert(!disabledSource.observe(runtime.effectiveLinkState(connectedBt)).activeChanged);
  assert(disabledSource.select(ActiveSource::Bluetooth,
                               runtime.effectiveLinkState(connectedBt)).activeChanged);
  runtime.setEnabled(false);
  update = disabledSource.observe(runtime.effectiveLinkState(connectedBt));
  assert(!update.activeChanged);
  disabledSource.displayView(view);
  assert(disabledSource.active() == ActiveSource::Bluetooth);
  assert(view.playback == DisplayPlaybackState::None && mute.active());
  assert(!dacXsmtHigh(dacPlaybackForSource(false, false, false,
                                         BtPlayback::Stopped), false));
}
