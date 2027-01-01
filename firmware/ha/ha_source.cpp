#include "ha/ha_source.h"

#include <cstring>

#include "net/wifi_config.h"

namespace voxone::ha {

namespace {

bool startsWithNoCase(const std::string& s, const char* prefix) {
  const size_t n = std::strlen(prefix);
  if (s.size() < n) return false;
  for (size_t i = 0; i < n; ++i) {
    char c = s[i];
    if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    if (c != prefix[i]) return false;
  }
  return true;
}

bool okText(const std::string& s, size_t max) { return s.size() <= max && net::validUtf8Text(s); }

bool okContentType(const std::string& s) {
  if (s.size() > kContentTypeMax) return false;
  for (const char c : s) {
    if (c < 0x20 || c >= 0x7F) return false;
  }
  return true;
}

// "host[:port]" of an already validated URL (scheme and path dropped).
std::string hostOf(const std::string& url) {
  const size_t start = url.find("://");
  if (start == std::string::npos) return "";
  const size_t from = start + 3;
  const size_t end = url.find_first_of("/?#", from);
  std::string h = url.substr(from, end == std::string::npos ? std::string::npos : end - from);
  if (h.size() > kHostMax) h.resize(kHostMax);
  return h;
}

bool liveState(audio::State s) {
  return s == audio::State::Connecting || s == audio::State::Playing || s == audio::State::Retrying ||
         s == audio::State::WaitingNetwork;
}

}  // namespace

const char* stateId(State s) {
  switch (s) {
    case State::Idle: return "idle";
    case State::Connecting: return "connecting";
    case State::Playing: return "playing";
    case State::Finished: return "finished";
    case State::Error: return "error";
  }
  return "idle";
}

const char* mediaCheckId(MediaCheck c) {
  switch (c) {
    case MediaCheck::Ok: return "ok";
    case MediaCheck::InvalidUrl: return "invalid_url";
    case MediaCheck::UserInfo: return "url_userinfo";
    case MediaCheck::InvalidText: return "invalid_text";
  }
  return "invalid_url";
}

const char* statusId(Status s) {
  switch (s) {
    case Status::Accepted: return "accepted";
    case Status::Unchanged: return "unchanged";
    case Status::NoMedia: return "no_media";
    case Status::Busy: return "busy";
    case Status::Unavailable: return "unavailable";
    case Status::Invalid: return "invalid";
  }
  return "unavailable";
}

MediaCheck checkMedia(const Media& m, const char** field) {
  const char* f = "url";
  MediaCheck r = MediaCheck::Ok;
  if (!audio::validUrl(m.url.c_str(), audio::kMediaUrlMax) || m.url.size() != std::strlen(m.url.c_str())) {
    r = MediaCheck::InvalidUrl;
  } else if (!startsWithNoCase(m.url, "http://") && !startsWithNoCase(m.url, "https://")) {
    r = MediaCheck::InvalidUrl;
  } else {
    const size_t start = startsWithNoCase(m.url, "https://") ? 8 : 7;
    const size_t end = m.url.find_first_of("/?#", start);
    const std::string authority = m.url.substr(start, end == std::string::npos ? std::string::npos : end - start);
    if (authority.find('@') != std::string::npos) r = MediaCheck::UserInfo;
  }
  if (r == MediaCheck::Ok) {
    if (!okText(m.title, kTextMax)) {
      f = "title";
    } else if (!okText(m.artist, kTextMax)) {
      f = "artist";
    } else if (!okText(m.album, kTextMax)) {
      f = "album";
    } else if (!okContentType(m.contentType)) {
      f = "contentType";
    } else {
      f = nullptr;
    }
    if (f != nullptr) r = MediaCheck::InvalidText;
  }
  if (field != nullptr) *field = r == MediaCheck::Ok ? nullptr : f;
  return r;
}

void HaSource::clearLocked() {
  active_ = false;
  lost_ = false;
  ticket_ = 0;
  session_ = 0;
  title_.clear();
  artist_.clear();
  album_.clear();
  host_.clear();
}

Outcome HaSource::play(const Media& m) {
  Outcome o;
  if (audio_ == nullptr) return o;
  const char* field = nullptr;
  o.check = checkMedia(m, &field);
  if (o.check != MediaCheck::Ok) {
    o.status = Status::Invalid;
    o.field = field;
    return o;
  }
  std::lock_guard<std::mutex> g(lock_);
  const audio::Error e = audio_->playMedia(m.url.c_str(), 0, &o.ticket);
  if (e == audio::Error::Busy) {
    o.status = Status::Busy;
    return o;
  }
  if (e != audio::Error::None) {
    o.status = Status::Invalid;
    o.check = MediaCheck::InvalidUrl;
    o.field = "url";
    return o;
  }
  clearLocked();
  active_ = true;
  ticket_ = o.ticket;
  title_ = m.title;
  artist_ = m.artist;
  album_ = m.album;
  host_ = hostOf(m.url);
  last_ = State::Connecting;
  o.mediaId = ++mediaId_;
  o.status = Status::Accepted;
  return o;
}

bool HaSource::live() {
  if (audio_ == nullptr) return false;
  std::lock_guard<std::mutex> g(lock_);
  const View v = viewLocked(audio_->snapshot());
  return v.state == State::Connecting || v.state == State::Playing;
}

Outcome HaSource::stop() {
  Outcome o;
  if (audio_ == nullptr) return o;
  std::lock_guard<std::mutex> g(lock_);
  const View v = viewLocked(audio_->snapshot());
  o.mediaId = mediaId_;
  if (v.state == State::Connecting || v.state == State::Playing) {
    const audio::Error e = audio_->stop(&o.ticket);
    if (e == audio::Error::Busy) {
      o.status = Status::Busy;
      return o;
    }
    stopTicket_ = o.ticket;
    clearLocked();
    o.status = Status::Accepted;
    return o;
  }
  clearLocked();  // finished / error / idle: only the state is cleared
  o.status = Status::Unchanged;
  return o;
}

Outcome HaSource::resume() {
  Outcome o;
  if (audio_ == nullptr) return o;
  std::lock_guard<std::mutex> g(lock_);
  const View v = viewLocked(audio_->snapshot());
  o.mediaId = mediaId_;
  o.status = v.state == State::Connecting || v.state == State::Playing ? Status::Unchanged : Status::NoMedia;
  return o;
}

void HaSource::leave() {
  if (audio_ == nullptr) return;
  std::lock_guard<std::mutex> g(lock_);
  const View v = viewLocked(audio_->snapshot());
  if (v.state == State::Connecting || v.state == State::Playing) audio_->stop(&stopTicket_);
  clearLocked();
}

View HaSource::view() {
  View v;
  if (audio_ == nullptr) return v;
  std::lock_guard<std::mutex> g(lock_);
  return viewLocked(audio_->snapshot());
}

View HaSource::viewLocked(const audio::Snapshot& snap) {
  View v;
  v.mediaId = mediaId_;
  if (active_ && !lost_) {
    v.title = title_;
    v.artist = artist_;
    v.album = album_;
    v.host = host_;
    const bool pending = static_cast<int32_t>(snap.requestsApplied - ticket_) < 0;
    if (pending) {
      v.state = State::Connecting;
    } else {
      if (session_ == 0) session_ = snap.kind == audio::PlayKind::Media ? snap.session : 0;
      if (session_ == 0 || snap.session != session_) {
        lost_ = true;  // another request replaced the media (e.g. the bench console)
      } else if (liveState(snap.state)) {
        v.state = snap.state == audio::State::Playing ? State::Playing : State::Connecting;
      } else if (snap.state == audio::State::Error) {
        v.state = State::Error;
        v.error = snap.error == audio::Error::RetriesExhausted ? snap.cause : snap.error;
        v.httpStatus = snap.media.httpStatus;
        v.tls = snap.media.tls;
      } else {
        v.state = snap.finished ? State::Finished : State::Idle;
      }
    }
    if (lost_) {
      v = View{};
      v.mediaId = mediaId_;
    } else if (v.state == State::Playing && v.title.empty()) {
      v.title = snap.media.title;  // the stream's own title when HA sent none
    }
    if (v.state != last_) {
      if (v.state == State::Finished) ++finished_;
      if (v.state == State::Error) ++errors_;
      last_ = v.state;
    }
  }
  v.finished = finished_;
  v.errors = errors_;
  return v;
}

}  // namespace voxone::ha
