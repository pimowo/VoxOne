#include <assert.h>
#include <initializer_list>

#include "../src/core/bt_audio_route_state.h"

int main() {
  const auto startup = btAudioRouteTarget(false, false, false, 0, 44100);
  assert(startup.radioOutput && !startup.btOutput);

  const auto connected = btAudioRouteTarget(true, true, true, 44100, 32000);
  assert(!connected.radioOutput && connected.btOutput);
  assert(connected.outputRate == 44100);

  const auto paused = btAudioRouteTarget(true, false, true, 44100, 32000);
  assert(!paused.btOutput && !paused.radioOutput && paused.outputRate == 0);

  const auto rateChanged = btAudioRouteTarget(true, true, true, 48000, 32000);
  assert(rateChanged.outputRate == 48000);

  const auto rxStopped = btAudioRouteTarget(true, true, false, 44100, 32000);
  assert(!rxStopped.radioOutput && !rxStopped.btOutput);
  assert(rxStopped.outputRate == 0);

  const auto disconnected = btAudioRouteTarget(false, false, false, 0, 32000);
  assert(disconnected.radioOutput && !disconnected.btOutput);
  assert(disconnected.outputRate == 32000);

  const auto noSource = btAudioRouteTarget(false, false, false, 0, 0);
  assert(!noSource.radioOutput && !noSource.btOutput);
  assert(noSource.outputRate == 0);

  // A queued DLNA/SD file has no sample rate until its first decoded frame.
  const auto pendingFile = btAudioRouteTarget(false, false, false, 0, 0, true);
  assert(pendingFile.radioOutput && !pendingFile.btOutput &&
         pendingFile.outputRate == 0);
  const auto cancelledFile = btAudioRouteTarget(false, false, false, 0, 0, false);
  assert(!cancelledFile.radioOutput && !cancelledFile.btOutput);

  const auto manualRadio = btAudioRouteTarget(false, true, true, 44100, 32000);
  assert(manualRadio.radioOutput && !manualRadio.btOutput);

  // The physical stream may start before AVRCP catches up. Routing depends
  // only on selection, RX readiness, sample rate and observed PCM activity.
  const auto delayedAvrcp =
      btAudioRouteTarget(true, true, true, 48000, 44100);
  assert(delayedAvrcp.btOutput && delayedAvrcp.outputRate == 48000);

  for (bool selected : {false, true}) {
    for (bool running : {false, true}) {
      const auto state = btAudioRouteTarget(selected, true, running, 44100, 32000);
      assert(!(state.radioOutput && state.btOutput));
    }
  }
}
