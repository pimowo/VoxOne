// Local input on the ESP32-S3 (VOX-GEN2-21, M5b): a 1 ms sampling task feeds InputEngine with the
// pin levels (no ISR, no work in an interrupt); events wait in the bounded queue for the UI loop.
//
// Presence probe at start: A/B/KEY are read for a moment with the internal pull-down. A module
// on the connector has external pull-ups (HARDWARE_TARGETS), so its idle lines read high; lines
// that read low are open (nothing wired) and the local input stays off - floating lines would give
// phantom turns. POWER cannot be probed (internal pull-up, NO contact to GND): it is always active.
//
// Bench injection (VXIN1): a Script of synthetic levels replaces the pins for its duration, through
// the same engine and queue. It proves the logic and the event path on the device, not the wiring.
#pragma once

#include <cstdint>

#include "board/board.h"
#include "input/input_logic.h"

namespace voxone::input::esp {

struct ProbeResult {
  bool a = false, b = false, key = false;  // external pull-up seen (idle high with pull-down)
  bool power = false;                      // POWER reads released (high) with its pull-up
  bool present() const { return a && b && key; }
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

}  // namespace voxone::input::esp
