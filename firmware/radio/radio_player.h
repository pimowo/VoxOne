// Radio player (M3b-2): play / next / previous / stop / volume over the saved station list.
// Pure logic on top of the audio Controller (through AudioPort): it never owns the stream. Every
// request goes into the Controller queue (the single owner of the audio engine), so concurrent
// callers cannot open two streams; the outcome of a request is the published audio snapshot,
// not its acceptance.
//
// Rules (tests: test/test_radio):
//   play(id)      unknown id -> NotFound; the same station already requested and live
//                 (pending, connecting, playing, retrying, waiting_network) -> Unchanged (no new
//                 session); otherwise a new session (also after error/idle) -> Accepted.
//   next/previous follow the list order and wrap around (last -> first, first -> last). The
//                 anchor is the station the radio requested last (cursor); if it was deleted
//                 or never set, the station of the active stream; else next starts at the first
//                 and previous at the last entry. Empty list -> NoStations.
//   stop          active or pending stream -> Accepted; nothing to stop -> Unchanged.
//   volume        integer 0..100 (else BadVolume), applied by the engine (backend limits).
//   Busy          the Controller queue is full: nothing changed, try again.
//   activeStation the station of the requested/active stream: the pending request until the
//                 Controller applied it, then the published sourceTag (0 = none or a stream not
//                 started by the radio, e.g. the bench console).
// Stations are only played from the validated list: there is no way to play an arbitrary URL.
// Thread-safe (one mutex); the station list itself is read under the caller's API lock.
#pragma once

#include <cstdint>
#include <mutex>

#include "audio/audio_control.h"
#include "audio/audio_engine.h"
#include "radio/station_store.h"

namespace voxone::radio {

class AudioPort {
 public:
  virtual ~AudioPort() = default;
  virtual audio::Error play(const char* url, uint32_t tag, uint32_t* ticket) = 0;
  virtual audio::Error stop(uint32_t* ticket) = 0;
  virtual audio::Error volume(int percent, uint32_t* ticket) = 0;
  virtual audio::Snapshot snapshot() = 0;
};

// AudioPort over a Controller (host server, tests); the device uses the AudioService facade.
class ControllerPort final : public AudioPort {
 public:
  explicit ControllerPort(audio::Controller& ctl) : ctl_(ctl) {}
  audio::Error play(const char* url, uint32_t tag, uint32_t* ticket) override {
    return ctl_.requestPlay(url, tag, ticket);
  }
  audio::Error stop(uint32_t* ticket) override { return ctl_.requestStop(ticket); }
  audio::Error volume(int percent, uint32_t* ticket) override { return ctl_.requestVolume(percent, ticket); }
  audio::Snapshot snapshot() override { return ctl_.snapshot(); }

 private:
  audio::Controller& ctl_;
};

enum class PlayStatus : uint8_t { Accepted, Unchanged, NoStations, NotFound, Busy, BadVolume, Unavailable };
const char* playStatusId(PlayStatus s);

struct PlayOutcome {
  PlayStatus status = PlayStatus::Unavailable;
  uint32_t ticket = 0;     // Accepted: the Controller ticket (done when requestsApplied >= ticket)
  uint32_t stationId = 0;  // play/next/previous: the target station
};

class RadioPlayer {
 public:
  RadioPlayer(const StationStore& stations, AudioPort* audio) : stations_(stations), audio_(audio) {}

  bool available() const { return audio_ != nullptr; }
  PlayOutcome play(uint32_t id);
  PlayOutcome next();
  PlayOutcome previous();
  PlayOutcome stop();
  PlayOutcome volume(int64_t percent);
  uint32_t activeStation();
  uint32_t cursor();

 private:
  PlayOutcome start(const Station& s);
  PlayOutcome move(int dir);
  uint32_t activeLocked(const audio::Snapshot& snap) const;
  bool pending(const audio::Snapshot& snap) const;

  const StationStore& stations_;
  AudioPort* audio_;
  std::mutex lock_;
  uint32_t cursor_ = 0;          // last station the radio requested (next/previous anchor)
  uint32_t pendingStation_ = 0;  // station of the last radio play (0 after a radio stop)
  uint32_t pendingTicket_ = 0;   // ticket of that play/stop (0 = none yet)
};

}  // namespace voxone::radio
