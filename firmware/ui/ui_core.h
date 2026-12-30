// UI Core (VOX-GEN2-20, M5a): screen state, transitions by the gesture table of UX_CONTRACT §3,
// texts and the view model for every display class. Pure logic, host-tested (test/test_ui):
// no display, no HTTP, no audio library. Time is injected (nowMs) - timeouts, overlays, scrolling
// and the VU filter are deterministic.
//
// One source of truth: UiInput is a copy of the CORE services' state (audio snapshot, level
// control, radio player selection, network) taken by the owner; UI Core never keeps its own copy
// of a setting. Commands go back through UiPort to the same service calls the API uses
// (radio::RadioPlayer, audio::LevelControl), so the rules (limit, MUTE, LINE, pending selection,
// no reload of the station that plays) exist once, in CORE.
//
// Implemented screens: BOOT, PLAYER, GŁOŚNOŚĆ, STACJA, ŹRÓDŁA. Prepared (model and renderer only,
// not reachable by gestures in M5a): MENU, ERROR, UPDATE, GOODBYE. POWER-DWUKLIK (MENU) and
// POWER-DŁUGO (SOFT_STANDBY) have no effect until those stages exist.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "audio/audio_engine.h"
#include "config/user_settings.h"
#include "core/selection_session.h"
#include "ui/vu_filter.h"

namespace voxone::ui {

enum class Action : uint8_t {
  RotateLeft,
  RotateRight,
  Click,
  DoubleClick,
  Long,
  PowerClick,
  PowerDouble,
  PowerLong,
};
const char* actionId(Action a);
bool parseAction(const char* text, Action& out);  // "rotl", "rotr", "click", "double", "long", "pclick", "pdouble", "plong"

enum class Screen : uint8_t { Boot, Player, Volume, Stations, Sources, Menu, Error, Update, Goodbye };
const char* screenId(Screen s);

// Copy of the services' state (taken under the owner's locks).
struct UiInput {
  // audio (AudioService snapshot)
  audio::State audioState = audio::State::Idle;
  audio::Error audioError = audio::Error::None;
  audio::Error audioCause = audio::Error::None;
  int httpStatus = 0;
  uint8_t retries = 0;
  uint8_t maxRetries = 0;
  std::string codec;      // "MP3", "" = unknown
  uint32_t bitrate = 0;   // bit/s, 0 = unknown
  uint32_t sampleRate = 0;
  uint8_t vuLeft = 0;     // 0..255 from the audio path
  uint8_t vuRight = 0;
  std::string artist;       // ICY "Artist - Title" split by the radio service (radio::splitStreamTitle)
  std::string title;
  // radio
  std::string station;      // name of the station that plays / was started ("" = none)
  bool temporary = false;   // a search result not saved
  uint32_t playingId = 0;   // saved station currently active (0 = none)
  uint32_t stationCount = 0;
  bool selectionOpen = false;    // pending highlight in the radio player (shared with the API)
  int selectionIndex = -1;
  uint32_t selectionId = 0;
  std::string selectionName;
  // level control
  uint8_t volume = 0;
  bool muted = false;
  bool line = false;             // output mode LINE (no local volume, no MUTE)
  config::EncoderMode encoder = config::EncoderMode::Volume;  // effective (LINE: navigation)
  uint32_t returnTimeoutMs = 10000;  // "Czas powrotu", 0 = off
  // sources
  core::Source source = core::Source::Radio;
  std::vector<core::Source> sources{core::Source::Radio};  // available, UX-SRC-005 order
  // network
  bool network = false;
  std::string ip;               // "" = unknown
  // system
  std::string setupCode;        // display only (UX-SEC-001): never in toText()/logs
  bool demo = false;            // synthetic feed (M0 display tester): marked on screen
  std::string firmware;         // boot splash: "2.0.6 (build)" (VERSIONING: the TFT shows the build)
};

// Commands to the CORE services (device: the same calls as the API; host: a recording fake).
class UiPort {
 public:
  virtual ~UiPort() = default;
  virtual void playPause() = 0;              // UX-PLY-009 (radio LIVE: stop / new connection)
  virtual void toggleMute() = 0;             // level control (refused in LINE by the service too)
  virtual void volumeStep(int delta) = 0;    // user scale, clamped 0..100 by level control
  // Radio player selection. true = a selection is open afterwards. The owner takes a fresh
  // UiInput after handle(), so the next tick sees the services' new state.
  virtual bool selectionOpen() = 0;          // at the anchor (current or last station), no move
  virtual bool selectionMove(int dir) = 0;   // opens at the anchor and moves; no wrap, no play
  virtual void selectionConfirm() = 0;       // plays the highlight; the playing one is not reloaded
  virtual void selectionCancel() = 0;
  virtual void selectSource(core::Source s) = 0;  // no-op for the active source (UX-SRC-003)
};

struct UiConfig {
  uint32_t overlayMs = 1500;      // short message (UX_CONTRACT §15.2 technical value)
  // Adaptive volume step (UX-VOL-003): turns closer than fastGapMs in one direction form a
  // streak; streak >= step2After -> 2, >= step5After -> 5; a slower turn starts again at 1.
  uint32_t fastGapMs = 120;
  uint8_t step2After = 4;
  uint8_t step5After = 8;
  VuConfig vu;
};

// Screen content for the presentation of every class (UI_CORE §4). Deterministic: the same input,
// actions and time give the same model.
struct ViewModel {
  Screen screen = Screen::Boot;
  uint32_t nowMs = 0;
  bool demo = false;
  // PLAYER
  std::string sourceName;     // "Radio internetowe"
  std::string sourceShort;    // "RADIO"
  std::string station;        // "" = no station
  std::string artist;
  std::string title;
  std::string state;          // "Gra", "Łączenie…", "Zatrzymano", "Brak sieci", "Błąd: …"
  enum class Tone : uint8_t { Idle, Busy, Ok, Error } tone = Tone::Idle;
  std::string format;         // "MP3 · 128 kbit/s" ("" = unknown)
  uint8_t volume = 0;
  bool muted = false;
  bool line = false;
  bool network = false;
  std::string ip;             // "" = unknown
  VuLevels vu;
  uint32_t titleSinceMs = 0;  // scroll restart point of the title (UX-SCR-005)
  // three-zone screens (GŁOŚNOŚĆ, STACJA, ŹRÓDŁA; later PLIKI, MENU)
  std::string header;
  std::string center;
  bool centerNumber = false;  // GŁOŚNOŚĆ: big value (digits / MUTE)
  uint8_t slider = 0;         // GŁOŚNOŚĆ: value bar 0..100
  std::string footerLeft;     // "3/12", "IP: …"
  std::string footerRight;    // "GRA", "AKTYWNE"
  bool hasPrev = false, hasNext = false;  // list edges (no wrap)
  uint32_t centerSinceMs = 0;
  // overlay (short message), "" = none
  std::string overlay;
  std::string setupCode;      // display only

  std::string toText() const;  // golden / VXUI1 dump (setup code redacted)
};

class UiCore {
 public:
  UiCore(UiPort& port, UiConfig cfg = {});

  void begin(uint32_t nowMs);                    // BOOT until bootDone()
  void bootDone(uint32_t nowMs);                 // cold start finished: PLAYER (UX-PWR-005)
  void handle(Action a, const UiInput& in, uint32_t nowMs);
  // Applies the timeouts, follows the services (selection opened/closed by the API, LINE entered
  // while GŁOŚNOŚĆ is open...) and advances the VU filter. Call every frame.
  void tick(const UiInput& in, uint32_t nowMs);
  ViewModel view(const UiInput& in, uint32_t nowMs) const;

  Screen screen() const { return screen_; }
  uint32_t ignored() const { return ignored_; }  // gestures without an action (UX-GEN-001)
  // Prepared screens (not reachable by gestures in M5a): shown by the owner (goodbye, error).
  void showSystem(Screen s, const std::string& text, uint32_t nowMs);

 private:
  enum class Effect : uint8_t;
  Effect effectFor(Action a, const UiInput& in) const;
  void apply(Effect e, Action a, const UiInput& in, uint32_t nowMs);
  void toPlayer(uint32_t nowMs);
  void open(Screen s, uint32_t nowMs);
  void message(const char* text, uint32_t nowMs);
  int volumeStep(int dir, uint32_t nowMs);

  UiPort& port_;
  UiConfig cfg_;
  Screen screen_ = Screen::Boot;
  uint32_t lastUserMs_ = 0;      // GŁOŚNOŚĆ / ŹRÓDŁA timeout (STACJA: the radio player's session)
  uint32_t screenSinceMs_ = 0;
  int sourceHighlight_ = 0;
  std::string overlay_;
  uint32_t overlayUntilMs_ = 0;
  int streakDir_ = 0;
  uint8_t streak_ = 0;
  uint32_t lastTurnMs_ = 0;
  bool selectionSeen_ = false;   // the selection was open at the previous tick
  std::string titleKey_;         // scroll restart keys
  uint32_t titleSinceMs_ = 0;
  std::string centerKey_;
  uint32_t centerSinceMs_ = 0;
  std::string systemText_;
  uint32_t ignored_ = 0;
  VuFilter vu_;
};

// Polish texts (UX-GEN-003).
const char* sourceName(core::Source s);
const char* sourceShort(core::Source s);
std::string stateText(const UiInput& in);
std::string formatText(const UiInput& in);

}  // namespace voxone::ui
