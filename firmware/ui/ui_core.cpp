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
    case Screen::Standby: return "standby";
    case Screen::NetSetup: return "net_setup";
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
    case audio::Error::Tls: return "certyfikat odrzucony";
    case audio::Error::TimeUnavailable: return "brak czasu (TLS)";
    default: break;
  }
  return "nieznany";
}

}  // namespace

namespace {

const char* btStateText(BtUiState s) {
  switch (s) {
    case BtUiState::Unavailable: return "Moduł BT niedostępny";
    case BtUiState::Waiting: return "Czekam na telefon";
    case BtUiState::Connected: return "Połączono";
    case BtUiState::Playing: return "Gra";
    case BtUiState::Paused: return "Pauza";
    case BtUiState::Switching: return "Przełączanie…";
  }
  return "";
}

ViewModel::Tone btTone(BtUiState s) {
  switch (s) {
    case BtUiState::Unavailable: return ViewModel::Tone::Error;
    case BtUiState::Playing: return ViewModel::Tone::Ok;
    case BtUiState::Switching: return ViewModel::Tone::Busy;
    default: return ViewModel::Tone::Idle;
  }
}

bool isBt(const UiInput& in) { return in.source == core::Source::Bluetooth; }
bool isHa(const UiInput& in) { return in.source == core::Source::HomeAssistant; }

ViewModel::Tone haTone(HaUiState s) {
  switch (s) {
    case HaUiState::Playing: return ViewModel::Tone::Ok;
    case HaUiState::Connecting: return ViewModel::Tone::Busy;
    case HaUiState::Error: return ViewModel::Tone::Error;
    default: return ViewModel::Tone::Idle;
  }
}

}  // namespace

std::string stateText(const UiInput& in) {
  if (isBt(in)) return btStateText(in.btState);
  char buf[96];
  if (isHa(in)) {
    switch (in.haState) {
      case HaUiState::Idle: return "Czeka na Home Assistant";
      case HaUiState::Connecting: return "Łączenie…";
      case HaUiState::Playing: return "Gra";
      case HaUiState::Finished: return "Zakończono";
      case HaUiState::Error:
        if (in.audioError == audio::Error::HttpStatus && in.httpStatus > 0) {
          std::snprintf(buf, sizeof(buf), "Błąd: serwer odmówił (HTTP %d)", in.httpStatus);
        } else {
          std::snprintf(buf, sizeof(buf), "Błąd: %s", errorText(in.audioError));
        }
        return buf;
    }
    return "";
  }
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
  if (isBt(in)) {
    // A2DP: the codec is not reported by the module (null in the API); the rate is. "44,1 kHz".
    if (in.sampleRate == 0) return in.codec;
    const unsigned khz10 = static_cast<unsigned>((in.sampleRate + 50) / 100);
    char rate[24];
    if (khz10 % 10 == 0) {
      std::snprintf(rate, sizeof(rate), "%u kHz", khz10 / 10);
    } else {
      std::snprintf(rate, sizeof(rate), "%u,%u kHz", khz10 / 10, khz10 % 10);
    }
    return in.codec.empty() ? std::string(rate) : in.codec + " · " + rate;
  }
  if (in.codec.empty()) return "";
  if (in.bitrate == 0) return in.codec;
  char buf[48];
  std::snprintf(buf, sizeof(buf), "%s · %lu kbit/s", in.codec.c_str(), static_cast<unsigned long>((in.bitrate + 500) / 1000));
  return buf;
}

// Gesture table (UX_CONTRACT §3) as data: one row per screen variant, one column per action.
enum class UiCore::Effect : uint8_t {
  None,          // no action: ignored, no side effect (UX-GEN-001)
  OpenMenu,      // POWER-DWUKLIK on PLAYER (UX-MNU-001)
  Standby,       // POWER-DŁUGO everywhere (UX-PWR-001)
  Wake,          // POWER-KLIK in STANDBY (UX-PWR-002)
  MenuGesture,   // MENU: rotation / KLIK / DWUKLIK / DŁUGO (UX-MNU-002/003)
  MenuExit,      // MENU: POWER-KLIK, draft discarded (UX-MNU-004)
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

enum Variant { kPlayerVolume, kPlayerNav, kPlayerLine, kVolume, kList, kSources, kMenu, kStandby, kNetSetup, kVariants };

}  // namespace

UiCore::Effect UiCore::effectFor(Action a, const UiInput& in) const {
  using X = Effect;
  //                       RotL               RotR               Click            Double            Long              PClick           PDouble    PLong
  static const X kTable[kVariants][8] = {
      /* PLAYER Głośność */ {X::OpenVolumeStep, X::OpenVolumeStep, X::PlayPause, X::OpenSources, X::OpenList, X::Mute, X::OpenMenu, X::Standby},
      /* PLAYER Nawigacja */ {X::OpenListMove, X::OpenListMove, X::PlayPause, X::OpenSources, X::OpenVolume, X::Mute, X::OpenMenu, X::Standby},
      /* PLAYER LINE */ {X::OpenListMove, X::OpenListMove, X::PlayPause, X::OpenSources, X::LineMessage, X::None, X::OpenMenu, X::Standby},
      /* GŁOŚNOŚĆ */ {X::VolumeStep, X::VolumeStep, X::Mute, X::None, X::VolumeClose, X::VolumeClose, X::None, X::Standby},
      /* STACJA */ {X::ListMove, X::ListMove, X::ListConfirm, X::None, X::ListCancel, X::ListCancel, X::None, X::Standby},
      /* ŹRÓDŁA */ {X::SourceMove, X::SourceMove, X::SourceConfirm, X::None, X::SourceCancel, X::SourceCancel, X::None, X::Standby},
      /* MENU */ {X::MenuGesture, X::MenuGesture, X::MenuGesture, X::MenuGesture, X::MenuGesture, X::MenuExit, X::None, X::Standby},
      /* STANDBY */ {X::None, X::None, X::None, X::None, X::None, X::Wake, X::None, X::None},
      /* NET_SETUP */ {X::None, X::None, X::None, X::None, X::None, X::None, X::None, X::Standby},
  };
  int v;
  switch (screen_) {
    case Screen::Player:
      v = in.line ? kPlayerLine : in.encoder == config::EncoderMode::Navigation ? kPlayerNav : kPlayerVolume;
      break;
    case Screen::Volume: v = kVolume; break;
    case Screen::Stations: v = kList; break;
    case Screen::Sources: v = kSources; break;
    case Screen::Menu: v = kMenu; break;
    case Screen::Standby: v = kStandby; break;
    case Screen::NetSetup: v = kNetSetup; break;
    default: return Effect::None;  // BOOT, GOODBYE and the prepared system screens take no gestures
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
  if (e == Effect::None) {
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
    case Effect::OpenMenu:
      menuLevel_ = 0;
      menuIndex_ = 0;
      editing_ = false;
      open(Screen::Menu, nowMs);
      break;
    case Effect::MenuGesture:
      menuAction(a, in, nowMs);
      break;
    case Effect::MenuExit:
      editing_ = false;  // the draft (and its preview) is dropped
      toPlayer(nowMs);
      break;
    case Effect::Standby:
      if (screen_ == Screen::Stations) port_.selectionCancel();  // no pending highlight survives
      editing_ = false;
      port_.standby(true);
      goodbye(nowMs);
      break;
    case Effect::Wake:
      port_.standby(false);
      toPlayer(nowMs);
      break;
    case Effect::None:
      break;
  }
}

void UiCore::goodbye(uint32_t nowMs) {
  systemText_.clear();
  open(Screen::Goodbye, nowMs);
  goodbyeUntilMs_ = nowMs + cfg_.goodbyeMs;
}

// ---- MENU (UX_CONTRACT §8) ----
namespace {

enum class Item : uint8_t {
  Audio, Display, Info,                                                     // root
  OutputMode, MaxVolume, StartupMode, StartupVolume, EncoderMode,          // AUDIO
  Brightness, ScrollSpeed, ScrollPause, ReturnTimeout,                     // WYŚWIETLACZ
  InfoVersion, InfoIp, InfoNetwork, InfoSource, InfoMemory, InfoUptime,    // INFORMACJE
};
enum class Kind : uint8_t { Submenu, Toggle, Edit, ReadOnly };

const char* const kLevelNames[] = {"MENU", "AUDIO", "WYŚWIETLACZ", "INFORMACJE"};

std::vector<Item> menuItems(uint8_t level, const UiInput& in) {
  switch (level) {
    case 1: {
      std::vector<Item> v{Item::OutputMode, Item::MaxVolume, Item::StartupMode};
      // the start value applies to the local output with the fixed rule (LINE: fixed level)
      if (!in.line && in.settings.startupMode == config::StartupMode::Fixed) v.push_back(Item::StartupVolume);
      v.push_back(Item::EncoderMode);
      return v;
    }
    case 2:
      // Spectrum, theme, contrast/invert and orientation: not supported on this class, hidden
      return {Item::Brightness, Item::ScrollSpeed, Item::ScrollPause, Item::ReturnTimeout};
    case 3:
      return {Item::InfoVersion, Item::InfoIp, Item::InfoNetwork, Item::InfoSource, Item::InfoMemory, Item::InfoUptime};
    default:
      return {Item::Audio, Item::Display, Item::Info};
  }
}

Kind kindOf(Item it) {
  switch (it) {
    case Item::Audio:
    case Item::Display:
    case Item::Info: return Kind::Submenu;
    case Item::OutputMode:
    case Item::StartupMode:
    case Item::EncoderMode: return Kind::Toggle;
    case Item::MaxVolume:
    case Item::StartupVolume:
    case Item::Brightness:
    case Item::ScrollSpeed:
    case Item::ScrollPause:
    case Item::ReturnTimeout: return Kind::Edit;
    default: return Kind::ReadOnly;
  }
}

struct EditRange {
  int lo, hi, step;
};

EditRange rangeOf(Item it) {
  switch (it) {
    case Item::MaxVolume: return {config::kMaxVolumeMin, config::kVolumeMax, 1};
    case Item::StartupVolume: return {0, config::kVolumeMax, 1};
    case Item::Brightness: return {config::kBrightnessMin, config::kBrightnessMax, 5};
    case Item::ScrollSpeed: return {config::kScrollSpeedMin, config::kScrollSpeedMax, 10};
    case Item::ScrollPause: return {0, config::kScrollPauseMaxDs, 5};
    case Item::ReturnTimeout: return {0, config::kReturnTimeoutMaxS, 5};
    default: return {0, 0, 1};
  }
}

int valueOf(Item it, const config::UserSettings& s) {
  switch (it) {
    case Item::MaxVolume: return s.maxVolume;
    case Item::StartupVolume: return s.startupVolume;
    case Item::Brightness: return s.brightness;
    case Item::ScrollSpeed: return s.scrollSpeed;
    case Item::ScrollPause: return s.scrollPauseDs;
    case Item::ReturnTimeout: return s.returnTimeoutS;
    default: return 0;
  }
}

audio::SettingsPatch patchOf(Item it, int value) {
  audio::SettingsPatch p;
  switch (it) {
    case Item::MaxVolume: p.maxVolume = value; break;
    case Item::StartupVolume: p.startupVolume = value; break;
    case Item::Brightness: p.brightness = value; break;
    case Item::ScrollSpeed: p.scrollSpeed = value; break;
    case Item::ScrollPause: p.scrollPauseDs = value; break;
    case Item::ReturnTimeout: p.returnTimeoutS = value; break;
    default: break;
  }
  return p;
}

audio::SettingsPatch togglePatch(Item it, const config::UserSettings& s) {
  audio::SettingsPatch p;
  if (it == Item::OutputMode) {
    p.outputMode = s.outputMode == config::OutputMode::Line ? config::OutputMode::Local : config::OutputMode::Line;
  } else if (it == Item::StartupMode) {
    p.startupMode = s.startupMode == config::StartupMode::Last ? config::StartupMode::Fixed : config::StartupMode::Last;
  } else if (it == Item::EncoderMode) {
    p.encoderMode =
        s.encoderMode == config::EncoderMode::Navigation ? config::EncoderMode::Volume : config::EncoderMode::Navigation;
  }
  return p;
}

const char* labelOf(Item it, const UiInput& in) {
  switch (it) {
    case Item::Audio: return "Audio";
    case Item::Display: return "Wyświetlacz";
    case Item::Info: return "Informacje";
    case Item::OutputMode: return "Tryb wyjścia";
    case Item::MaxVolume: return in.line ? "Poziom LINE" : "Maksymalna głośność";  // UX-LVL-007
    case Item::StartupMode: return "Głośność po starcie";
    case Item::StartupVolume: return "Wartość po starcie";
    case Item::EncoderMode: return "Tryb enkodera";
    case Item::Brightness: return "Jasność";
    case Item::ScrollSpeed: return "Prędkość przewijania";
    case Item::ScrollPause: return "Pauza przewijania";
    case Item::ReturnTimeout: return "Czas powrotu";
    case Item::InfoVersion: return "Wersja";
    case Item::InfoIp: return "IP";
    case Item::InfoNetwork: return "Sieć";
    case Item::InfoSource: return "Źródło";
    case Item::InfoMemory: return "Pamięć";
    case Item::InfoUptime: return "Czas pracy";
  }
  return "";
}

std::string numberText(Item it, int v) {
  char buf[32];
  switch (it) {
    case Item::ScrollSpeed: std::snprintf(buf, sizeof(buf), "%d px/s", v); break;
    case Item::ScrollPause: std::snprintf(buf, sizeof(buf), "%d,%d s", v / 10, v % 10); break;
    case Item::ReturnTimeout:
      if (v == 0) return "wyłączony";
      std::snprintf(buf, sizeof(buf), "%d s", v);
      break;
    default: std::snprintf(buf, sizeof(buf), "%d%%", v); break;
  }
  return buf;
}

std::string valueText(Item it, const UiInput& in) {
  const config::UserSettings& s = in.settings;
  char buf[64];
  switch (it) {
    case Item::OutputMode: return s.outputMode == config::OutputMode::Line ? "LINE" : "Lokalne";
    case Item::StartupMode: return s.startupMode == config::StartupMode::Last ? "Ostatnia" : "Stała";
    case Item::EncoderMode: return s.encoderMode == config::EncoderMode::Navigation ? "Nawigacja" : "Głośność";
    case Item::InfoVersion: return in.firmware;
    case Item::InfoIp: return in.network && !in.ip.empty() ? in.ip : "---";
    case Item::InfoNetwork:
      if (!in.network) return "brak sieci";
      std::snprintf(buf, sizeof(buf), "%s, %d dBm", in.ssid.empty() ? "Wi-Fi" : in.ssid.c_str(), in.rssi);
      return buf;
    case Item::InfoSource: return sourceName(in.source);
    case Item::InfoMemory:
      std::snprintf(buf, sizeof(buf), "%lu KiB / PSRAM %lu KiB", static_cast<unsigned long>(in.heapFree / 1024),
                    static_cast<unsigned long>(in.psramFree / 1024));
      return buf;
    case Item::InfoUptime:
      std::snprintf(buf, sizeof(buf), "%lu h %02lu min", static_cast<unsigned long>(in.uptimeS / 3600),
                    static_cast<unsigned long>((in.uptimeS / 60) % 60));
      return buf;
    default:
      if (kindOf(it) == Kind::Edit) return numberText(it, valueOf(it, s));
      return "";
  }
}

}  // namespace

void UiCore::menuCommit(const audio::SettingsPatch& p, uint32_t revision, uint32_t nowMs) {
  audio::SettingsPatch q = p;
  q.expectedRevision = revision;
  switch (port_.applySettings(q)) {
    case audio::LevelStatus::Changed:
    case audio::LevelStatus::Unchanged: break;
    case audio::LevelStatus::Conflict: message("Zmieniono w WWW", nowMs); break;  // nothing overwritten
    case audio::LevelStatus::InvalidValue: message("Błędna wartość", nowMs); break;
    default: message("Błąd zapisu", nowMs); break;
  }
}

void UiCore::menuAction(Action a, const UiInput& in, uint32_t nowMs) {
  lastUserMs_ = nowMs;
  const std::vector<Item> items = menuItems(menuLevel_, in);
  if (menuIndex_ >= static_cast<int>(items.size())) menuIndex_ = static_cast<int>(items.size()) - 1;
  if (menuIndex_ < 0) menuIndex_ = 0;
  const Item it = items[menuIndex_];
  const int dir = a == Action::RotateLeft ? -1 : 1;
  if (editing_) {
    const EditRange r = rangeOf(it);
    switch (a) {
      case Action::RotateLeft:
      case Action::RotateRight: {
        int v = draft_ + dir * r.step;
        if (v < r.lo) v = r.lo;
        if (v > r.hi) v = r.hi;
        draft_ = v;
        break;
      }
      case Action::Click:  // saves and stays on the item (UX-MNU-003)
        editing_ = false;
        menuCommit(patchOf(it, draft_), editRevision_, nowMs);
        break;
      default:  // DWUKLIK / DŁUGO: the draft is dropped, the item stays (UXD-057)
        editing_ = false;
        break;
    }
    return;
  }
  switch (a) {
    case Action::RotateLeft:
    case Action::RotateRight: {
      const int next = menuIndex_ + dir;
      if (next >= 0 && next < static_cast<int>(items.size())) menuIndex_ = next;  // no wrap
      break;
    }
    case Action::Click:
      switch (kindOf(it)) {
        case Kind::Submenu:
          menuParentIndex_ = menuIndex_;
          menuLevel_ = static_cast<uint8_t>(it == Item::Audio ? 1 : it == Item::Display ? 2 : 3);
          menuIndex_ = 0;
          break;
        case Kind::Toggle:
          menuCommit(togglePatch(it, in.settings), in.settingsRevision, nowMs);
          break;
        case Kind::Edit:
          editing_ = true;
          draft_ = valueOf(it, in.settings);
          editRevision_ = in.settingsRevision;
          break;
        case Kind::ReadOnly:
          ++ignored_;
          break;
      }
      break;
    default:  // DWUKLIK / DŁUGO: a level up; at the root PLAYER
      if (menuLevel_ == 0) {
        toPlayer(nowMs);
      } else {
        menuLevel_ = 0;
        menuIndex_ = menuParentIndex_;
      }
      break;
  }
}

void UiCore::menuView(ViewModel& v, const UiInput& in) const {
  const std::vector<Item> items = menuItems(menuLevel_, in);
  int idx = menuIndex_;
  if (idx >= static_cast<int>(items.size())) idx = static_cast<int>(items.size()) - 1;
  if (idx < 0) idx = 0;
  const Item it = items[idx];
  v.header = kLevelNames[menuLevel_];
  char buf[16];
  std::snprintf(buf, sizeof(buf), "%d/%d", idx + 1, static_cast<int>(items.size()));
  v.footerLeft = buf;
  v.hasPrev = idx > 0;
  v.hasNext = idx + 1 < static_cast<int>(items.size());
  const std::string label = labelOf(it, in);
  if (editing_) {
    v.header = std::string(kLevelNames[menuLevel_]) + " • EDYCJA";
    v.center = label + ": " + numberText(it, draft_);
    v.footerRight = "KLIK zapisuje";
    if (it == Item::Brightness) v.brightness = static_cast<uint8_t>(draft_);  // live preview only
    if (it == Item::ScrollSpeed) v.scrollPxPerS = static_cast<uint32_t>(draft_);
    if (it == Item::ScrollPause) v.scrollPauseMs = static_cast<uint32_t>(draft_) * 100u;
    return;
  }
  const std::string value = valueText(it, in);
  v.center = value.empty() ? label : label + ": " + value;
  v.centerPrivate = it == Item::InfoNetwork && in.network;
}

void UiCore::tick(const UiInput& in, uint32_t nowMs) {
  vu_.update(in.vuLeft, in.vuRight, in.audioState == audio::State::Playing, nowMs);
  if (!overlay_.empty() && static_cast<int32_t>(nowMs - overlayUntilMs_) >= 0) overlay_.clear();
  // SOFT_STANDBY follows the power state (local POWER, API standby, wake by an explicit play)
  if (screen_ != Screen::Boot) {
    if (in.standby && screen_ != Screen::Goodbye && screen_ != Screen::Standby) {
      if (screen_ == Screen::Stations) port_.selectionCancel();
      editing_ = false;
      goodbye(nowMs);
    } else if (!in.standby && (screen_ == Screen::Standby || screen_ == Screen::Goodbye)) {
      toPlayer(nowMs);  // woken: PLAYER drawn again (the owner redraws the whole panel)
    } else if (screen_ == Screen::Goodbye && static_cast<int32_t>(nowMs - goodbyeUntilMs_) >= 0) {
      open(Screen::Standby, nowMs);
    }
    // M4e: the configuration AP takes the panel (its name, password and address must be
    // readable) until it closes; a pending selection or a menu draft is dropped.
    if (in.netSetup && screen_ != Screen::NetSetup && screen_ != Screen::Goodbye && screen_ != Screen::Standby) {
      if (screen_ == Screen::Stations) port_.selectionCancel();
      editing_ = false;
      open(Screen::NetSetup, nowMs);
    } else if (!in.netSetup && screen_ == Screen::NetSetup) {
      toPlayer(nowMs);
    }
  }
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
    case Screen::Menu:  // MENU: the draft is dropped (UX-MNU-004)
      if (in.returnTimeoutMs != 0 && nowMs - lastUserMs_ >= in.returnTimeoutMs) {
        editing_ = false;
        toPlayer(nowMs);
      }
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
  if (screen_ == Screen::Menu) {
    ViewModel mv;
    menuView(mv, in);
    key += mv.center;
  }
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
  v.artist = in.artist;
  v.title = in.title;
  v.state = stateText(in);
  if (isBt(in)) {
    // The station line carries the album; without one a placeholder (no stale radio station).
    v.station = in.album;
    const bool phone = in.btState == BtUiState::Connected || in.btState == BtUiState::Playing ||
                       in.btState == BtUiState::Paused;
    v.placeholder = phone ? "Brak metadanych" : "Brak telefonu";
    v.tone = btTone(in.btState);
    v.format = in.btState == BtUiState::Playing ? formatText(in) : "";
  } else if (isHa(in)) {
    // The station line carries the media album; no stale radio station.
    v.station = in.album;
    v.placeholder = in.haState == HaUiState::Idle ? "Brak mediów" : "Home Assistant";
    v.tone = haTone(in.haState);
    v.format = in.haState == HaUiState::Playing ? formatText(in) : "";
  } else {
    v.station = in.station;
    switch (in.audioState) {
      case audio::State::Playing: v.tone = ViewModel::Tone::Ok; break;
      case audio::State::Connecting:
      case audio::State::Retrying:
      case audio::State::WaitingNetwork: v.tone = ViewModel::Tone::Busy; break;
      case audio::State::Error: v.tone = ViewModel::Tone::Error; break;
      case audio::State::Idle: v.tone = ViewModel::Tone::Idle; break;
    }
    v.format = in.audioState == audio::State::Playing ? formatText(in) : "";
  }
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
  v.brightness = in.settings.brightness;
  v.scrollPxPerS = in.settings.scrollSpeed;
  v.scrollPauseMs = static_cast<uint32_t>(in.settings.scrollPauseDs) * 100u;
  v.panelOff = screen_ == Screen::Standby;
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
      menuView(v, in);
      break;
    case Screen::Standby:
      break;
    case Screen::NetSetup: {
      v.header = "KONFIGURACJA WI-FI";
      v.apSsid = in.apSsid;
      // Groups of four for reading off the panel; the password itself has no spaces.
      for (size_t i = 0; i < in.apPassword.size(); ++i) {
        if (i > 0 && i % 4 == 0) v.apPassword += ' ';
        v.apPassword += in.apPassword[i];
      }
      v.portalUrl = in.portalUrl;
      v.state = in.netSetupStatus;
      v.tone = in.netSetupError ? ViewModel::Tone::Error : in.netSetupOk ? ViewModel::Tone::Ok : ViewModel::Tone::Busy;
      break;
    }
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
    if (station.empty() && placeholder != "Brak stacji") put("placeholder", placeholder);
    put("artist", artist);
    put("title", title);
    put("state", state);
    put("format", format);
    std::snprintf(buf, sizeof(buf), "%u%s%s", static_cast<unsigned>(volume), muted ? " mute" : "", line ? " line" : "");
    put("volume", buf);
    put("network", network ? (ip.empty() ? std::string("up") : ip) : std::string("down"));
    std::snprintf(buf, sizeof(buf), "%u,%u peak %u,%u", vu.left, vu.right, vu.peakLeft, vu.peakRight);
    put("vu", buf);
  } else if (screen == Screen::Standby) {
    put("panel", "off");
  } else if (screen == Screen::NetSetup) {
    put("header", header);
    put("ap", apSsid);
    put("password", apPassword.empty() ? std::string() : std::string("<redacted>"));
    put("portal", portalUrl);
    put("state", state);
  } else {
    if (!header.empty()) put("header", header);
    put("center", centerPrivate ? std::string("<private>") : center);
    if (!footerLeft.empty()) put("footer_left", footerLeft);
    if (!footerRight.empty()) put("footer_right", footerRight);
  }
  if (!overlay.empty()) put("overlay", overlay);
  if (!setupCode.empty()) put("setup", "<redacted>");
  if (brightness != 100) put("brightness", std::to_string(brightness));
  return s;
}

HeadlessPower headlessPower(Action a, bool standby, bool line) {
  if (standby) return a == Action::PowerClick ? HeadlessPower::Wake : HeadlessPower::None;
  if (a == Action::PowerLong) return HeadlessPower::Standby;
  if (a == Action::PowerClick && !line) return HeadlessPower::ToggleMute;
  return HeadlessPower::None;
}

}  // namespace voxone::ui
