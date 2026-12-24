// Audio controller (M3b-1): the thread-safe seam between request sources (console, later the
// API/UI) and the engine. Requests go into a bounded queue (never blocking, Busy when full);
// one owner task calls step(), which applies them in order, ticks the engine and publishes a
// snapshot copy. Only the owner task touches the engine/backend, so a new PLAY always replaces
// the previous session there: no parallel streams, no callbacks from a stale session.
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
  Error requestPlay(const char* url);
  Error requestStop();
  Error requestVolume(int percent);

  // Owner task only: apply queued requests, tick the engine when `tick` is set, publish.
  void step(uint32_t nowMs, bool tick);

  Snapshot snapshot() const;  // any task: latest published copy
  uint32_t applied() const;   // requests applied so far (tests, diagnostics)

 private:
  enum class Kind : uint8_t { Play, Stop, Volume };
  struct Cmd {
    Kind kind = Kind::Stop;
    int volume = 0;
    char url[kUrlMax + 1] = {};
  };

  Error push(const Cmd& c);
  bool pop(Cmd& out);

  Engine& engine_;
  mutable std::mutex queueLock_;
  Cmd queue_[kQueueDepth];
  size_t head_ = 0;
  size_t count_ = 0;
  mutable std::mutex snapLock_;
  Snapshot snap_;
  uint32_t applied_ = 0;
};

}  // namespace voxone::audio
