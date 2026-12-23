#include "../src/core/source_catalog.h"
#include "../src/core/source_manager_state.h"

#include <cassert>
#include <initializer_list>

int main() {
  // Old records keep the factory WEB choice. Tagged values survive a source
  // change, and damaged/out-of-range values are rejected for WEB/STOP fallback.
  assert(decodeStartupSource(0).source == SourceId::Web);
  assert(decodeStartupSource(4).source == SourceId::Web);
  for (const SourceId source : {SourceId::Web, SourceId::Bluetooth,
                                 SourceId::HomeAssistant, SourceId::Dlna,
                                 SourceId::Local}) {
    const auto choice = decodeStartupSource(startupSourceValue(source));
    assert(choice.valid && choice.source == source);
  }
  assert(startupSourceValue(SourceId::Web) == 0xC0 &&
         startupSourceValue(SourceId::Dlna) == 0xC3 &&
         startupSourceValue(SourceId::Local) == 0xC5);
  // Retired AUX identity 4: a stored tagged value falls back to WEB/STOP.
  const auto retired = decodeStartupSource(0xC4);
  assert(!retired.valid && retired.source == SourceId::Web);
  assert(!decodeStartupSource(0xC6).valid);
  assert(!decodeStartupSource(0x80).valid);
  assert(!decodeStartupSource(0xFF).valid);

  SourceManagerState state;
  BtSourceSnapshot bt{};
  state.recordRadioCommand(true, 7);
  state.select(ActiveSource::SOURCE_HA, bt);
  state.beginHomeAssistant("Dzwiek HA", "Nadawca");
  auto reset = state.resetForStartup(ActiveSource::SOURCE_DLNA);
  assert(reset.activeChanged && reset.titleChanged);
  assert(state.active() == ActiveSource::SOURCE_DLNA);
  assert(!state.radioPlayIntent() && !state.radioResumeAllowed());
  DisplaySourceView view{};
  state.displayView(view, false);
  assert(view.playback == DisplayPlaybackState::Stopped);
  assert(view.title[0] == '\0' && view.artist[0] == '\0');

  // Repeated wake cycles do not inherit an accepted PLAY from the last cycle.
  state.select(ActiveSource::Radio, bt);
  state.recordRadioCommand(true, 3);
  assert(state.radioResumeAllowed());
  reset = state.resetForStartup(ActiveSource::Radio);
  assert(!reset.activeChanged);
  assert(!state.radioResumeAllowed());
  assert(state.radioStationForResume(0) == 0);

  // A connected phone that was already playing before wake cannot reopen I2S
  // solely because BT is configured as the startup source.
  bt.runtimeAvailable = true;
  bt.connected = true;
  bt.playback = BtPlayback::Playing;
  state.select(ActiveSource::Bluetooth, bt);
  state.resetForStartup(ActiveSource::Bluetooth);
  state.observe(bt);
  assert(!state.bluetoothSessionAuthorized());
  assert(!state.bluetoothAudioOutputAllowed());
  bt.playback = BtPlayback::Paused;
  state.observe(bt);
  assert(!state.bluetoothSessionAuthorized());
  bt.playback = BtPlayback::Playing;
  state.observe(bt);
  assert(state.bluetoothSessionAuthorized());
  assert(state.bluetoothAudioOutputAllowed());
}
