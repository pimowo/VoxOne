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

  explicit Controller(Engine& engine);

  // Validation happens here (BadUrl / BadVolume, nothing queued); otherwise None or Busy.
  // A play request is accepted without network: the engine waits for it (waiting_network).
  // ticket (optional) receives the request's ticket when accepted.
  Error requestPlay(const char* url, uint32_t tag = 0, uint32_t* ticket = nullptr);
  Error requestStop(uint32_t* ticket = nullptr);
  Error requestVolume(int percent, uint32_t* ticket = nullptr);

  // Owner task only: apply queued requests, tick the engine when `tick` is set, publish.
  void step(uint32_t nowMs, bool tick);

  Snapshot snapshot() const;  // any task: latest published copy
  uint32_t applied() const;   // requests applied so far (tests, diagnostics)
  uint32_t superseded() const;  // play/stop requests replaced by a later one in the same step

 private:
  enum class Kind : uint8_t { Play, Stop, Volume };
  struct Cmd {
    Kind kind = Kind::Stop;
    int volume = 0;
    uint32_t tag = 0;
    char url[kUrlMax + 1] = {};
  };

  Error push(const Cmd& c, uint32_t* ticket);
  bool pop(Cmd& out);

  Engine& engine_;
  mutable std::mutex queueLock_;
  Cmd queue_[kQueueDepth];
  size_t head_ = 0;
  size_t count_ = 0;
  uint32_t accepted_ = 0;  // under queueLock_
  mutable std::mutex snapLock_;
  Snapshot snap_;
  uint32_t applied_ = 0;
  uint32_t superseded_ = 0;
  uint32_t tag_ = 0;  // owner task only
};

}  // namespace voxone::audio
