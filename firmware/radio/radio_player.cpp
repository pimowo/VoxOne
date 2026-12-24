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
    case audio::Error::BadVolume:
      return PlayStatus::BadVolume;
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
    case PlayStatus::BadVolume:
      return "invalid_volume";
    case PlayStatus::Unavailable:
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
  return activeLocked(audio_->snapshot());
}

uint32_t RadioPlayer::cursor() {
  std::lock_guard<std::mutex> g(lock_);
  return cursor_;
}

PlayOutcome RadioPlayer::start(const Station& s) {
  PlayOutcome o;
  o.stationId = s.id;
  const audio::Snapshot snap = audio_->snapshot();
  if (activeLocked(snap) == s.id && (pending(snap) || live(snap.state))) {
    cursor_ = s.id;
    o.status = PlayStatus::Unchanged;
    return o;
  }
  o.status = fromAudio(audio_->play(s.url.c_str(), s.id, &o.ticket));
  if (o.status == PlayStatus::Accepted) {
    cursor_ = s.id;
    pendingStation_ = s.id;
    pendingTicket_ = o.ticket;
  }
  return o;
}

PlayOutcome RadioPlayer::play(uint32_t id) {
  if (audio_ == nullptr) return {};
  std::lock_guard<std::mutex> g(lock_);
  const Station* s = stations_.list().find(id);
  if (s == nullptr) return {PlayStatus::NotFound, 0, id};
  return start(*s);
}

PlayOutcome RadioPlayer::move(int dir) {
  const StationList& list = stations_.list();
  if (list.empty()) return {PlayStatus::NoStations, 0, 0};
  int at = list.indexOf(cursor_);
  if (at < 0) at = list.indexOf(activeLocked(audio_->snapshot()));
  const int n = static_cast<int>(list.size());
  int target;
  if (at < 0) {
    target = dir > 0 ? 0 : n - 1;
  } else {
    target = ((at + dir) % n + n) % n;
  }
  return start(list.items()[static_cast<size_t>(target)]);
}

PlayOutcome RadioPlayer::next() {
  if (audio_ == nullptr) return {};
  std::lock_guard<std::mutex> g(lock_);
  return move(1);
}

PlayOutcome RadioPlayer::previous() {
  if (audio_ == nullptr) return {};
  std::lock_guard<std::mutex> g(lock_);
  return move(-1);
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

PlayOutcome RadioPlayer::volume(int64_t percent) {
  if (audio_ == nullptr) return {};
  if (percent < 0 || percent > 100) return {PlayStatus::BadVolume, 0, 0};
  std::lock_guard<std::mutex> g(lock_);
  PlayOutcome o;
  o.status = fromAudio(audio_->volume(static_cast<int>(percent), &o.ticket));
  return o;
}

}  // namespace voxone::radio
