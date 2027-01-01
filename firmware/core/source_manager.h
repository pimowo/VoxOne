// Source manager (VOX-GEN2-25, M4f): the one mechanism that decides which source plays, used by
// the device (UI Core), WWW and the API alike. Pure C++, host-tested (test/test_bt).
//
// Rules (UX_CONTRACT §7):
//   - Order Radio internetowe, VoxOneBT (then HA, DLNA, SD in later stages), no wrap; VoxOneBT is
//     listed only when this image has a module link and the module was identified as compatible
//     (or it is the active source): no placeholder entry (UX-SRC-005).
//   - Only an explicit select() switches; a phone connecting to VoxOneBT never does (UX-SRC-006).
//     Selecting the active source is a no-op (UX-SRC-003).
//   - Radio -> BT: the radio play intent is remembered and the radio is stopped at once; the BT
//     PCM route opens only while BT is active, the module is usable, a phone is connected and the
//     sample rate is known. Never two sources: the route is closed whenever any of that is false.
//   - BT -> Radio: the route is closed first; the radio resumes (its last station, as a new LIVE
//     connection) only if it was playing before and only after the audio task confirmed the
//     flush (or routeWaitMs passed), so no BT sample is left behind the radio (UX-SRC-007).
//   - Disconnect / module lost while BT is active: BT stays selected, the route closes.
//   - GEN2-26 Home Assistant (a plain source, listed after VoxOneBT when the image has it):
//     selecting it stops the radio (its play intent is remembered as for BT) or closes the BT
//     route; after BT it is switching() until the audio task confirmed the flush (routeWaitMs at
//     most), so HA media never starts over the BT buffer. Leaving it stops its media (haStop).
//     It never becomes active by itself (a media URL does not switch) and never switches back.
#pragma once

#include <cstdint>
#include <functional>
#include <vector>

#include "core/selection_session.h"

namespace voxone::core {

struct BtFacts {
  bool linked = false;        // this image drives a VoxOneBT link (board wiring)
  bool listed = false;        // identified as compatible at least once since boot
  bool usable = false;        // compatible, unity PCM confirmed, alive
  bool connected = false;     // a phone is connected
  uint32_t sampleRate = 0;    // negotiated A2DP rate, 0 = unknown
  uint32_t connectionSeq = 0; // connect / disconnect / reboot counter of the link
};

struct Route {
  bool on = false;
  uint32_t sampleRate = 0;
  uint32_t generation = 0;  // +1 on every change (the audio task flushes on a new generation)
};

struct SourcePorts {
  std::function<bool()> radioActive;  // the radio has a play request (playing, connecting, retrying)
  std::function<void()> radioStop;
  std::function<void()> radioResume;  // play the last station again
  std::function<void(const Route&)> route;  // BT PCM route request (audio task applies it)
  std::function<bool(uint32_t generation)> routeApplied;  // the audio task applied this generation
  bool homeAssistant = false;         // GEN2-26: this image has the Home Assistant source
  std::function<void()> haStop;       // stop HA media and clear its state (leaving HA)
};

enum class SelectResult : uint8_t { Changed, Unchanged, Unavailable, Busy };
const char* selectResultId(SelectResult r);  // "changed", "unchanged", "unavailable", "busy"

class SourceManager {
 public:
  static constexpr uint32_t kRouteWaitMs = 300;

  explicit SourceManager(SourcePorts ports) : ports_(std::move(ports)) {}

  SelectResult select(Source s, const BtFacts& bt, uint32_t nowMs);
  // Every loop: keeps the BT route in line with the facts, finishes a BT -> Radio switch.
  void tick(const BtFacts& bt, uint32_t nowMs);

  Source active() const { return active_; }
  bool switching() const { return resumePending_ || flushPending_; }
  std::vector<Source> available(const BtFacts& bt) const;
  const Route& route() const { return route_; }
  uint32_t switches() const { return switches_; }

 private:
  void setRoute(bool on, uint32_t rate);
  void leave(Source next);

  SourcePorts ports_;
  Source active_ = Source::Radio;
  bool radioWasPlaying_ = false;
  bool resumePending_ = false;
  uint32_t resumeGeneration_ = 0;
  uint32_t resumeSinceMs_ = 0;
  bool flushPending_ = false;      // BT -> HA: waiting for the route flush
  uint32_t flushGeneration_ = 0;
  uint32_t flushSinceMs_ = 0;
  uint32_t lastConnectionSeq_ = 0;
  Route route_;
  uint32_t switches_ = 0;
};

}  // namespace voxone::core
