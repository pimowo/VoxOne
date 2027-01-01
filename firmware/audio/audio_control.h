// Audio controller (M3b-1, M3b-2): the thread-safe seam between request sources (console, radio
// API) and the engine. Requests go into a bounded queue (never blocking, Busy when full); one
// owner task calls step(), which applies them in order, ticks the engine and publishes a
// snapshot copy. Only the owner task touches the engine/backend, so a new PLAY always replaces
// the previous session there: no parallel streams, no callbacks from a stale session.
// M3b-2: every accepted request gets a ticket (1, 2, ...); the snapshot reports how many were
// applied, so a caller knows when its request took effect (the result is the engine state, not
// the acceptance). A play carries an opaque tag (radio station id) published as sourceTag. Of
// several play/stop requests waiting in one step only the last is applied (the earlier ones
// are superseded: counted as applied, never connected), so a burst of next/play opens at most
// one stream.
// VOX-GEN2-13 (M4a): the output level is not queued. requestLevel() writes a "latest value"
// register (never Busy, still ticketed): several level requests before one step collapse into
// the last one and all their tickets count as applied in that step. Callers pass the final
// output level (audio/level_control maps the user scale, limit, MUTE and LINE). A transition
// request (output mode change) first sets the engine to 0 and applies the target
// kLevelTransitionMs later (controlled transient mute; the library ramps every change).
// Pure C++ (std::mutex), host-tested with threads; AudioService runs it in audioCtl.
#pragma once

#include <cstddef>
#include <cstdint>
#include <mutex>

#include "audio/audio_engine.h"

namespace voxone::audio {

class Controller {
 public:
  static constexpr size_t kQueueDepth = 4;
  static constexpr uint32_t kLevelTransitionMs = 300;

  explicit Controller(Engine& engine);

  // Validation happens here (BadUrl / BadVolume, nothing queued); otherwise None or Busy
  // (requestLevel: None or BadVolume, never Busy).
  // A play request is accepted without network: the engine waits for it (waiting_network).
  // ticket (optional) receives the request's ticket when accepted.
  // kind Media (GEN2-26, HA): finite media, URL up to kMediaUrlMax (audio_engine.h).
  Error requestPlay(const char* url, uint32_t tag = 0, uint32_t* ticket = nullptr, PlayKind kind = PlayKind::Stream);
  Error requestStop(uint32_t* ticket = nullptr);
  Error requestLevel(int percent, bool transition = false, uint32_t* ticket = nullptr);

  // Owner task only: apply queued requests, tick the engine when `tick` is set, publish.
  void step(uint32_t nowMs, bool tick);

  Snapshot snapshot() const;  // any task: latest published copy
  uint32_t applied() const;   // requests applied so far (tests, diagnostics)
  uint32_t superseded() const;  // play/stop requests replaced by a later one in the same step
  uint32_t levelsCoalesced() const;  // level requests replaced by a later one before a step

 private:
  enum class Kind : uint8_t { Play, Stop };
  struct Cmd {
    Kind kind = Kind::Stop;
    uint32_t tag = 0;
    PlayKind play = PlayKind::Stream;
    char url[kMediaUrlMax + 1] = {};
  };

  Error push(const Cmd& c, uint32_t* ticket);

  Engine& engine_;
  mutable std::mutex queueLock_;
  Cmd queue_[kQueueDepth];
  size_t head_ = 0;
  size_t count_ = 0;
  uint32_t accepted_ = 0;  // under queueLock_
  bool levelPending_ = false;  // level register, under queueLock_
  bool levelTransition_ = false;
  int levelValue_ = 0;
  uint32_t levelRequests_ = 0;  // level requests waiting in the register (1 + coalesced)
  mutable std::mutex snapLock_;
  Snapshot snap_;
  uint32_t applied_ = 0;
  uint32_t superseded_ = 0;
  uint32_t levelsCoalesced_ = 0;
  uint32_t tag_ = 0;  // owner task only
  int rampTarget_ = -1;  // owner task only: level applied at rampAtMs_ (-1 = none)
  uint32_t rampAtMs_ = 0;
};

}  // namespace voxone::audio
