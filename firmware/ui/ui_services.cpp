#include "ui/ui_services.h"

#include <cstdio>

#include "radio/stream_title.h"

namespace voxone::ui {

namespace {

core::BtFacts btFactsOf(const Services& s) {
  if (s.bt == nullptr) return core::BtFacts{};
  return bt::facts(s.bt->view(), s.bt->usable(), true);
}

}  // namespace

BtUiState btUiState(const bt::LinkView& v, bool usable, const bt::StreamView& st) {
  if (!usable) return BtUiState::Unavailable;
  if (!v.connected) return BtUiState::Waiting;
  if (st.route && !st.applied) return BtUiState::Switching;
  if (v.state == bt::ModuleState::Playing) return BtUiState::Playing;
  if (v.state == bt::ModuleState::Paused) return BtUiState::Paused;
  return BtUiState::Connected;
}

HaUiState haUiState(ha::State s) {
  switch (s) {
    case ha::State::Idle: return HaUiState::Idle;
    case ha::State::Connecting: return HaUiState::Connecting;
    case ha::State::Playing: return HaUiState::Playing;
    case ha::State::Finished: return HaUiState::Finished;
    case ha::State::Error: return HaUiState::Error;
  }
  return HaUiState::Idle;
}

UiInput buildInput(const Services& s, const audio::Snapshot& snap, const NetInfo& net) {
  UiInput in;
  const core::Source kSource = s.sources != nullptr ? s.sources->active() : core::Source::Radio;
  in.audioState = snap.state;
  in.audioError = snap.error;
  in.audioCause = snap.cause;
  in.httpStatus = snap.media.httpStatus;
  in.retries = snap.retries;
  in.maxRetries = snap.maxRetries;
  in.codec = snap.media.codec;
  in.bitrate = snap.media.bitrate;
  in.sampleRate = snap.media.sampleRate;
  in.vuLeft = snap.media.vuLeft;
  in.vuRight = snap.media.vuRight;
  if (snap.state != audio::State::Idle) {  // stopped: no track of the stream that ended
    const radio::StreamTitle t = radio::splitStreamTitle(snap.media.title);
    in.artist = t.artist;
    in.title = t.title;
  }
  in.source = kSource;
  in.sources = s.sources != nullptr ? s.sources->available(btFactsOf(s)) : std::vector<core::Source>{kSource};
  if (kSource == core::Source::Bluetooth) {
    // The radio's media fields belong to the stopped radio; BT shows its own (VU: same PCM path).
    in.codec.clear();
    in.bitrate = 0;
    in.artist.clear();
    in.title.clear();
    in.sampleRate = 0;
    if (s.bt != nullptr) {
      const bt::LinkView v = s.bt->view();
      in.btState = btUiState(v, s.bt->usable(), s.bt->stream());
      if (v.connected) {
        in.artist = v.artist;
        in.title = v.title;
        in.album = v.album;
        in.sampleRate = v.sampleRate;
      }
    }
  }
  if (kSource == core::Source::HomeAssistant) {
    // Only the HA media's own state and metadata (never a radio track or station).
    in.artist.clear();
    in.title.clear();
    in.audioError = audio::Error::None;
    in.httpStatus = 0;
    if (s.ha != nullptr) {
      const ha::View v = s.ha->view();
      in.haState = haUiState(v.state);
      in.artist = v.artist;
      in.title = v.title;
      in.album = v.album;
      if (v.state == ha::State::Error) {
        in.audioError = v.error;
        in.httpStatus = v.httpStatus;
      }
    }
    if (in.haState != HaUiState::Playing) {
      in.codec.clear();
      in.bitrate = 0;
    }
  }
  in.network = net.up;
  in.ip = net.ip;
  if (s.levels != nullptr) {
    const audio::LevelView lv = s.levels->view();
    in.volume = lv.volume;
    in.muted = lv.muted;
    in.line = !lv.volumeAdjustable;
    in.encoder = lv.encoderEffective;
    in.returnTimeoutMs = s.levels->returnTimeoutMs();
    in.settings = lv.settings;
    in.settingsRevision = lv.revision;
  }
  in.standby = s.power != nullptr && s.power->standby();
  if (s.player != nullptr && s.stations != nullptr) {
    const radio::StationList& list = s.stations->list();
    const radio::NowPlaying np = s.player->nowPlaying(snap, list);
    in.station = np.name;
    in.temporary = np.temporary;
    if (in.station.empty()) {
      // Stopped (STOP, SOFT_STANDBY wake): the station PLAY resumes, so PLAYER shows the
      // remembered station (UX-PWR-002). Cold start: no cursor, the field stays empty (UX-PWR-005).
      const radio::Station* last = s.player->cursor() != 0 ? list.find(s.player->cursor()) : nullptr;
      if (last != nullptr) in.station = last->name;
    }
    in.playingId = np.stationId;
    in.stationCount = static_cast<uint32_t>(list.size());
    const uint32_t now = s.clock ? s.clock() : 0;
    const radio::SelectionView sel = s.player->selection(kSource, now, in.returnTimeoutMs);
    in.selectionOpen = sel.open;
    if (sel.open) {
      in.selectionIndex = sel.index;
      in.selectionId = sel.stationId;
      const radio::Station* st = list.find(sel.stationId);
      in.selectionName = st != nullptr ? st->name : std::string();
    }
  }
  return in;
}

// UX-PLY-009: playing (or on the way to it) -> stop; otherwise play the last station again.
// VoxOneBT: AVRCP PLAY / PAUSE to the phone (its callbacks bring the state back).
void ServicePort::playPause() {
  if (active() == core::Source::Bluetooth) {
    if (s_.bt == nullptr) {
      last_ = "bt unavailable";
      return;
    }
    const bool playing = s_.bt->view().state == bt::ModuleState::Playing;
    const bt::CommandResult r = playing ? s_.bt->pause() : s_.bt->play();
    last_ = std::string(playing ? "bt pause " : "bt play ") + bt::commandResultId(r);
    return;
  }
  if (active() == core::Source::HomeAssistant) {
    if (s_.ha == nullptr) {
      last_ = "ha unavailable";
      return;
    }
    // Live media -> stop; otherwise PLAY has nothing to resume (no_media, UX: no fake pause).
    const bool live = s_.ha->live();
    const ha::Outcome r = live ? s_.ha->stop() : s_.ha->resume();
    last_ = std::string(live ? "ha stop " : "ha play ") + ha::statusId(r.status);
    return;
  }
  if (s_.player == nullptr) {
    last_ = "playpause unavailable";
    return;
  }
  const audio::State st = snapshot_ ? snapshot_().state : audio::State::Idle;
  const bool active = st == audio::State::Playing || st == audio::State::Connecting || st == audio::State::Retrying ||
                      st == audio::State::WaitingNetwork;
  const radio::PlayOutcome r = active ? s_.player->stop() : s_.player->resume();
  last_ = std::string(active ? "stop " : "play ") + radio::playStatusId(r.status);
}

void ServicePort::toggleMute() {
  if (s_.levels == nullptr) return;
  const audio::LevelOutcome r = s_.levels->setMute(!s_.levels->view().muted, now());
  last_ = std::string("mute ") + audio::levelStatusId(r.status);
}

void ServicePort::volumeStep(int delta) {
  if (s_.levels == nullptr) return;
  int v = static_cast<int>(s_.levels->view().volume) + delta;
  v = v < 0 ? 0 : v > 100 ? 100 : v;
  const audio::LevelOutcome r = s_.levels->setVolume(v, now());
  last_ = "volume " + std::to_string(v) + " " + audio::levelStatusId(r.status);
}

bool ServicePort::selectionOpen() {
  if (s_.player == nullptr) return false;
  const radio::SelectOutcome r = s_.player->browse(active(), now(), timeout());
  last_ = std::string("browse ") + radio::selectStatusId(r.status);
  return r.selection.open;
}

bool ServicePort::selectionMove(int dir) {
  if (s_.player == nullptr) return false;
  const radio::SelectOutcome r = s_.player->move(active(), dir, now(), timeout());
  last_ = std::string(dir < 0 ? "previous " : "next ") + radio::selectStatusId(r.status);
  return r.selection.open;
}

void ServicePort::selectionConfirm() {
  if (s_.player == nullptr) return;
  const radio::PlayOutcome r = s_.player->confirm(active(), now(), timeout());
  last_ = std::string("confirm ") + radio::playStatusId(r.status);
}

void ServicePort::selectionCancel() {
  if (s_.player == nullptr) return;
  const radio::SelectOutcome r = s_.player->cancel(active(), now(), timeout());
  last_ = std::string("cancel ") + radio::selectStatusId(r.status);
}

audio::LevelStatus ServicePort::applySettings(const audio::SettingsPatch& p) {
  if (s_.levels == nullptr) return audio::LevelStatus::StorageUnavailable;
  const audio::LevelOutcome r = s_.levels->update(p, now());
  last_ = std::string("settings ") + audio::levelStatusId(r.status) + (r.field ? std::string(" field=") + r.field : "");
  return r.status;
}

void ServicePort::standby(bool on) {
  if (s_.power == nullptr) {
    last_ = "standby unavailable";
    return;
  }
  const bool changed = on ? s_.power->enter(core::PowerCause::Button, now()) : s_.power->wake(core::PowerCause::Button, now());
  last_ = std::string(on ? "standby " : "wake ") + (changed ? "changed" : "unchanged");
}

void ServicePort::selectSource(core::Source s) {
  if (s_.sources == nullptr) {
    last_ = std::string("source ") + core::sourceId(s) + " unsupported";
    return;
  }
  const core::SelectResult r = s_.sources->select(s, btFactsOf(s_), now());
  last_ = std::string("source ") + core::sourceId(s) + " " + core::selectResultId(r);
}

namespace {

const char* failureText(net::NetError e) {
  switch (e) {
    case net::NetError::WrongPassword: return "błędne hasło";
    case net::NetError::NotFound: return "nie znaleziono sieci";
    case net::NetError::Timeout: return "brak odpowiedzi sieci";
    case net::NetError::NoDhcp: return "sieć nie przydzieliła adresu IP";
    case net::NetError::StorageFailed: return "nie udało się zapisać konfiguracji";
    default: return "nie udało się połączyć";
  }
}

std::string ipText(uint32_t ip) {
  char buf[16];
  std::snprintf(buf, sizeof(buf), "%u.%u.%u.%u", static_cast<unsigned>(ip >> 24), static_cast<unsigned>((ip >> 16) & 0xFF),
                static_cast<unsigned>((ip >> 8) & 0xFF), static_cast<unsigned>(ip & 0xFF));
  return buf;
}

}  // namespace

std::string netSetupText(const net::NetStatus& s, bool& error, bool& ok) {
  error = false;
  ok = false;
  const net::ChangeView& c = s.change;
  if (c.kind == net::ChangeKind::Portal) {
    switch (c.state) {
      case net::ChangeState::Pending:
      case net::ChangeState::Connecting:
        return "Łączenie z wybraną siecią…";
      case net::ChangeState::Failed:
        error = true;
        return std::string("Nie połączono: ") + failureText(c.error) + " — spróbuj ponownie";
      case net::ChangeState::Succeeded:
        if (!c.saved) {
          error = true;
          return "Połączono, ale " + std::string(failureText(net::NetError::StorageFailed));
        }
        ok = true;
        return s.ip != 0 ? "Połączono: IP " + ipText(s.ip) + " — kończenie konfiguracji" : "Połączono — kończenie konfiguracji";
      default:
        break;
    }
  }
  if (s.apStarting || !s.apUp) return "Uruchamianie sieci konfiguracyjnej…";
  switch (s.apReason) {
    case net::ApReason::SavedFailed:
      error = true;
      return std::string("Zapisana sieć niedostępna: ") + failureText(s.error);
    case net::ApReason::ConfigRejected:
      error = true;
      return "Zapisana konfiguracja Wi-Fi jest uszkodzona";
    default:
      return "Brak zapisanej sieci Wi-Fi";
  }
}

void fillNetSetup(UiInput& in, const net::NetStatus& s, const net::ApCredentials& ap, const std::string& portalUrl) {
  in.netSetup = s.apUp || s.apStarting;
  if (!in.netSetup) return;
  in.apSsid = s.apUp ? ap.ssid : std::string();
  in.apPassword = s.apUp ? ap.password : std::string();
  in.portalUrl = portalUrl;
  in.netSetupStatus = netSetupText(s, in.netSetupError, in.netSetupOk);
}

}  // namespace voxone::ui
