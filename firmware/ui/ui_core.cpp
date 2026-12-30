#include "ui/ui_core.h"

#include <cstdio>
#include <cstring>

namespace voxone::ui {

namespace {

struct Name {
  Action a;
  const char* id;
};
constexpr Name kActions[] = {
    {Action::RotateLeft, "rotl"}, {Action::RotateRight, "rotr"}, {Action::Click, "click"},
    {Action::DoubleClick, "double"}, {Action::Long, "long"}, {Action::PowerClick, "pclick"},
    {Action::PowerDouble, "pdouble"}, {Action::PowerLong, "plong"},
};

}  // namespace

const char* actionId(Action a) {
  for (const Name& n : kActions) {
    if (n.a == a) return n.id;
  }
  return "?";
}

bool parseAction(const char* text, Action& out) {
  for (const Name& n : kActions) {
    if (std::strcmp(n.id, text) == 0) {
      out = n.a;
      return true;
    }
  }
  return false;
}

const char* screenId(Screen s) {
  switch (s) {
    case Screen::Boot: return "boot";
    case Screen::Player: return "player";
    case Screen::Volume: return "volume";
    case Screen::Stations: return "stations";
    case Screen::Sources: return "sources";
    case Screen::Menu: return "menu";
    case Screen::Error: return "error";
    case Screen::Update: return "update";
    case Screen::Goodbye: return "goodbye";
  }
  return "?";
}

const char* sourceName(core::Source s) {
  switch (s) {
    case core::Source::Radio: return "Radio internetowe";
    case core::Source::Bluetooth: return "VoxOneBT";
    case core::Source::HomeAssistant: return "Home Assistant";
    case core::Source::None: break;
  }
  return "";
}

const char* sourceShort(core::Source s) {
  switch (s) {
    case core::Source::Radio: return "RADIO";
    case core::Source::Bluetooth: return "BT";
    case core::Source::HomeAssistant: return "HA";
    case core::Source::None: break;
  }
  return "";
}

namespace {

const char* errorText(audio::Error e) {
  switch (e) {
    case audio::Error::BadUrl: return "błędny adres";
    case audio::Error::NoNetwork: return "brak sieci";
    case audio::Error::ConnectFailed: return "nie można połączyć";
    case audio::Error::HttpStatus: return "serwer odmówił";
    case audio::Error::UnsupportedContent:
    case audio::Error::Unsupported: return "nieobsługiwany format";
    case audio::Error::Timeout: return "brak odpowiedzi";
    case audio::Error::StreamEnded: return "strumień zakończony";
    case audio::Error::Stalled: return "brak danych";
    case audio::Error::RetriesExhausted: return "nie udało się połączyć";
    default: break;
  }
  return "nieznany";
}

}  // namespace

std::string stateText(const UiInput& in) {
  char buf[96];
  switch (in.audioState) {
    case audio::State::Idle: return "Zatrzymano";
    case audio::State::Connecting: return "Łączenie…";
    case audio::State::Playing: return "Gra";
    case audio::State::Retrying:
      std::snprintf(buf, sizeof(buf), "Ponawianie… (%u/%u)", static_cast<unsigned>(in.retries),
                    static_cast<unsigned>(in.maxRetries));
      return buf;
    case audio::State::WaitingNetwork: return "Brak sieci";
    case audio::State::Error: {
      const audio::Error e = in.audioError == audio::Error::RetriesExhausted && in.audioCause != audio::Error::None
                                 ? in.audioCause
                                 : in.audioError;
      if (e == audio::Error::HttpStatus && in.httpStatus > 0) {
        std::snprintf(buf, sizeof(buf), "Błąd: serwer odmówił (HTTP %d)", in.httpStatus);
      } else {
        std::snprintf(buf, sizeof(buf), "Błąd: %s", errorText(e));
      }
      return buf;
    }
  }
  return "";
}

std::string formatText(const UiInput& in) {
  if (in.codec.empty()) return "";
  if (in.bitrate == 0) return in.codec;
  char buf[48];
  std::snprintf(buf, sizeof(buf), "%s · %lu kbit/s", in.codec.c_str(), static_cast<unsigned long>((in.bitrate + 500) / 1000));
  return buf;
}

// Gesture table (UX_CONTRACT §3) as data: one row per screen variant, one column per action.
enum class UiCore::Effect : uint8_t {
  None,          // no action: ignored, no side effect (UX-GEN-001)
  NotYet,        // MENU / SOFT_STANDBY: stages after M5a, no effect
  PlayPause,
  Mute,
  OpenVolumeStep,  // PLAYER, Głośność mode: open GŁOŚNOŚĆ and change the level (UX-PLY-001)
  OpenVolume,      // PLAYER, Nawigacja mode: DŁUGO
  OpenListMove,    // PLAYER, Nawigacja / LINE: highlight the next / previous item (UX-PLY-002)
  OpenList,        // PLAYER, Głośność mode: DŁUGO, list at the current item
  OpenSources,
  LineMessage,     // PLAYER, LINE: DŁUGO -> "LINE — stały poziom"
  VolumeStep,
  VolumeClose,     // DŁUGO, POWER-KLIK: back to PLAYER, value and MUTE kept
  ListMove,
  ListConfirm,
  ListCancel,
  SourceMove,
  SourceConfirm,
  SourceCancel,
};

namespace {

enum Variant { kPlayerVolume, kPlayerNav, kPlayerLine, kVolume, kList, kSources, kVariants };

}  // namespace

UiCore::Effect UiCore::effectFor(Action a, const UiInput& in) const {
  using X = Effect;
  //                       RotL               RotR               Click            Double            Long              PClick           PDouble    PLong
  static const X kTable[kVariants][8] = {
      /* PLAYER Głośność */ {X::OpenVolumeStep, X::OpenVolumeStep, X::PlayPause, X::OpenSources, X::OpenList, X::Mute, X::NotYet, X::NotYet},
      /* PLAYER Nawigacja */ {X::OpenListMove, X::OpenListMove, X::PlayPause, X::OpenSources, X::OpenVolume, X::Mute, X::NotYet, X::NotYet},
      /* PLAYER LINE */ {X::OpenListMove, X::OpenListMove, X::PlayPause, X::OpenSources, X::LineMessage, X::None, X::NotYet, X::NotYet},
      /* GŁOŚNOŚĆ */ {X::VolumeStep, X::VolumeStep, X::Mute, X::None, X::VolumeClose, X::VolumeClose, X::None, X::NotYet},
      /* STACJA */ {X::ListMove, X::ListMove, X::ListConfirm, X::None, X::ListCancel, X::ListCancel, X::None, X::NotYet},
      /* ŹRÓDŁA */ {X::SourceMove, X::SourceMove, X::SourceConfirm, X::None, X::SourceCancel, X::SourceCancel, X::None, X::NotYet},
  };
  int v;
  switch (screen_) {
    case Screen::Player:
      v = in.line ? kPlayerLine : in.encoder == config::EncoderMode::Navigation ? kPlayerNav : kPlayerVolume;
      break;
    case Screen::Volume: v = kVolume; break;
    case Screen::Stations: v = kList; break;
    case Screen::Sources: v = kSources; break;
    default: return Effect::None;  // BOOT and the prepared system screens take no gestures
  }
  return kTable[v][static_cast<int>(a)];
}

UiCore::UiCore(UiPort& port, UiConfig cfg) : port_(port), cfg_(cfg), vu_(cfg.vu) {}

void UiCore::begin(uint32_t nowMs) {
  screen_ = Screen::Boot;
  screenSinceMs_ = nowMs;
}

void UiCore::bootDone(uint32_t nowMs) {
  if (screen_ == Screen::Boot) toPlayer(nowMs);
}

void UiCore::showSystem(Screen s, const std::string& text, uint32_t nowMs) {
  systemText_ = text;
  open(s, nowMs);
}

void UiCore::open(Screen s, uint32_t nowMs) {
  screen_ = s;
  screenSinceMs_ = nowMs;
  lastUserMs_ = nowMs;
  overlay_.clear();
}

void UiCore::toPlayer(uint32_t nowMs) { open(Screen::Player, nowMs); }

void UiCore::message(const char* text, uint32_t nowMs) {
  overlay_ = text;
  overlayUntilMs_ = nowMs + cfg_.overlayMs;
}

int UiCore::volumeStep(int dir, uint32_t nowMs) {
  if (dir == streakDir_ && nowMs - lastTurnMs_ <= cfg_.fastGapMs) {
    if (streak_ < 255) ++streak_;
  } else {
    streak_ = 1;
  }
  streakDir_ = dir;
  lastTurnMs_ = nowMs;
  const int step = streak_ >= cfg_.step5After ? 5 : streak_ >= cfg_.step2After ? 2 : 1;
  return dir * step;
}

void UiCore::handle(Action a, const UiInput& in, uint32_t nowMs) {
  const Effect e = effectFor(a, in);
  if (e == Effect::None || e == Effect::NotYet) {
    ++ignored_;
    return;
  }
  apply(e, a, in, nowMs);
}

void UiCore::apply(Effect e, Action a, const UiInput& in, uint32_t nowMs) {
  const int dir = a == Action::RotateLeft ? -1 : 1;
  const bool hasList = core::sourceHasList(in.source);
  switch (e) {
    case Effect::PlayPause:
      port_.playPause();
      break;
    case Effect::Mute:
      port_.toggleMute();
      if (screen_ == Screen::Volume) lastUserMs_ = nowMs;
      break;
    case Effect::OpenVolumeStep:
      open(Screen::Volume, nowMs);
      streak_ = 0;
      port_.volumeStep(volumeStep(dir, nowMs));
      break;
    case Effect::OpenVolume:
      open(Screen::Volume, nowMs);
      streak_ = 0;
      break;
    case Effect::OpenListMove:
    case Effect::OpenList:
      if (!hasList) {
        message("Brak listy", nowMs);  // UX-PLY-008
        break;
      }
      if (e == Effect::OpenListMove ? port_.selectionMove(dir) : port_.selectionOpen()) {
        open(Screen::Stations, nowMs);
        selectionSeen_ = true;
      } else {
        message("Brak stacji", nowMs);
      }
      break;
    case Effect::OpenSources: {
      sourceHighlight_ = 0;
      for (size_t i = 0; i < in.sources.size(); ++i) {
        if (in.sources[i] == in.source) sourceHighlight_ = static_cast<int>(i);
      }
      open(Screen::Sources, nowMs);
      break;
    }
    case Effect::LineMessage:
      message("LINE — stały poziom", nowMs);
      break;
    case Effect::VolumeStep:
      lastUserMs_ = nowMs;
      port_.volumeStep(volumeStep(dir, nowMs));
      break;
    case Effect::VolumeClose:
      toPlayer(nowMs);
      break;
    case Effect::ListMove:
      lastUserMs_ = nowMs;
      port_.selectionMove(dir);  // edge: the highlight stays (no wrap)
      break;
    case Effect::ListConfirm:
      port_.selectionConfirm();
      toPlayer(nowMs);
      break;
    case Effect::ListCancel:
      port_.selectionCancel();
      toPlayer(nowMs);
      break;
    case Effect::SourceMove: {
      lastUserMs_ = nowMs;
      const int n = static_cast<int>(in.sources.size());
      const int next = sourceHighlight_ + dir;
      if (next >= 0 && next < n) sourceHighlight_ = next;  // no wrap (UX-SRC-002)
      break;
    }
    case Effect::SourceConfirm:
      if (sourceHighlight_ >= 0 && sourceHighlight_ < static_cast<int>(in.sources.size()) &&
          in.sources[sourceHighlight_] != in.source) {
        port_.selectSource(in.sources[sourceHighlight_]);  // the active one: no-op (UX-SRC-003)
      }
      toPlayer(nowMs);
      break;
    case Effect::SourceCancel:
      toPlayer(nowMs);
      break;
    case Effect::None:
    case Effect::NotYet:
      break;
  }
}

void UiCore::tick(const UiInput& in, uint32_t nowMs) {
  vu_.update(in.vuLeft, in.vuRight, in.audioState == audio::State::Playing, nowMs);
  if (!overlay_.empty() && static_cast<int32_t>(nowMs - overlayUntilMs_) >= 0) overlay_.clear();
  switch (screen_) {
    case Screen::Player:
      // A selection opened by the API (next/previous) is the same pending highlight (UX-LST-006).
      if (in.selectionOpen && !selectionSeen_) open(Screen::Stations, nowMs);
      break;
    case Screen::Stations:
      // Confirmed, cancelled or timed out in the radio player (its "Czas powrotu" timer).
      if (!in.selectionOpen) toPlayer(nowMs);
      break;
    case Screen::Volume:
      if (in.line) {
        toPlayer(nowMs);  // LINE: no GŁOŚNOŚĆ (UX-SCR-001)
        break;
      }
      [[fallthrough]];
    case Screen::Sources:
      if (in.returnTimeoutMs != 0 && nowMs - lastUserMs_ >= in.returnTimeoutMs) toPlayer(nowMs);
      break;
    default:
      break;
  }
  selectionSeen_ = in.selectionOpen;
  // Scroll restart keys (UX-SCR-005): any change of the text starts again with the pause.
  if (in.title != titleKey_) {
    titleKey_ = in.title;
    titleSinceMs_ = nowMs;
  }
  std::string key = screenId(screen_);
  key += '\x1f';
  key += screen_ == Screen::Stations ? in.selectionName
         : screen_ == Screen::Sources && sourceHighlight_ < static_cast<int>(in.sources.size())
             ? std::string(sourceName(in.sources[sourceHighlight_]))
             : std::string();
  if (key != centerKey_) {
    centerKey_ = key;
    centerSinceMs_ = nowMs;
  }
}

ViewModel UiCore::view(const UiInput& in, uint32_t nowMs) const {
  ViewModel v;
  v.screen = screen_;
  v.nowMs = nowMs;
  v.demo = in.demo;
  v.sourceName = sourceName(in.source);
  v.sourceShort = sourceShort(in.source);
  v.station = in.station;
  v.artist = in.artist;
  v.title = in.title;
  v.state = stateText(in);
  switch (in.audioState) {
    case audio::State::Playing: v.tone = ViewModel::Tone::Ok; break;
    case audio::State::Connecting:
    case audio::State::Retrying:
    case audio::State::WaitingNetwork: v.tone = ViewModel::Tone::Busy; break;
    case audio::State::Error: v.tone = ViewModel::Tone::Error; break;
    case audio::State::Idle: v.tone = ViewModel::Tone::Idle; break;
  }
  v.format = in.audioState == audio::State::Playing ? formatText(in) : "";
  v.volume = in.volume;
  v.muted = in.muted && !in.line;
  v.line = in.line;
  v.network = in.network;
  v.ip = in.ip;
  v.vu = vu_.levels();
  v.titleSinceMs = titleSinceMs_;
  v.centerSinceMs = centerSinceMs_;
  v.overlay = overlay_;
  v.setupCode = in.setupCode;
  char buf[32];
  switch (screen_) {
    case Screen::Volume:
      v.header = v.muted ? "GŁOŚNOŚĆ • MUTE" : "GŁOŚNOŚĆ";
      std::snprintf(buf, sizeof(buf), "%u%%", static_cast<unsigned>(in.volume));
      v.center = v.muted ? "MUTE" : buf;
      v.centerNumber = true;
      v.slider = in.volume;
      v.footerLeft = "IP: " + (in.network && !in.ip.empty() ? in.ip : std::string("---"));
      break;
    case Screen::Stations:
      v.header = "STACJA";
      v.center = in.selectionName;
      std::snprintf(buf, sizeof(buf), "%d/%lu", in.selectionIndex + 1, static_cast<unsigned long>(in.stationCount));
      v.footerLeft = buf;
      // GRA only at the station that really plays, never at the highlight alone (UX-SCR-002).
      if (in.selectionId != 0 && in.selectionId == in.playingId && in.audioState != audio::State::Idle &&
          in.audioState != audio::State::Error) {
        v.footerRight = "GRA";
      }
      v.hasPrev = in.selectionIndex > 0;
      v.hasNext = in.selectionIndex + 1 < static_cast<int>(in.stationCount);
      break;
    case Screen::Sources: {
      v.header = "ŹRÓDŁA";
      const int n = static_cast<int>(in.sources.size());
      const int h = sourceHighlight_ < n ? sourceHighlight_ : 0;
      v.center = n > 0 ? sourceName(in.sources[h]) : "";
      std::snprintf(buf, sizeof(buf), "%d/%d", n > 0 ? h + 1 : 0, n);
      v.footerLeft = buf;
      if (n > 0 && in.sources[h] == in.source) v.footerRight = "AKTYWNE";
      v.hasPrev = h > 0;
      v.hasNext = h + 1 < n;
      break;
    }
    case Screen::Error:
      v.header = "BŁĄD";
      v.center = systemText_;
      break;
    case Screen::Update:
      v.header = "AKTUALIZACJA";
      v.center = systemText_;
      break;
    case Screen::Goodbye:
      v.center = systemText_.empty() ? "Do widzenia!" : systemText_;  // GEN1 system_screen::kGoodbye
      break;
    case Screen::Menu:
      v.header = "MENU";
      break;
    case Screen::Boot:
      v.footerLeft = in.firmware;
      break;
    case Screen::Player:
      break;
  }
  return v;
}

std::string ViewModel::toText() const {
  std::string s;
  char buf[64];
  auto put = [&s](const char* k, const std::string& val) {
    s += k;
    s += '=';
    s += val;
    s += '\n';
  };
  put("screen", screenId(screen));
  if (demo) put("demo", "1");
  if (screen == Screen::Player) {
    put("source", sourceName);
    put("station", station);
    put("artist", artist);
    put("title", title);
    put("state", state);
    put("format", format);
    std::snprintf(buf, sizeof(buf), "%u%s%s", static_cast<unsigned>(volume), muted ? " mute" : "", line ? " line" : "");
    put("volume", buf);
    put("network", network ? (ip.empty() ? std::string("up") : ip) : std::string("down"));
    std::snprintf(buf, sizeof(buf), "%u,%u peak %u,%u", vu.left, vu.right, vu.peakLeft, vu.peakRight);
    put("vu", buf);
  } else {
    if (!header.empty()) put("header", header);
    put("center", center);
    if (!footerLeft.empty()) put("footer_left", footerLeft);
    if (!footerRight.empty()) put("footer_right", footerRight);
  }
  if (!overlay.empty()) put("overlay", overlay);
  if (!setupCode.empty()) put("setup", "<redacted>");
  return s;
}

}  // namespace voxone::ui
