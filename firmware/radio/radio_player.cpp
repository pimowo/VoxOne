#include "radio/radio_player.h"

namespace voxone::radio {

namespace {

bool live(audio::State s) {
  return s == audio::State::Connecting || s == audio::State::Playing || s == audio::State::Retrying ||
         s == audio::State::WaitingNetwork;
}

PlayStatus fromAudio(audio::Error e) {
  switch (e) {
    case audio::Error::None:
      return PlayStatus::Accepted;
    case audio::Error::Busy:
      return PlayStatus::Busy;
    default:
      return PlayStatus::Unavailable;  // BadUrl cannot happen: saved URLs passed checkUrl
  }
}

}  // namespace

const char* playStatusId(PlayStatus s) {
  switch (s) {
    case PlayStatus::Accepted:
      return "accepted";
    case PlayStatus::Unchanged:
      return "unchanged";
    case PlayStatus::NoStations:
      return "no_stations";
    case PlayStatus::NotFound:
      return "station_not_found";
    case PlayStatus::Busy:
      return "busy";
    case PlayStatus::Unavailable:
      return "audio_unavailable";
    case PlayStatus::NoMedia:
      return "no_media";
    case PlayStatus::NoSelection:
      return "no_selection";
    case PlayStatus::Unsupported:
      return "unsupported_for_source";
  }
  return "unknown";
}

const char* selectStatusId(SelectStatus s) {
  switch (s) {
    case SelectStatus::Moved:
      return "moved";
    case SelectStatus::AtEdge:
      return "at_edge";
    case SelectStatus::Cancelled:
      return "cancelled";
    case SelectStatus::Unchanged:
      return "unchanged";
    case SelectStatus::NoStations:
      return "no_stations";
    case SelectStatus::NotFound:
      return "station_not_found";
    case SelectStatus::Unsupported:
      return "unsupported_for_source";
    case SelectStatus::Unavailable:
      return "audio_unavailable";
  }
  return "unknown";
}

// The radio's last play/stop is still waiting in the Controller queue.
bool RadioPlayer::pending(const audio::Snapshot& snap) const {
  return pendingTicket_ != 0 && static_cast<int32_t>(snap.requestsApplied - pendingTicket_) < 0;
}

uint32_t RadioPlayer::activeLocked(const audio::Snapshot& snap) const {
  if (pending(snap)) return pendingStation_;
  return snap.hasSource ? snap.sourceTag : 0;
}

uint32_t RadioPlayer::activeStation() {
  if (audio_ == nullptr) return 0;
  std::lock_guard<std::mutex> g(lock_);
  return logical(activeLocked(audio_->snapshot()));
}

uint32_t RadioPlayer::cursor() {
  std::lock_guard<std::mutex> g(lock_);
  return logical(cursor_);
}

bool RadioPlayer::temporaryActive() {
  if (audio_ == nullptr) return false;
  std::lock_guard<std::mutex> g(lock_);
  return activeLocked(audio_->snapshot()) == kTemporaryTag && adopted_ == 0;
}

bool RadioPlayer::resumable() {
  std::lock_guard<std::mutex> g(lock_);
  if (cursor_ == kTemporaryTag) return !tempUrl_.empty();
  return cursor_ != 0 && stations_.list().find(cursor_) != nullptr;
}

void RadioPlayer::dropTemporary() {
  tempName_.clear();
  tempUrl_.clear();
  adopted_ = 0;
}

PlayOutcome RadioPlayer::start(const Station& s) {
  PlayOutcome o;
  o.stationId = s.id;
  const audio::Snapshot snap = audio_->snapshot();
  if (logical(activeLocked(snap)) == s.id && (pending(snap) || live(snap.state))) {
    cursor_ = s.id;
    o.status = PlayStatus::Unchanged;
    return o;
  }
  o.status = fromAudio(audio_->play(s.url.c_str(), s.id, &o.ticket));
  if (o.status == PlayStatus::Accepted) {
    cursor_ = s.id;
    pendingStation_ = s.id;
    pendingTicket_ = o.ticket;
    dropTemporary();  // a saved station replaced the temporary stream
  }
  return o;
}

PlayOutcome RadioPlayer::playTemporary(const std::string& name, const std::string& url) {
  if (audio_ == nullptr) return {};
  std::lock_guard<std::mutex> g(lock_);
  if (checkName(name) != StationError::None || checkUrl(url) != StationError::None) {
    return {PlayStatus::NotFound, 0, 0};
  }
  PlayOutcome o;
  for (const Station& st : stations_.list().items()) {
    if (st.url != url) continue;
    o = start(st);  // already saved: its stable id, never a second entry
    if (o.status == PlayStatus::Accepted || o.status == PlayStatus::Unchanged) {
      session_.close(core::CloseReason::Confirmed);
    }
    return o;
  }
  const audio::Snapshot snap = audio_->snapshot();
  if (activeLocked(snap) == kTemporaryTag && adopted_ == 0 && tempUrl_ == url && (pending(snap) || live(snap.state))) {
    cursor_ = kTemporaryTag;
    o.status = PlayStatus::Unchanged;
    session_.close(core::CloseReason::Confirmed);
    return o;
  }
  o.status = fromAudio(audio_->play(url.c_str(), kTemporaryTag, &o.ticket));
  if (o.status == PlayStatus::Accepted) {
    tempName_ = name;
    tempUrl_ = url;
    adopted_ = 0;
    cursor_ = kTemporaryTag;
    pendingStation_ = kTemporaryTag;
    pendingTicket_ = o.ticket;
    session_.close(core::CloseReason::Confirmed);
  }
  return o;
}

bool RadioPlayer::adopt(uint32_t id, const std::string& url) {
  std::lock_guard<std::mutex> g(lock_);
  if (id == 0 || id == kTemporaryTag || tempUrl_.empty() || tempUrl_ != url || adopted_ != 0) return false;
  adopted_ = id;
  if (cursor_ == kTemporaryTag) cursor_ = id;
  return true;
}

NowPlaying RadioPlayer::nowPlaying(const audio::Snapshot& snap, const StationList& list) {
  std::lock_guard<std::mutex> g(lock_);
  NowPlaying n;
  uint32_t id = snap.sourceTag;
  if (id == kTemporaryTag) {
    if (adopted_ == 0) {
      n.temporary = !tempName_.empty();
      n.name = tempName_;
      return n;
    }
    id = adopted_;
  }
  const Station* st = id != 0 ? list.find(id) : nullptr;
  if (st != nullptr) {
    n.stationId = id;
    n.name = st->name;
  }
  return n;
}

PlayOutcome RadioPlayer::play(uint32_t id) {
  if (audio_ == nullptr) return {};
  std::lock_guard<std::mutex> g(lock_);
  const Station* s = stations_.list().find(id);
  if (s == nullptr) return {PlayStatus::NotFound, 0, id};
  const PlayOutcome o = start(*s);
  if (o.status == PlayStatus::Accepted || o.status == PlayStatus::Unchanged) {
    session_.close(core::CloseReason::Confirmed);
  }
  return o;
}

PlayOutcome RadioPlayer::resume() {
  if (audio_ == nullptr) return {};
  std::lock_guard<std::mutex> g(lock_);
  if (cursor_ == kTemporaryTag) {  // the temporary station is the current radio (M4d)
    if (tempUrl_.empty()) return {PlayStatus::NoMedia, 0, 0};
    const audio::Snapshot snap = audio_->snapshot();
    PlayOutcome o;
    if (activeLocked(snap) == kTemporaryTag && (pending(snap) || live(snap.state))) {
      o.status = PlayStatus::Unchanged;
      return o;
    }
    o.status = fromAudio(audio_->play(tempUrl_.c_str(), kTemporaryTag, &o.ticket));
    if (o.status == PlayStatus::Accepted) {
      pendingStation_ = kTemporaryTag;
      pendingTicket_ = o.ticket;
    }
    return o;
  }
  const Station* s = cursor_ != 0 ? stations_.list().find(cursor_) : nullptr;
  if (s == nullptr) return {PlayStatus::NoMedia, 0, 0};
  return start(*s);
}

PlayOutcome RadioPlayer::stop() {
  if (audio_ == nullptr) return {};
  std::lock_guard<std::mutex> g(lock_);
  const audio::Snapshot snap = audio_->snapshot();
  PlayOutcome o;
  if (!snap.hasSource && !(pending(snap) && pendingStation_ != 0)) {
    o.status = PlayStatus::Unchanged;
    return o;
  }
  o.status = fromAudio(audio_->stop(&o.ticket));
  if (o.status == PlayStatus::Accepted) {
    pendingStation_ = 0;
    pendingTicket_ = o.ticket;
  }
  return o;
}

// ---- selection: never an audio request except in confirm ----

uint32_t RadioPlayer::anchorLocked() {
  const uint32_t active = logical(activeLocked(audio_->snapshot()));
  return active != 0 ? active : logical(cursor_);
}

void RadioPlayer::refreshLocked(core::Source source, uint32_t nowMs, uint32_t timeoutMs) {
  session_.refresh(StationsList(stations_.list()), source, nowMs, timeoutMs);
}

SelectionView RadioPlayer::viewLocked(uint32_t nowMs, uint32_t timeoutMs) const {
  SelectionView v;
  v.open = session_.isOpen();
  v.source = session_.source();
  v.stationId = session_.highlighted();
  v.index = v.open ? stations_.list().indexOf(v.stationId) : -1;
  v.count = static_cast<uint32_t>(stations_.list().size());
  v.timeoutMs = timeoutMs;
  v.leftMs = session_.leftMs(nowMs, timeoutMs);
  v.opened = session_.opened();
  v.lastClose = session_.lastClose();
  v.lastEventMs = session_.lastEventMs();
  return v;
}

namespace {

SelectStatus fromMove(core::MoveResult r) {
  switch (r) {
    case core::MoveResult::Moved:
      return SelectStatus::Moved;
    case core::MoveResult::AtEdge:
      return SelectStatus::AtEdge;
    case core::MoveResult::Empty:
      return SelectStatus::NoStations;
    case core::MoveResult::Unsupported:
      break;
  }
  return SelectStatus::Unsupported;
}

}  // namespace

SelectOutcome RadioPlayer::browse(core::Source source, uint32_t nowMs, uint32_t timeoutMs) {
  if (audio_ == nullptr) return {};
  std::lock_guard<std::mutex> g(lock_);
  refreshLocked(source, nowMs, timeoutMs);
  SelectOutcome o;
  o.status = fromMove(session_.open(StationsList(stations_.list()), source, anchorLocked(), nowMs));
  o.selection = viewLocked(nowMs, timeoutMs);
  return o;
}

SelectOutcome RadioPlayer::move(core::Source source, int dir, uint32_t nowMs, uint32_t timeoutMs) {
  if (audio_ == nullptr) return {};
  std::lock_guard<std::mutex> g(lock_);
  refreshLocked(source, nowMs, timeoutMs);
  SelectOutcome o;
  o.status = fromMove(session_.move(StationsList(stations_.list()), source, dir, anchorLocked(), nowMs));
  o.selection = viewLocked(nowMs, timeoutMs);
  return o;
}

SelectOutcome RadioPlayer::select(core::Source source, uint32_t id, uint32_t nowMs, uint32_t timeoutMs) {
  if (audio_ == nullptr) return {};
  std::lock_guard<std::mutex> g(lock_);
  refreshLocked(source, nowMs, timeoutMs);
  SelectOutcome o;
  const StationsList list(stations_.list());
  if (!core::sourceHasList(source)) {
    o.status = SelectStatus::Unsupported;
  } else if (list.size() == 0) {
    o.status = SelectStatus::NoStations;
  } else if (session_.isOpen() && session_.highlighted() == id) {
    session_.select(list, source, id, nowMs);  // restarts the timeout
    o.status = SelectStatus::AtEdge;
  } else {
    o.status = session_.select(list, source, id, nowMs) ? SelectStatus::Moved : SelectStatus::NotFound;
  }
  o.selection = viewLocked(nowMs, timeoutMs);
  return o;
}

SelectOutcome RadioPlayer::cancel(core::Source source, uint32_t nowMs, uint32_t timeoutMs) {
  if (audio_ == nullptr) return {};
  std::lock_guard<std::mutex> g(lock_);
  refreshLocked(source, nowMs, timeoutMs);
  SelectOutcome o;
  if (!core::sourceHasList(source)) {
    o.status = SelectStatus::Unsupported;
  } else if (session_.isOpen()) {
    session_.close(core::CloseReason::Cancelled);
    o.status = SelectStatus::Cancelled;
  } else {
    o.status = SelectStatus::Unchanged;
  }
  o.selection = viewLocked(nowMs, timeoutMs);
  return o;
}

PlayOutcome RadioPlayer::confirm(core::Source source, uint32_t nowMs, uint32_t timeoutMs) {
  if (audio_ == nullptr) return {};
  std::lock_guard<std::mutex> g(lock_);
  if (!core::sourceHasList(source)) return {PlayStatus::Unsupported, 0, 0};
  refreshLocked(source, nowMs, timeoutMs);
  if (!session_.isOpen()) return {PlayStatus::NoSelection, 0, 0};
  const Station* s = stations_.list().find(session_.highlighted());
  if (s == nullptr) return {PlayStatus::NoSelection, 0, 0};  // refresh closes it; defensive
  const PlayOutcome o = start(*s);
  if (o.status != PlayStatus::Busy) session_.close(core::CloseReason::Confirmed);
  return o;
}

SelectionView RadioPlayer::selection(core::Source source, uint32_t nowMs, uint32_t timeoutMs) {
  std::lock_guard<std::mutex> g(lock_);
  refreshLocked(source, nowMs, timeoutMs);
  return viewLocked(nowMs, timeoutMs);
}

bool RadioPlayer::tick(core::Source source, uint32_t nowMs, uint32_t timeoutMs, core::CloseReason* reason) {
  std::lock_guard<std::mutex> g(lock_);
  refreshLocked(source, nowMs, timeoutMs);
  if (session_.closes() == reportedCloses_) return false;
  reportedCloses_ = session_.closes();
  if (reason != nullptr) *reason = session_.lastClose();
  return true;
}

}  // namespace voxone::radio
