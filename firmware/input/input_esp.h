// Local input on the ESP32-S3 (VOX-GEN2-21, M5b): a 1 ms sampling task feeds InputEngine with the
// pin levels (no ISR, no work in an interrupt); events wait in the bounded queue for the UI loop.
//
// Presence probe at start (G2-INPUT-L0): A/B/KEY are each read once with the internal pull-down
// and once with the pull-up (input_logic.h, probeLine). A module on the connector holds its lines
// (external pull-ups, HARDWARE_TARGETS, or a contact closed to GND - an EC11 may rest with A or B
// closed), so each reads the same both times, whatever its level; an open line follows the pull
// and the local input stays off - floating lines would give phantom turns. Before 2.0.8 the probe
// required all three lines high, so an EC11 resting with one contact closed switched the encoder
// off for the whole session. POWER cannot be probed (internal pull-up, NO contact to GND): it is
// always active.
//
// Bench injection (VXIN1): a Script of synthetic levels replaces the pins for its duration, through
// the same engine and queue. It proves the logic and the event path on the device, not the wiring.
#pragma once

#include <cstdint>

#include "board/board.h"
#include "input/input_logic.h"

namespace voxone::input::esp {

struct ProbeResult {
  LineProbe a = LineProbe::Open, b = LineProbe::Open, key = LineProbe::Open;
  bool power = false;  // POWER reads released (high) with its pull-up
  bool present() const { return modulePresent(a, b, key); }
};

// kind: the effective hardware-config input. Returns false when the task could not start.
bool start(const LocalInputPins& pins, Kind kind);
bool running();
InputEngine* engine();
const ProbeResult& probe();
Kind requestedKind();
Kind activeKind();  // None when the probe found no module: the pins are not read (POWER is)

bool inject(const Script& s);  // false while another injection runs
bool injecting();
uint32_t injected();           // finished injections

#if VOXONE_BENCH_PROVISIONING
// Bench-only pin diagnostics (VXIN1 probe / watch, G2-INPUT-L0). Not built into the control image.
// probe: each of A/B/KEY/POWER read with the internal pull-down, with the pull-up and as a plain
// input (8 samples each, count of highs); the pins are put back in their run mode afterwards.
struct PullRead {
  uint8_t down = 0, up = 0, plain = 0;  // highs out of kPullSamples
};
constexpr uint8_t kPullSamples = 8;
struct PinMatrix {
  PullRead a, b, key, power;
};
PinMatrix pullMatrix();

// watch: for `ms` the sampling task also records the raw pin levels (whatever the active kind):
// transitions per line, the shortest stable run per line, time spent in each A/B state and the
// first kMaxEdges edges with their time; the events the engine emitted meanwhile are counted.
struct Edge {
  uint32_t ms;   // since the watch start
  uint8_t line;  // 0 A, 1 B, 2 KEY, 3 POWER
  uint8_t level;
};
struct Watch {
  static constexpr size_t kMaxEdges = 96;
  uint32_t durationMs = 0, samples = 0;
  uint32_t transitions[4] = {};
  uint32_t shortestRunMs[4] = {};  // 0 = no complete run (fewer than two edges)
  uint32_t stateMs[4] = {};        // A/B state (A<<1 | B) dwell
  uint8_t startLevels = 0, endLevels = 0;  // bit 0 A, 1 B, 2 KEY, 3 POWER
  uint32_t eventsBefore = 0, eventsAfter = 0, invalidBefore = 0, invalidAfter = 0;
  Edge edges[kMaxEdges] = {};
  size_t edgeCount = 0;
};
bool watchStart(uint32_t ms);  // false while a watch or an injection runs
bool watchRunning();
bool watchTakeResult(Watch& out);  // true once per finished watch
#endif

}  // namespace voxone::input::esp
