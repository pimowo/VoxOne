// Radio player (M3b-2, selection M4a/VOX-GEN2-13): play / resume / stop over the saved station
// list and the station selection session. Pure logic on top of the audio Controller (through
// AudioPort): it never owns the stream. Every audio request goes into the Controller queue (the
// single owner of the audio engine), so concurrent callers cannot open two streams; the outcome
// of a request is the published audio snapshot, not its acceptance. The output level is not
// here: audio/level_control (limit, MUTE, LINE).
//
// Rules (tests: test/test_radio, test/test_selection):
//   play(id)      unknown id -> NotFound; the same station already requested and live
//                 (pending, connecting, playing, retrying, waiting_network) -> Unchanged (no new
//                 session); otherwise a new session (also after error/idle) -> Accepted. An
//                 explicit play of a station is a choice: it closes an open selection.
//   resume()      PLAY without a station: the station played last (cursor) -> as play(id);
//                 none since boot or deleted -> NoMedia (UXD-059). The selection stays.
//   stop          active or pending stream -> Accepted; nothing to stop -> Unchanged. The
//                 selection stays (confirm afterwards starts the highlight, UX-LST-004).
//   selection     core::SelectionSession over the list (UX-LST-001…006): browse/next/previous/
//                 select only move the highlight (no audio request at all, no wrap); confirm
//                 plays the highlight (another station: Accepted; the station that is live:
//                 Unchanged, no new session; in STOP: Accepted) and closes the selection;
//                 cancel / timeout ("Czas powrotu", 0 = none) close it, the sound unchanged.
//                 Anchor: the active station, else the station played last. Sources without a
//                 list answer Unsupported (the API: unsupported_for_source).
//   Busy          the Controller queue is full: nothing changed (an open selection stays).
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
#include "core/selection_session.h"
#include "radio/station_store.h"

namespace voxone::radio {

class AudioPort {
 public:
  virtual ~AudioPort() = default;
  virtual audio::Error play(const char* url, uint32_t tag, uint32_t* ticket) = 0;
  virtual audio::Error stop(uint32_t* ticket) = 0;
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
  audio::Snapshot snapshot() override { return ctl_.snapshot(); }

 private:
  audio::Controller& ctl_;
};

// The station list as a selectable list (ids in list order).
class StationsList final : public core::SelectableList {
 public:
  explicit StationsList(const StationList& list) : list_(list) {}
  size_t size() const override { return list_.size(); }
  uint32_t idAt(size_t index) const override { return list_.items()[index].id; }
  int indexOf(uint32_t id) const override { return list_.indexOf(id); }

 private:
  const StationList& list_;
};

enum class PlayStatus : uint8_t {
  Accepted,
  Unchanged,
  NoStations,
  NotFound,
  Busy,
  Unavailable,
  NoMedia,      // resume: nothing played since boot (or that station was deleted)
  NoSelection,  // confirm: no open selection
  Unsupported,  // confirm: source without a list
};
const char* playStatusId(PlayStatus s);

struct PlayOutcome {
  PlayStatus status = PlayStatus::Unavailable;
  uint32_t ticket = 0;     // Accepted: the Controller ticket (done when requestsApplied >= ticket)
  uint32_t stationId = 0;  // the target station
};

enum class SelectStatus : uint8_t {
  Moved,        // highlight changed or a selection was opened
  AtEdge,       // first/last station (or browse on an open selection): highlight unchanged
  Cancelled,    // cancel closed the selection
  Unchanged,    // cancel without an open selection
  NoStations,   // empty list
  NotFound,     // select: unknown station id
  Unsupported,  // source without a list
  Unavailable,  // no audio service
};
const char* selectStatusId(SelectStatus s);

struct SelectionView {
  bool open = false;
  core::Source source = core::Source::None;
  uint32_t stationId = 0;  // highlighted station (0 = closed)
  int index = -1;          // its position in the list
  uint32_t count = 0;      // stations in the list
  uint32_t timeoutMs = 0;  // "Czas powrotu" (0 = no timeout)
  uint32_t leftMs = 0;     // until the timeout (0 = closed or no timeout)
  uint32_t opened = 0;     // selections opened since boot
  core::CloseReason lastClose = core::CloseReason::None;
  uint32_t lastEventMs = 0;  // last open/move/select (timeout restart); not part of the JSON
};

struct SelectOutcome {
  SelectStatus status = SelectStatus::Unavailable;
  SelectionView selection;
};

class RadioPlayer {
 public:
  RadioPlayer(const StationStore& stations, AudioPort* audio) : stations_(stations), audio_(audio) {}

  bool available() const { return audio_ != nullptr; }
  PlayOutcome play(uint32_t id);
  PlayOutcome resume();
  PlayOutcome stop();
  uint32_t activeStation();
  uint32_t cursor();  // station played last (0 = none since boot)

  // Selection: `source` is the active source, timeoutMs the "Czas powrotu" (0 = none).
  SelectOutcome browse(core::Source source, uint32_t nowMs, uint32_t timeoutMs);
  SelectOutcome move(core::Source source, int dir, uint32_t nowMs, uint32_t timeoutMs);
  SelectOutcome select(core::Source source, uint32_t id, uint32_t nowMs, uint32_t timeoutMs);
  SelectOutcome cancel(core::Source source, uint32_t nowMs, uint32_t timeoutMs);
  PlayOutcome confirm(core::Source source, uint32_t nowMs, uint32_t timeoutMs);
  SelectionView selection(core::Source source, uint32_t nowMs, uint32_t timeoutMs);
  // Applies the timeout and list/source rules. True when the selection was closed since the last
  // tick (by this refresh or by any other call, e.g. a GET that saw the timeout first); reason
  // receives the latest close reason (console log).
  bool tick(core::Source source, uint32_t nowMs, uint32_t timeoutMs, core::CloseReason* reason = nullptr);

 private:
  PlayOutcome start(const Station& s);
  uint32_t activeLocked(const audio::Snapshot& snap) const;
  bool pending(const audio::Snapshot& snap) const;
  uint32_t anchorLocked();
  SelectionView viewLocked(uint32_t nowMs, uint32_t timeoutMs) const;
  void refreshLocked(core::Source source, uint32_t nowMs, uint32_t timeoutMs);

  const StationStore& stations_;
  AudioPort* audio_;
  std::mutex lock_;
  core::SelectionSession session_;
  uint32_t reportedCloses_ = 0;  // session_.closes() at the last tick
  uint32_t cursor_ = 0;          // last station the radio played (resume, selection anchor)
  uint32_t pendingStation_ = 0;  // station of the last radio play (0 after a radio stop)
  uint32_t pendingTicket_ = 0;   // ticket of that play/stop (0 = none yet)
};

}  // namespace voxone::radio
