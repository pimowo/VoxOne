// Host test (VOX-GEN2-20, M5a): UI Core and the display presentations.
//  - gesture table of UX_CONTRACT §3 for every implemented screen variant (PLAYER Głośność /
//    Nawigacja / LINE, GŁOŚNOŚĆ, STACJA, ŹRÓDŁA): each cell gives the expected command and screen,
//    the sub-screens open only from PLAYER and close by exit, cancel or timeout;
//  - selection through the radio player's session (pending, confirm, the playing station not
//    reloaded, API next/prev opens STACJA, the session timeout closes it);
//  - levels: adaptive step, MUTE instead of the number, LINE without GŁOŚNOŚĆ and MUTE;
//  - VU filter: attack, release, peak hold/fall, neutral without audio, deterministic;
//  - texts, scrolling (restart on a new title), stream title split, setup code redaction;
//  - renderers: no port calls, region invalidation (a VU step draws only the VU), golden frame
//    hashes of both classes (VOXONE_UI_DUMP=<dir> writes the frames for scripts/ui_frames.py).
#include <unity.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

#include "core/power_state.h"
#include "radio/stream_title.h"
#include "ui/demo_feed.h"
#include "ui/assets.h"
#include "ui/canvas.h"
#include "ui/renderers.h"
#include "ui/ui_core.h"
#include "ui/vu_filter.h"

using namespace voxone;
using ui::Action;
using ui::Screen;

void setUp() {}
void tearDown() {}

namespace {

// Radio player + level control stand-in: the same observable rules as radio::RadioPlayer
// selection and audio::LevelControl, recorded for the assertions.
struct FakeServices : ui::UiPort {
  std::vector<std::string> stations{"Radio Jeden", "Dwójka", "Trójka", "Chillout Lounge Extended Mix FM"};
  int playing = 0;          // index of the active station, -1 = none
  bool selOpen = false;
  int selIndex = -1;
  int volume = 30;
  bool muted = false;
  bool line = false;
  core::Source source = core::Source::Radio;
  std::vector<std::string> log;
  int plays = 0;

  void playPause() override { log.push_back("playpause"); }
  void toggleMute() override {
    if (line) {
      log.push_back("mute-refused");
      return;
    }
    muted = !muted;
    log.push_back(muted ? "mute" : "unmute");
  }
  void volumeStep(int d) override {
    if (line) return;
    volume = std::max(0, std::min(100, volume + d));
    muted = false;  // a turn in MUTE ends MUTE (level control rule)
    log.push_back("vol" + std::to_string(d));
  }
  bool selectionOpen() override {
    if (stations.empty()) return false;
    if (!selOpen) {
      selOpen = true;
      selIndex = playing >= 0 ? playing : 0;
    }
    log.push_back("sel-open");
    return true;
  }
  bool selectionMove(int dir) override {
    if (stations.empty()) return false;
    if (!selOpen) {
      selOpen = true;
      selIndex = playing >= 0 ? playing : 0;
    }
    const int n = static_cast<int>(stations.size());
    selIndex = std::max(0, std::min(n - 1, selIndex + dir));
    log.push_back("sel-move" + std::to_string(dir));
    return true;
  }
  void selectionConfirm() override {
    if (!selOpen) return;
    selOpen = false;
    if (selIndex != playing) {
      playing = selIndex;
      ++plays;
      log.push_back("play" + std::to_string(selIndex));
    } else {
      log.push_back("confirm-same");
    }
  }
  void selectionCancel() override {
    selOpen = false;
    log.push_back("sel-cancel");
  }
  void selectSource(core::Source s) override {
    source = s;
    log.push_back(std::string("source-") + ui::sourceShort(s));
  }
  // M5b: settings with the revision rule of LevelControl, power state
  config::UserSettings settings;
  uint32_t revision = 1;
  bool standbyOn = false;
  audio::LevelStatus applySettings(const audio::SettingsPatch& p) override {
    if (p.expectedRevision && *p.expectedRevision != revision) {
      log.push_back("settings-conflict");
      return audio::LevelStatus::Conflict;
    }
    config::UserSettings n = settings;
    if (p.brightness) n.brightness = static_cast<uint8_t>(*p.brightness);
    if (p.maxVolume) n.maxVolume = static_cast<uint8_t>(*p.maxVolume);
    if (p.startupVolume) n.startupVolume = static_cast<uint8_t>(*p.startupVolume);
    if (p.returnTimeoutS) n.returnTimeoutS = static_cast<uint8_t>(*p.returnTimeoutS);
    if (p.scrollSpeed) n.scrollSpeed = static_cast<uint8_t>(*p.scrollSpeed);
    if (p.scrollPauseDs) n.scrollPauseDs = static_cast<uint8_t>(*p.scrollPauseDs);
    if (p.outputMode) n.outputMode = *p.outputMode;
    if (p.startupMode) n.startupMode = *p.startupMode;
    if (p.encoderMode) n.encoderMode = *p.encoderMode;
    if (n == settings) return audio::LevelStatus::Unchanged;
    settings = n;
    ++revision;
    line = n.outputMode == config::OutputMode::Line;
    log.push_back("settings");
    return audio::LevelStatus::Changed;
  }
  void standby(bool on) override {
    standbyOn = on;
    log.push_back(on ? "standby" : "wake");
  }

  ui::UiInput input() const {
    ui::UiInput in;
    in.audioState = playing >= 0 ? audio::State::Playing : audio::State::Idle;
    in.codec = "MP3";
    in.bitrate = 128000;
    in.station = playing >= 0 ? stations[playing] : "";
    in.playingId = playing >= 0 ? static_cast<uint32_t>(playing + 1) : 0;
    in.stationCount = static_cast<uint32_t>(stations.size());
    in.selectionOpen = selOpen;
    in.selectionIndex = selOpen ? selIndex : -1;
    in.selectionId = selOpen ? static_cast<uint32_t>(selIndex + 1) : 0;
    in.selectionName = selOpen ? stations[selIndex] : "";
    in.volume = static_cast<uint8_t>(volume);
    in.muted = muted;
    in.line = line;
    in.encoder = encoder;
    in.source = source;
    in.sources = sources;
    in.network = true;
    in.ip = "192.0.2.10";  // documentation range (RFC 5737)
    in.settings = settings;
    in.settingsRevision = revision;
    in.standby = standbyOn;
    in.returnTimeoutMs = static_cast<uint32_t>(settings.returnTimeoutS) * 1000u;
    in.firmware = "2.0.7 (test)";
    in.ssid = "LabNet";
    in.rssi = -61;
    in.heapFree = 120 * 1024;
    in.psramFree = 7000 * 1024;
    in.uptimeS = 3 * 3600 + 25 * 60;
    return in;
  }
  config::EncoderMode encoder = config::EncoderMode::Volume;
  std::vector<core::Source> sources{core::Source::Radio, core::Source::Bluetooth};
};

struct Rig {
  FakeServices svc;
  ui::UiCore core{svc};
  uint32_t now = 1000;
  Rig() {
    core.begin(0);
    core.bootDone(now);
    core.tick(svc.input(), now);
  }
  void act(Action a, uint32_t dt = 200) {
    now += dt;
    core.handle(a, svc.input(), now);
    core.tick(svc.input(), now);
  }
  void wait(uint32_t ms) {
    now += ms;
    core.tick(svc.input(), now);
  }
  std::string last() const { return svc.log.empty() ? "" : svc.log.back(); }
};

// --- gesture table -------------------------------------------------------------------------

void test_boot_takes_no_gestures() {
  FakeServices svc;
  ui::UiCore core(svc);
  core.begin(0);
  for (int a = 0; a < 8; ++a) core.handle(static_cast<Action>(a), svc.input(), 10);
  TEST_ASSERT_EQUAL(Screen::Boot, core.screen());
  TEST_ASSERT_EQUAL(0, svc.log.size());
  TEST_ASSERT_EQUAL_UINT32(8, core.ignored());
  core.bootDone(20);
  TEST_ASSERT_EQUAL(Screen::Player, core.screen());
  core.bootDone(30);  // idempotent
  TEST_ASSERT_EQUAL(Screen::Player, core.screen());
}

void test_player_volume_mode_row() {
  Rig r;
  r.act(Action::Click);
  TEST_ASSERT_EQUAL_STRING("playpause", r.last().c_str());
  TEST_ASSERT_EQUAL(Screen::Player, r.core.screen());
  r.act(Action::PowerClick);
  TEST_ASSERT_EQUAL_STRING("mute", r.last().c_str());
  TEST_ASSERT_EQUAL(Screen::Player, r.core.screen());
  r.act(Action::PowerClick);
  r.act(Action::RotateRight);
  TEST_ASSERT_EQUAL(Screen::Volume, r.core.screen());
  TEST_ASSERT_EQUAL_STRING("vol1", r.last().c_str());
  TEST_ASSERT_EQUAL(31, r.svc.volume);
  r.act(Action::Long);
  TEST_ASSERT_EQUAL(Screen::Player, r.core.screen());
  r.act(Action::RotateLeft);
  TEST_ASSERT_EQUAL(Screen::Volume, r.core.screen());
  TEST_ASSERT_EQUAL(30, r.svc.volume);
  r.act(Action::PowerClick);  // GŁOŚNOŚĆ: POWER-KLIK = back
  TEST_ASSERT_EQUAL(Screen::Player, r.core.screen());
  r.act(Action::Long);  // Głośność mode: DŁUGO = list at the current item
  TEST_ASSERT_EQUAL(Screen::Stations, r.core.screen());
  TEST_ASSERT_EQUAL_STRING("sel-open", r.last().c_str());
  TEST_ASSERT_EQUAL(0, r.svc.selIndex);
  r.act(Action::Long);
  TEST_ASSERT_EQUAL(Screen::Player, r.core.screen());
  r.act(Action::DoubleClick);
  TEST_ASSERT_EQUAL(Screen::Sources, r.core.screen());
  const size_t before = r.svc.log.size();
  r.act(Action::Long);
  TEST_ASSERT_EQUAL(Screen::Player, r.core.screen());
  r.act(Action::PowerDouble);  // PLAYER: POWER-DWUKLIK opens MENU (M5b, UX-MNU-001)
  TEST_ASSERT_EQUAL(Screen::Menu, r.core.screen());
  r.act(Action::PowerClick);   // MENU: POWER-KLIK back to PLAYER
  TEST_ASSERT_EQUAL(Screen::Player, r.core.screen());
  TEST_ASSERT_EQUAL(before, r.svc.log.size());
}

void test_player_navigation_mode_row() {
  Rig r;
  r.svc.encoder = config::EncoderMode::Navigation;
  r.wait(10);
  r.act(Action::RotateRight);
  TEST_ASSERT_EQUAL(Screen::Stations, r.core.screen());
  TEST_ASSERT_EQUAL(1, r.svc.selIndex);
  TEST_ASSERT_EQUAL(0, r.svc.playing);  // pending only, nothing played
  TEST_ASSERT_EQUAL(0, r.svc.plays);
  r.act(Action::PowerClick);  // STACJA: POWER-KLIK = cancel
  TEST_ASSERT_EQUAL(Screen::Player, r.core.screen());
  TEST_ASSERT_FALSE(r.svc.selOpen);
  r.act(Action::Long);  // Nawigacja: DŁUGO = GŁOŚNOŚĆ
  TEST_ASSERT_EQUAL(Screen::Volume, r.core.screen());
  TEST_ASSERT_EQUAL(30, r.svc.volume);
  r.act(Action::RotateRight);  // in GŁOŚNOŚĆ the rotation is volume, whatever the mode
  TEST_ASSERT_EQUAL(31, r.svc.volume);
  r.act(Action::Long);
  r.act(Action::Click);
  TEST_ASSERT_EQUAL_STRING("playpause", r.last().c_str());
  r.act(Action::PowerClick);
  TEST_ASSERT_EQUAL_STRING("mute", r.last().c_str());
}

void test_player_line_row() {
  Rig r;
  r.svc.line = true;
  r.svc.encoder = config::EncoderMode::Navigation;  // LINE: effective navigation
  r.wait(10);
  r.act(Action::PowerClick);  // no MUTE in LINE
  TEST_ASSERT_EQUAL(0, r.svc.log.size());
  TEST_ASSERT_FALSE(r.svc.muted);
  r.act(Action::Long);
  TEST_ASSERT_EQUAL(Screen::Player, r.core.screen());
  ui::ViewModel v = r.core.view(r.svc.input(), r.now);
  TEST_ASSERT_EQUAL_STRING("LINE — stały poziom", v.overlay.c_str());
  r.wait(1600);
  v = r.core.view(r.svc.input(), r.now);
  TEST_ASSERT_TRUE(v.overlay.empty());
  r.act(Action::RotateLeft);
  TEST_ASSERT_EQUAL(Screen::Stations, r.core.screen());
  TEST_ASSERT_EQUAL(0, r.svc.selIndex);  // edge, no wrap
  r.act(Action::Click);
  TEST_ASSERT_EQUAL(Screen::Player, r.core.screen());
  TEST_ASSERT_EQUAL_STRING("confirm-same", r.last().c_str());  // the playing one is not reloaded
  TEST_ASSERT_EQUAL(0, r.svc.plays);
}

void test_line_closes_volume_screen() {
  Rig r;
  r.act(Action::RotateRight);
  TEST_ASSERT_EQUAL(Screen::Volume, r.core.screen());
  r.svc.line = true;  // LINE entered (API) while GŁOŚNOŚĆ is open
  r.wait(10);
  TEST_ASSERT_EQUAL(Screen::Player, r.core.screen());
}

void test_volume_screen_row_and_mute_view() {
  Rig r;
  r.act(Action::RotateRight);
  r.act(Action::Click);  // GŁOŚNOŚĆ: KLIK = MUTE
  TEST_ASSERT_TRUE(r.svc.muted);
  TEST_ASSERT_EQUAL(Screen::Volume, r.core.screen());
  ui::ViewModel v = r.core.view(r.svc.input(), r.now);
  TEST_ASSERT_EQUAL_STRING("MUTE", v.center.c_str());
  TEST_ASSERT_EQUAL_STRING("GŁOŚNOŚĆ • MUTE", v.header.c_str());
  TEST_ASSERT_EQUAL_STRING("IP: 192.0.2.10", v.footerLeft.c_str());
  const size_t n = r.svc.log.size();
  r.act(Action::DoubleClick);  // no action, not swallowed into another screen
  r.act(Action::PowerDouble);
  TEST_ASSERT_EQUAL(n, r.svc.log.size());
  TEST_ASSERT_EQUAL(Screen::Volume, r.core.screen());
  r.act(Action::RotateRight);  // a turn in MUTE ends MUTE (level control)
  TEST_ASSERT_FALSE(r.svc.muted);
  v = r.core.view(r.svc.input(), r.now);
  TEST_ASSERT_EQUAL_STRING("32%", v.center.c_str());
  TEST_ASSERT_EQUAL_UINT8(32, v.slider);
}

void test_volume_ip_unknown() {
  Rig r;
  r.act(Action::RotateRight);
  ui::UiInput in = r.svc.input();
  in.network = false;
  TEST_ASSERT_EQUAL_STRING("IP: ---", r.core.view(in, r.now).footerLeft.c_str());
  in.network = true;
  in.ip.clear();
  TEST_ASSERT_EQUAL_STRING("IP: ---", r.core.view(in, r.now).footerLeft.c_str());
}

void test_volume_adaptive_step() {
  Rig r;
  r.svc.volume = 10;
  r.act(Action::RotateRight, 500);  // opens with step 1
  TEST_ASSERT_EQUAL(11, r.svc.volume);
  for (int i = 0; i < 3; ++i) r.act(Action::RotateRight, 50);  // streak 2..4
  TEST_ASSERT_EQUAL_STRING("vol2", r.last().c_str());
  for (int i = 0; i < 4; ++i) r.act(Action::RotateRight, 50);  // streak 5..8
  TEST_ASSERT_EQUAL_STRING("vol5", r.last().c_str());
  r.act(Action::RotateRight, 400);  // slow turn: back to 1
  TEST_ASSERT_EQUAL_STRING("vol1", r.last().c_str());
  r.act(Action::RotateLeft, 50);  // direction change: 1
  TEST_ASSERT_EQUAL_STRING("vol-1", r.last().c_str());
}

void test_volume_timeout_and_off() {
  Rig r;
  r.act(Action::RotateRight);
  r.wait(9000);
  TEST_ASSERT_EQUAL(Screen::Volume, r.core.screen());
  r.act(Action::RotateRight, 10);  // activity restarts the timer
  r.wait(9990);
  TEST_ASSERT_EQUAL(Screen::Volume, r.core.screen());
  r.wait(10);
  TEST_ASSERT_EQUAL(Screen::Player, r.core.screen());
  // "Czas powrotu" off: stays until exit
  Rig q;
  q.act(Action::RotateRight);
  ui::UiInput in = q.svc.input();
  in.returnTimeoutMs = 0;
  q.now += 600000;
  q.core.tick(in, q.now);
  TEST_ASSERT_EQUAL(Screen::Volume, q.core.screen());
}

void test_station_list_pending_confirm() {
  Rig r;
  r.act(Action::Long);
  r.act(Action::RotateRight);
  r.act(Action::RotateRight);
  TEST_ASSERT_EQUAL(2, r.svc.selIndex);
  TEST_ASSERT_EQUAL(0, r.svc.plays);
  ui::ViewModel v = r.core.view(r.svc.input(), r.now);
  TEST_ASSERT_EQUAL_STRING("STACJA", v.header.c_str());
  TEST_ASSERT_EQUAL_STRING("Trójka", v.center.c_str());
  TEST_ASSERT_EQUAL_STRING("3/4", v.footerLeft.c_str());
  TEST_ASSERT_TRUE(v.footerRight.empty());  // GRA only at the one that plays
  TEST_ASSERT_TRUE(v.hasPrev);
  TEST_ASSERT_TRUE(v.hasNext);
  r.act(Action::RotateRight);
  r.act(Action::RotateRight);  // edge
  TEST_ASSERT_EQUAL(3, r.svc.selIndex);
  v = r.core.view(r.svc.input(), r.now);
  TEST_ASSERT_FALSE(v.hasNext);
  const size_t n = r.svc.log.size();
  r.act(Action::DoubleClick);  // no action in STACJA
  r.act(Action::PowerDouble);
  TEST_ASSERT_EQUAL(n, r.svc.log.size());
  TEST_ASSERT_EQUAL(Screen::Stations, r.core.screen());
  r.act(Action::Click);
  TEST_ASSERT_EQUAL(Screen::Player, r.core.screen());
  TEST_ASSERT_EQUAL(3, r.svc.playing);
  TEST_ASSERT_EQUAL(1, r.svc.plays);
  // back on the playing station: GRA
  r.act(Action::Long);
  v = r.core.view(r.svc.input(), r.now);
  TEST_ASSERT_EQUAL_STRING("GRA", v.footerRight.c_str());
  r.act(Action::Long);
  TEST_ASSERT_FALSE(r.svc.selOpen);
  TEST_ASSERT_EQUAL(1, r.svc.plays);
}

void test_gra_not_shown_when_stopped() {
  Rig r;
  r.act(Action::Long);
  ui::UiInput in = r.svc.input();
  in.audioState = audio::State::Idle;
  TEST_ASSERT_TRUE(r.core.view(in, r.now).footerRight.empty());
  in.audioState = audio::State::Error;
  TEST_ASSERT_TRUE(r.core.view(in, r.now).footerRight.empty());
  in.audioState = audio::State::Connecting;
  TEST_ASSERT_EQUAL_STRING("GRA", r.core.view(in, r.now).footerRight.c_str());
}

void test_external_selection_and_session_timeout() {
  Rig r;
  r.svc.selectionMove(1);  // API "next" (the radio player's selection, shared)
  r.wait(10);
  TEST_ASSERT_EQUAL(Screen::Stations, r.core.screen());
  r.svc.selOpen = false;  // the radio player's session timed out / confirmed by the API
  r.wait(10);
  TEST_ASSERT_EQUAL(Screen::Player, r.core.screen());
  // an external selection while GŁOŚNOŚĆ is open does not steal the screen
  r.act(Action::RotateRight);
  r.svc.selectionMove(1);
  r.wait(10);
  TEST_ASSERT_EQUAL(Screen::Volume, r.core.screen());
}

void test_empty_list_and_source_without_list() {
  Rig r;
  r.svc.stations.clear();
  r.svc.playing = -1;
  r.wait(10);
  r.act(Action::Long);
  TEST_ASSERT_EQUAL(Screen::Player, r.core.screen());
  TEST_ASSERT_EQUAL_STRING("Brak stacji", r.core.view(r.svc.input(), r.now).overlay.c_str());
  Rig b;
  b.svc.source = core::Source::Bluetooth;
  b.svc.encoder = config::EncoderMode::Navigation;
  b.wait(10);
  b.act(Action::RotateRight);
  TEST_ASSERT_EQUAL(Screen::Player, b.core.screen());
  TEST_ASSERT_FALSE(b.svc.selOpen);
  TEST_ASSERT_EQUAL_STRING("Brak listy", b.core.view(b.svc.input(), b.now).overlay.c_str());
}

void test_sources_carousel() {
  Rig r;
  r.svc.sources = {core::Source::Radio, core::Source::Bluetooth, core::Source::HomeAssistant};
  r.act(Action::DoubleClick);
  ui::ViewModel v = r.core.view(r.svc.input(), r.now);
  TEST_ASSERT_EQUAL_STRING("ŹRÓDŁA", v.header.c_str());
  TEST_ASSERT_EQUAL_STRING("Radio internetowe", v.center.c_str());
  TEST_ASSERT_EQUAL_STRING("AKTYWNE", v.footerRight.c_str());
  TEST_ASSERT_EQUAL_STRING("1/3", v.footerLeft.c_str());
  r.act(Action::RotateLeft);  // edge, no wrap
  TEST_ASSERT_EQUAL_STRING("1/3", r.core.view(r.svc.input(), r.now).footerLeft.c_str());
  r.act(Action::RotateRight);
  v = r.core.view(r.svc.input(), r.now);
  TEST_ASSERT_EQUAL_STRING("VoxOneBT", v.center.c_str());
  TEST_ASSERT_TRUE(v.footerRight.empty());
  TEST_ASSERT_EQUAL(core::Source::Radio, r.svc.source);  // highlight alone switches nothing
  r.act(Action::RotateRight);
  r.act(Action::RotateRight);
  TEST_ASSERT_EQUAL_STRING("3/3", r.core.view(r.svc.input(), r.now).footerLeft.c_str());
  r.act(Action::Long);  // cancel
  TEST_ASSERT_EQUAL(Screen::Player, r.core.screen());
  TEST_ASSERT_EQUAL(core::Source::Radio, r.svc.source);
  r.act(Action::DoubleClick);
  r.act(Action::Click);  // the active one: no command
  TEST_ASSERT_EQUAL(Screen::Player, r.core.screen());
  TEST_ASSERT_EQUAL(0, std::count(r.svc.log.begin(), r.svc.log.end(), std::string("source-RADIO")));
  r.act(Action::DoubleClick);
  r.act(Action::RotateRight);
  r.act(Action::Click);
  TEST_ASSERT_EQUAL(core::Source::Bluetooth, r.svc.source);
  r.act(Action::DoubleClick);
  r.wait(10001);
  TEST_ASSERT_EQUAL(Screen::Player, r.core.screen());
  r.act(Action::DoubleClick);
  r.act(Action::PowerClick);
  TEST_ASSERT_EQUAL(Screen::Player, r.core.screen());
}

// Every action on every implemented screen: a sub-screen (MENU included) is entered only from
// PLAYER and only PLAYER is reachable from a sub-screen (no direct jump between sub-screens);
// POWER-DŁUGO is the one exception everywhere: SOFT_STANDBY (via GOODBYE).
void test_no_forbidden_jumps() {
  const Screen subs[] = {Screen::Volume, Screen::Stations, Screen::Sources, Screen::Menu};
  for (Screen from : subs) {
    for (int a = 0; a < 8; ++a) {
      Rig r;
      if (from == Screen::Volume) r.act(Action::RotateRight);
      if (from == Screen::Stations) r.act(Action::Long);
      if (from == Screen::Sources) r.act(Action::DoubleClick);
      if (from == Screen::Menu) r.act(Action::PowerDouble);
      TEST_ASSERT_EQUAL(from, r.core.screen());
      const Action act = static_cast<Action>(a);
      r.act(act);
      const Screen to = r.core.screen();
      if (act == Action::PowerLong) {
        TEST_ASSERT_TRUE_MESSAGE(to == Screen::Goodbye, ui::actionId(act));
      } else {
        TEST_ASSERT_TRUE_MESSAGE(to == from || to == Screen::Player, ui::actionId(act));
      }
    }
  }
}

// --- VU --------------------------------------------------------------------------------------

void test_vu_filter() {
  ui::VuFilter f;
  f.update(0, 0, true, 0);
  f.update(255, 128, true, 15);  // attack: full scale in 15 ms
  ui::VuLevels l = f.levels();
  TEST_ASSERT_EQUAL_UINT8(255, l.left);
  TEST_ASSERT_EQUAL_UINT8(128, l.right);
  TEST_ASSERT_EQUAL_UINT8(255, l.peakLeft);
  f.update(0, 0, true, 15 + 175);  // release: half scale in 175 ms
  l = f.levels();
  TEST_ASSERT_UINT8_WITHIN(2, 127, l.left);
  TEST_ASSERT_EQUAL_UINT8(0, l.right);
  TEST_ASSERT_EQUAL_UINT8(255, l.peakLeft);  // hold
  f.update(0, 0, true, 15 + 800 + 600);  // hold 800 then half of the 1200 ms fall
  l = f.levels();
  TEST_ASSERT_EQUAL_UINT8(0, l.left);
  TEST_ASSERT_UINT8_WITHIN(3, 127, l.peakLeft);
  f.update(0, 0, true, 5000);
  l = f.levels();
  TEST_ASSERT_EQUAL_UINT8(0, l.peakLeft);
  // not playing: neutral, whatever the input
  f.update(255, 255, false, 5100);
  f.update(255, 255, false, 6000);
  l = f.levels();
  TEST_ASSERT_EQUAL_UINT8(0, l.left);
  TEST_ASSERT_EQUAL_UINT8(0, l.peakRight);
  // a steady input gives a steady bar (no flicker)
  for (uint32_t t = 7000; t < 8000; t += 33) f.update(200, 100, true, t);
  l = f.levels();
  for (uint32_t t = 8000; t < 9000; t += 33) {
    f.update(200, 100, true, t);
    TEST_ASSERT_EQUAL_UINT8(l.left, f.levels().left);
    TEST_ASSERT_EQUAL_UINT8(l.right, f.levels().right);
  }
  // a clock going back or a long gap never overflows
  f.update(255, 255, true, 100);
  f.update(255, 255, true, 0xFFFFFFF0u);
  TEST_ASSERT_LESS_OR_EQUAL_UINT8(255, f.levels().left);
}

void test_vu_deterministic_and_in_view() {
  auto run = [] {
    Rig r;
    std::string out;
    for (int i = 0; i < 60; ++i) {
      ui::UiInput in = r.svc.input();
      in.vuLeft = static_cast<uint8_t>((i * 37) % 256);
      in.vuRight = static_cast<uint8_t>((i * 91) % 256);
      r.now += 33;
      r.core.tick(in, r.now);
      const ui::VuLevels l = r.core.view(in, r.now).vu;
      out += std::to_string(l.left) + "," + std::to_string(l.peakRight) + ";";
    }
    return out;
  };
  TEST_ASSERT_EQUAL_STRING(run().c_str(), run().c_str());
}

// --- texts, scrolling, stream title ------------------------------------------------------------

void test_state_and_format_texts() {
  ui::UiInput in;
  TEST_ASSERT_EQUAL_STRING("Zatrzymano", ui::stateText(in).c_str());
  in.audioState = audio::State::Connecting;
  TEST_ASSERT_EQUAL_STRING("Łączenie…", ui::stateText(in).c_str());
  in.audioState = audio::State::Retrying;
  in.retries = 2;
  in.maxRetries = 5;
  TEST_ASSERT_EQUAL_STRING("Ponawianie… (2/5)", ui::stateText(in).c_str());
  in.audioState = audio::State::Error;
  in.audioError = audio::Error::RetriesExhausted;
  in.audioCause = audio::Error::HttpStatus;
  in.httpStatus = 503;
  TEST_ASSERT_EQUAL_STRING("Błąd: serwer odmówił (HTTP 503)", ui::stateText(in).c_str());
  in.audioCause = audio::Error::None;
  TEST_ASSERT_EQUAL_STRING("Błąd: nie udało się połączyć", ui::stateText(in).c_str());
  in.audioState = audio::State::WaitingNetwork;
  TEST_ASSERT_EQUAL_STRING("Brak sieci", ui::stateText(in).c_str());
  in.codec = "AAC";
  TEST_ASSERT_EQUAL_STRING("AAC", ui::formatText(in).c_str());
  in.bitrate = 127600;
  TEST_ASSERT_EQUAL_STRING("AAC · 128 kbit/s", ui::formatText(in).c_str());
  // format only while playing (no stale codec while connecting)
  Rig r;
  ui::UiInput p = r.svc.input();
  TEST_ASSERT_EQUAL_STRING("MP3 · 128 kbit/s", r.core.view(p, r.now).format.c_str());
  p.audioState = audio::State::Connecting;
  TEST_ASSERT_TRUE(r.core.view(p, r.now).format.empty());
  TEST_ASSERT_EQUAL(ui::ViewModel::Tone::Busy, r.core.view(p, r.now).tone);
}

// M4f: VoxOneBT on PLAYER. State and tone from the link, format = the A2DP rate ("44,1 kHz"),
// the station line = the album or a placeholder; never the radio's station, codec or title.
void test_bt_player_texts() {
  ui::UiInput in;
  in.source = core::Source::Bluetooth;
  in.sources = {core::Source::Radio, core::Source::Bluetooth};
  in.station = "Radio A";  // the stopped radio's station: not shown for BT
  in.codec = "";
  const char* texts[] = {"Moduł BT niedostępny", "Czekam na telefon", "Połączono", "Gra", "Pauza", "Przełączanie…"};
  for (int i = 0; i < 6; ++i) {
    in.btState = static_cast<ui::BtUiState>(i);
    TEST_ASSERT_EQUAL_STRING(texts[i], ui::stateText(in).c_str());
  }
  in.sampleRate = 44100;
  TEST_ASSERT_EQUAL_STRING("44,1 kHz", ui::formatText(in).c_str());
  in.sampleRate = 48000;
  TEST_ASSERT_EQUAL_STRING("48 kHz", ui::formatText(in).c_str());
  in.sampleRate = 0;
  TEST_ASSERT_TRUE(ui::formatText(in).empty());
  Rig r;
  in.btState = ui::BtUiState::Waiting;
  ui::ViewModel v = r.core.view(in, r.now);
  TEST_ASSERT_TRUE(v.station.empty());
  TEST_ASSERT_EQUAL_STRING("Brak telefonu", v.placeholder.c_str());
  TEST_ASSERT_EQUAL_STRING("VoxOneBT", v.sourceName.c_str());
  TEST_ASSERT_EQUAL(ui::ViewModel::Tone::Idle, v.tone);
  TEST_ASSERT_NOT_NULL(std::strstr(v.toText().c_str(), "placeholder=Brak telefonu"));
  in.btState = ui::BtUiState::Playing;
  in.sampleRate = 44100;
  v = r.core.view(in, r.now);
  TEST_ASSERT_EQUAL_STRING("Brak metadanych", v.placeholder.c_str());
  TEST_ASSERT_EQUAL_STRING("44,1 kHz", v.format.c_str());
  TEST_ASSERT_EQUAL(ui::ViewModel::Tone::Ok, v.tone);
  in.album = "Album";
  v = r.core.view(in, r.now);
  TEST_ASSERT_EQUAL_STRING("Album", v.station.c_str());
  TEST_ASSERT_NULL(std::strstr(v.toText().c_str(), "placeholder="));
  in.btState = ui::BtUiState::Paused;
  TEST_ASSERT_TRUE(r.core.view(in, r.now).format.empty());
  in.btState = ui::BtUiState::Unavailable;
  TEST_ASSERT_EQUAL(ui::ViewModel::Tone::Error, r.core.view(in, r.now).tone);
  // the radio keeps its placeholder (no toText line: radio goldens unchanged)
  ui::UiInput radio;
  v = r.core.view(radio, r.now);
  TEST_ASSERT_EQUAL_STRING("Brak stacji", v.placeholder.c_str());
  TEST_ASSERT_NULL(std::strstr(v.toText().c_str(), "placeholder="));
}

// UX contract for a source without a list: KLIK = PLAY/PAUSE, rotation / DŁUGO (Głośność) = "Brak
// listy", Nawigacja: DŁUGO = GŁOŚNOŚĆ, DWUKLIK = ŹRÓDŁA.
void test_bt_gestures() {
  Rig r;
  r.svc.source = core::Source::Bluetooth;
  r.svc.sources = {core::Source::Radio, core::Source::Bluetooth};
  r.act(Action::Click);
  TEST_ASSERT_EQUAL_STRING("playpause", r.last().c_str());
  r.act(Action::Long);
  TEST_ASSERT_EQUAL(Screen::Player, r.core.screen());
  TEST_ASSERT_EQUAL_STRING("Brak listy", r.core.view(r.svc.input(), r.now).overlay.c_str());
  r.wait(2000);
  r.svc.encoder = config::EncoderMode::Navigation;
  r.act(Action::RotateRight);
  TEST_ASSERT_EQUAL(Screen::Player, r.core.screen());
  TEST_ASSERT_EQUAL_STRING("Brak listy", r.core.view(r.svc.input(), r.now).overlay.c_str());
  r.wait(2000);
  r.act(Action::Long);
  TEST_ASSERT_EQUAL(Screen::Volume, r.core.screen());
  r.act(Action::Long);
  r.act(Action::DoubleClick);
  TEST_ASSERT_EQUAL(Screen::Sources, r.core.screen());
  TEST_ASSERT_EQUAL_STRING("AKTYWNE", r.core.view(r.svc.input(), r.now).footerRight.c_str());
  r.act(Action::RotateLeft);
  r.act(Action::Click);
  TEST_ASSERT_EQUAL_STRING("source-RADIO", r.last().c_str());
}

void test_stream_title_split() {
  radio::StreamTitle t = radio::splitStreamTitle("Artysta - Tytuł - wersja");
  TEST_ASSERT_EQUAL_STRING("Artysta", t.artist.c_str());
  TEST_ASSERT_EQUAL_STRING("Tytuł - wersja", t.title.c_str());
  t = radio::splitStreamTitle("  Sam tytuł ");
  TEST_ASSERT_TRUE(t.artist.empty());
  TEST_ASSERT_EQUAL_STRING("Sam tytuł", t.title.c_str());
  t = radio::splitStreamTitle("Artysta - ");
  TEST_ASSERT_TRUE(t.artist.empty());
  TEST_ASSERT_EQUAL_STRING("Artysta", t.title.c_str());
  t = radio::splitStreamTitle("");
  TEST_ASSERT_TRUE(t.title.empty());
  t = radio::splitStreamTitle("A-B");
  TEST_ASSERT_EQUAL_STRING("A-B", t.title.c_str());
}

void test_scroll_restart_and_marquee() {
  Rig r;
  ui::UiInput in = r.svc.input();
  in.title = "Pierwszy";
  r.core.tick(in, 5000);
  TEST_ASSERT_EQUAL_UINT32(5000, r.core.view(in, 5000).titleSinceMs);
  r.core.tick(in, 9000);
  TEST_ASSERT_EQUAL_UINT32(5000, r.core.view(in, 9000).titleSinceMs);
  in.title = "Drugi";
  r.core.tick(in, 9500);
  TEST_ASSERT_EQUAL_UINT32(9500, r.core.view(in, 9500).titleSinceMs);
  // marquee: fits -> 0; long -> pause, move, end pause, restart
  TEST_ASSERT_EQUAL(0, ui::marqueeOffset(100, 200, 99999, 40, 1500));
  TEST_ASSERT_EQUAL(0, ui::marqueeOffset(300, 200, 1000, 40, 1500));
  TEST_ASSERT_EQUAL(20, ui::marqueeOffset(300, 200, 2000, 40, 1500));
  TEST_ASSERT_EQUAL(100, ui::marqueeOffset(300, 200, 1500 + 2500 + 500, 40, 1500));
  TEST_ASSERT_EQUAL(0, ui::marqueeOffset(300, 200, 1500 + 2500 + 1500, 40, 1500));
  // STACJA: a new highlight restarts the centre scroll
  r.act(Action::Long);
  const uint32_t s1 = r.core.view(r.svc.input(), r.now).centerSinceMs;
  r.act(Action::RotateRight, 300);
  TEST_ASSERT_TRUE(r.core.view(r.svc.input(), r.now).centerSinceMs > s1);
}

void test_text_fit_and_utf8() {
  const auto& f = ui::assets::kR24;
  TEST_ASSERT_TRUE(ui::textWidth(f, "ŻÓŁĆ") > 0);
  const std::string longText = "Bardzo długi tytuł utworu, który się nie mieści na ekranie";
  const std::string fit = ui::fitText(f, longText, 200);
  TEST_ASSERT_TRUE(ui::textWidth(f, fit) <= 200);
  TEST_ASSERT_TRUE(fit.size() >= 3 && fit.compare(fit.size() - 3, 3, "…") == 0);
  TEST_ASSERT_EQUAL_STRING("abc", ui::fitText(f, "abc", 200).c_str());
  size_t i = 0;
  const std::string bad = "\xC5";  // truncated sequence
  TEST_ASSERT_EQUAL_UINT32(0xFFFD, ui::nextCodePoint(bad, i));
  TEST_ASSERT_EQUAL(1, i);
  // every Polish letter has a glyph in each text font
  const char* pl = "ĄĆĘŁŃÓŚŹŻąćęłńóśźż";
  const ui::assets::Font* fonts[] = {&ui::assets::kR10, &ui::assets::kR13, &ui::assets::kB16, &ui::assets::kR18,
                                     &ui::assets::kR24, &ui::assets::kB24, &ui::assets::kB26, &ui::assets::kR28,
                                     &ui::assets::kB30, &ui::assets::kB40};
  for (const auto* font : fonts) {
    const std::string s = pl;
    size_t k = 0;
    while (k < s.size()) TEST_ASSERT_NOT_NULL(ui::assets::findGlyph(*font, ui::nextCodePoint(s, k)));
  }
}

void test_setup_code_redacted() {
  Rig r;
  ui::UiInput in = r.svc.input();
  in.setupCode = "K7Q2-9XPA";
  const ui::ViewModel v = r.core.view(in, r.now);
  TEST_ASSERT_EQUAL_STRING("K7Q2-9XPA", v.setupCode.c_str());  // for the renderer only
  const std::string t = v.toText();
  TEST_ASSERT_NULL(std::strstr(t.c_str(), "K7Q2"));
  TEST_ASSERT_NOT_NULL(std::strstr(t.c_str(), "setup=<redacted>"));
}

// NET_SETUP (M4e): the widest possible AP name ("VoxOne-" + 4 of the suffix alphabet) and AP
// password (12 of its letters, grouped by 4) fit the panel width in the fonts of both layouts,
// so the renderer never cuts a secret the user has to type.
std::string widest(const ui::assets::Font& f, const char* alphabet, size_t n, const char* sep = nullptr) {
  char best = alphabet[0];
  for (const char* c = alphabet; *c != '\0'; ++c) {
    if (ui::textWidth(f, std::string(1, *c)) > ui::textWidth(f, std::string(1, best))) best = *c;
  }
  std::string out;
  for (size_t i = 0; i < n; ++i) {
    if (sep != nullptr && i > 0 && i % 4 == 0) out += sep;
    out.push_back(best);
  }
  return out;
}

void test_net_setup_fits() {
  namespace a = ui::assets;
  static const char kSuffix[] = "ABCDEFGHJKLMNPQRSTUVWXYZ23456789";
  static const char kLetters[] = "abcdefghjkmnpqrstuvwxyz";
  const std::string ssidColor = "VoxOne-" + widest(a::kB30, kSuffix, 4);
  TEST_ASSERT_TRUE(ui::textWidth(a::kB30, ssidColor) <= 480 - 32);
  // the renderer drops to B30 / R13 for wide passwords: the worst case fits the smaller font
  TEST_ASSERT_TRUE(ui::textWidth(a::kB30, widest(a::kB30, kLetters, 12, " ")) <= 480 - 32);
  TEST_ASSERT_TRUE(ui::textWidth(a::kB40, "abcd efgh jkmn") <= 480 - 32);  // a typical one keeps B40
  TEST_ASSERT_TRUE(ui::textWidth(a::kB26, "http://192.168.4.1") <= 480 - 32);
  const std::string ssidGray = "WI-FI: VoxOne-" + widest(a::kR13, kSuffix, 4);
  const std::string pwGray = "HASŁO: " + widest(a::kR13, kLetters, 12, " ");
  TEST_ASSERT_TRUE(ui::textWidth(a::kR13, ssidGray) <= 256 - 4);
  TEST_ASSERT_TRUE(ui::textWidth(a::kR13, pwGray) <= 256 - 4);
  TEST_ASSERT_TRUE(ui::textWidth(a::kB16, "HASŁO: abcd efgh jkmn") <= 256 - 4);
  TEST_ASSERT_TRUE(ui::textWidth(a::kR13, "http://192.168.4.1") <= 256 - 4);
}


// --- renderers -------------------------------------------------------------------------------

struct ColorRig {
  std::vector<uint16_t> buf = std::vector<uint16_t>(480 * 320);
  ui::Rgb565Canvas canvas{480, 320, buf.data()};
  ui::ColorRenderer renderer{canvas};
};
struct GrayRig {
  std::vector<uint8_t> buf = std::vector<uint8_t>(256 * 64 / 2);
  ui::Gray4Canvas canvas{256, 64, buf.data()};
  ui::GrayRenderer renderer{canvas};
};

void dumpFrame(const char* name, const void* data, size_t size, int w, int h, int bpp) {
  const char* dir = std::getenv("VOXONE_UI_DUMP");
  if (dir == nullptr || *dir == '\0') return;
  char path[512];
  std::snprintf(path, sizeof(path), "%s/%s_%dx%d_%d.raw", dir, name, w, h, bpp);
  FILE* f = std::fopen(path, "wb");
  if (f == nullptr) return;
  std::fwrite(data, 1, size, f);
  std::fclose(f);
}

int dirtyArea(const ui::Canvas& c) {
  int a = 0;
  for (const ui::Rect& r : c.dirty()) a += r.w * r.h;
  return a;
}

// Both renderers draw the screen (sanitizers) and a second render with the same model is a no-op.
void test_net_setup_renders() {
  ui::ViewModel vm;
  vm.screen = ui::Screen::NetSetup;
  vm.header = "KONFIGURACJA WI-FI";
  vm.apSsid = "VoxOne-WWWW";
  vm.apPassword = "mmmm mmmm mmmm";
  vm.portalUrl = "http://192.168.4.1";
  vm.state = "Nie połączono: błędne hasło — spróbuj ponownie";
  vm.tone = ui::ViewModel::Tone::Error;
  auto color = std::make_unique<ColorRig>();
  auto gray = std::make_unique<GrayRig>();
  color->renderer.render(vm);
  gray->renderer.render(vm);
  TEST_ASSERT_TRUE(dirtyArea(color->canvas) > 0);
  TEST_ASSERT_TRUE(dirtyArea(gray->canvas) > 0);
  color->canvas.clearDirty();
  gray->canvas.clearDirty();
  color->renderer.render(vm);
  gray->renderer.render(vm);
  TEST_ASSERT_EQUAL(0, dirtyArea(color->canvas));
  TEST_ASSERT_EQUAL(0, dirtyArea(gray->canvas));
}

// Deterministic scenes (golden frames). Stations and titles are invented examples.
std::vector<std::pair<std::string, ui::ViewModel>> scenes() {
  std::vector<std::pair<std::string, ui::ViewModel>> out;
  Rig r;
  ui::UiInput in = r.svc.input();
  in.title = "Bardzo długi tytuł utworu, który przewija się w strefie środkowej";
  in.artist = "Zespół Przykładowy";
  in.vuLeft = 180;
  in.vuRight = 140;
  for (int i = 0; i < 10; ++i) {
    r.now += 33;
    r.core.tick(in, r.now);
  }
  out.emplace_back("player", r.core.view(in, r.now));
  out.emplace_back("player_scroll", r.core.view(in, r.now + 4000));
  ui::UiInput c = in;
  c.audioState = audio::State::Connecting;
  c.title.clear();
  c.artist.clear();
  c.vuLeft = c.vuRight = 0;
  out.emplace_back("player_connecting", r.core.view(c, r.now));
  ui::UiInput e = c;
  e.audioState = audio::State::Error;
  e.audioError = audio::Error::HttpStatus;
  e.httpStatus = 404;
  out.emplace_back("player_error", r.core.view(e, r.now));
  ui::UiInput m = in;
  m.muted = true;
  out.emplace_back("player_mute", r.core.view(m, r.now));
  ui::UiInput s = in;
  s.setupCode = "K7Q2-9XPA";  // example, not a real code
  out.emplace_back("player_setup", r.core.view(s, r.now));
  r.act(Action::RotateRight);
  out.emplace_back("volume", r.core.view(r.svc.input(), r.now));
  r.act(Action::Click);
  out.emplace_back("volume_mute", r.core.view(r.svc.input(), r.now));
  r.act(Action::Click);
  r.act(Action::Long);
  r.act(Action::Long);
  out.emplace_back("stations_playing", r.core.view(r.svc.input(), r.now));
  r.act(Action::RotateRight);
  r.act(Action::RotateRight);
  r.act(Action::RotateRight);
  out.emplace_back("stations_long", r.core.view(r.svc.input(), r.now));
  r.act(Action::Long);
  r.act(Action::DoubleClick);
  out.emplace_back("sources", r.core.view(r.svc.input(), r.now));
  r.act(Action::RotateRight);
  out.emplace_back("sources_bt", r.core.view(r.svc.input(), r.now));
  ui::UiInput dm = r.svc.input();
  dm.demo = true;
  out.emplace_back("sources_demo", r.core.view(dm, r.now));
  r.act(Action::Long);
  r.svc.line = true;
  r.wait(10);
  r.act(Action::Long);
  out.emplace_back("player_line_overlay", r.core.view(r.svc.input(), r.now));
  ui::UiCore boot(r.svc);
  boot.begin(0);
  ui::UiInput fw = r.svc.input();
  fw.firmware = "2.0.6 (0123456789ab)";
  out.emplace_back("boot", boot.view(fw, 0));
  ui::UiInput d = r.svc.input();
  d.demo = true;
  out.emplace_back("boot_demo", boot.view(d, 0));
  boot.showSystem(Screen::Goodbye, "", 0);
  out.emplace_back("goodbye", boot.view(r.svc.input(), 0));
  // M4f: VoxOneBT on PLAYER (invented track; no phone name anywhere)
  Rig b;
  b.svc.source = core::Source::Bluetooth;
  b.svc.sources = {core::Source::Radio, core::Source::Bluetooth};
  ui::UiInput bt = b.svc.input();
  bt.btState = ui::BtUiState::Playing;
  bt.artist = "Zespół Przykładowy";
  bt.title = "Utwór z telefonu";
  bt.album = "Album przykładowy";
  bt.sampleRate = 44100;
  bt.codec.clear();
  bt.bitrate = 0;
  bt.vuLeft = 160;
  bt.vuRight = 150;
  for (int i = 0; i < 10; ++i) {
    b.now += 33;
    b.core.tick(bt, b.now);
  }
  out.emplace_back("player_bt_playing", b.core.view(bt, b.now));
  ui::UiInput bw = bt;
  bw.btState = ui::BtUiState::Waiting;
  bw.artist.clear();
  bw.title.clear();
  bw.album.clear();
  bw.sampleRate = 0;
  bw.vuLeft = bw.vuRight = 0;
  for (int i = 0; i < 100; ++i) {  // the VU falls back to rest
    b.now += 33;
    b.core.tick(bw, b.now);
  }
  out.emplace_back("player_bt_waiting", b.core.view(bw, b.now));
  ui::UiInput bu = bw;
  bu.btState = ui::BtUiState::Unavailable;
  out.emplace_back("player_bt_unavailable", b.core.view(bu, b.now));
  return out;
}

// Golden frame hashes (FNV-1a 64 of the full frame). A deliberate change of the layout, fonts or
// assets updates these values together with the frames reviewed in the PNGs (scripts/ui_frames.py).
struct Golden {
  const char* scene;
  uint64_t color;
  uint64_t gray;
};
const Golden kGolden[] = {
#include "golden.inc"
};

void test_renderers_golden_frames() {
  const bool print = std::getenv("VOXONE_UI_PRINT") != nullptr;
  int mismatches = 0;
  for (const auto& [name, vm] : scenes()) {
    auto color = std::make_unique<ColorRig>();
    auto gray = std::make_unique<GrayRig>();
    color->renderer.render(vm);
    gray->renderer.render(vm);
    dumpFrame(name.c_str(), color->buf.data(), color->buf.size() * 2, 480, 320, 16);
    dumpFrame(name.c_str(), gray->buf.data(), gray->buf.size(), 256, 64, 4);
    const uint64_t hc = color->canvas.hash();
    const uint64_t hg = gray->canvas.hash();
    if (print) std::printf("    {\"%s\", 0x%016llxull, 0x%016llxull},\n", name.c_str(), (unsigned long long)hc, (unsigned long long)hg);
    bool found = false;
    for (const Golden& g : kGolden) {
      if (name != g.scene) continue;
      found = true;
      if (g.color != hc || g.gray != hg) {
        std::printf("golden mismatch: %s\n", name.c_str());
        ++mismatches;
      }
    }
    if (!found) {
      std::printf("golden missing: %s\n", name.c_str());
      ++mismatches;
    }
    // the same model drawn again into a fresh canvas gives the same frame
    auto again = std::make_unique<ColorRig>();
    again->renderer.render(vm);
    TEST_ASSERT_EQUAL_UINT64(hc, again->canvas.hash());
  }
  TEST_ASSERT_EQUAL(0, mismatches);
}

void test_renderers_redraw_only_changes() {
  Rig r;
  ui::UiInput in = r.svc.input();
  in.title = "Krótki tytuł";
  in.vuLeft = 100;
  in.vuRight = 100;
  r.core.tick(in, r.now);
  ColorRig c;
  GrayRig g;
  c.renderer.render(r.core.view(in, r.now));
  g.renderer.render(r.core.view(in, r.now));
  TEST_ASSERT_EQUAL(480 * 320, dirtyArea(c.canvas));
  TEST_ASSERT_EQUAL_UINT32(1, c.renderer.stats().fullRedraws);
  c.canvas.clearDirty();
  g.canvas.clearDirty();
  // the same model: nothing drawn
  c.renderer.render(r.core.view(in, r.now));
  g.renderer.render(r.core.view(in, r.now));
  TEST_ASSERT_EQUAL(0, c.canvas.dirty().size());
  TEST_ASSERT_EQUAL(0, g.canvas.dirty().size());
  // a VU step: only the VU area (less than a quarter of the panel)
  in.vuLeft = 250;
  r.now += 33;
  r.core.tick(in, r.now);
  c.renderer.render(r.core.view(in, r.now));
  g.renderer.render(r.core.view(in, r.now));
  TEST_ASSERT_TRUE(c.canvas.dirty().size() > 0);
  TEST_ASSERT_TRUE(dirtyArea(c.canvas) < 480 * 320 / 4);
  TEST_ASSERT_TRUE(dirtyArea(g.canvas) < 256 * 64 / 4);
  // the result equals a full redraw of the same model
  ColorRig fresh;
  fresh.renderer.render(r.core.view(in, r.now));
  TEST_ASSERT_EQUAL_UINT64(fresh.canvas.hash(), c.canvas.hash());
  GrayRig gfresh;
  gfresh.renderer.render(r.core.view(in, r.now));
  TEST_ASSERT_EQUAL_UINT64(gfresh.canvas.hash(), g.canvas.hash());
  // invalidate: everything again (no ghosts of the old frame)
  c.canvas.clearDirty();
  std::fill(c.buf.begin(), c.buf.end(), 0xFFFF);
  c.renderer.invalidate();
  c.renderer.render(r.core.view(in, r.now));
  TEST_ASSERT_EQUAL_UINT64(fresh.canvas.hash(), c.canvas.hash());
  std::fill(g.buf.begin(), g.buf.end(), 0xFF);
  g.renderer.invalidate();
  g.renderer.render(r.core.view(in, r.now));
  TEST_ASSERT_EQUAL_UINT64(gfresh.canvas.hash(), g.canvas.hash());
}

// Screen changes and overlays, incremental, always end in the same frame as a fresh full draw.
void test_renderers_incremental_equals_full() {
  ColorRig c;
  GrayRig g;
  for (const auto& [name, vm] : scenes()) {
    c.renderer.render(vm);
    g.renderer.render(vm);
    ColorRig fc;
    GrayRig fg;
    fc.renderer.render(vm);
    fg.renderer.render(vm);
    TEST_ASSERT_EQUAL_UINT64_MESSAGE(fc.canvas.hash(), c.canvas.hash(), name.c_str());
    TEST_ASSERT_EQUAL_UINT64_MESSAGE(fg.canvas.hash(), g.canvas.hash(), name.c_str());
  }
  // a scrolling title over 10 s: same as fresh at every step
  auto all = scenes();
  ui::ViewModel vm = all[0].second;
  for (uint32_t t = 0; t < 10000; t += 250) {
    vm.nowMs = all[0].second.nowMs + t;
    c.renderer.render(vm);
    ColorRig fc;
    fc.renderer.render(vm);
    TEST_ASSERT_EQUAL_UINT64(fc.canvas.hash(), c.canvas.hash());
    g.renderer.render(vm);
    GrayRig fg;
    fg.renderer.render(vm);
    TEST_ASSERT_EQUAL_UINT64(fg.canvas.hash(), g.canvas.hash());
  }
}

// M5b (VOX-GEN2-21): the VU bars redraw only changed columns and the title scroll copies a strip;
// every step must equal a fresh full redraw, and the traffic per step stays small.
void test_color_vu_and_title_incremental() {
  ui::ViewModel vm = scenes()[0].second;  // PLAYER with a long scrolling title
  ColorRig c;
  c.renderer.render(vm);
  c.canvas.clearDirty();
  uint32_t seed = 12345;
  auto rnd = [&seed]() {
    seed = seed * 1103515245u + 12345u;
    return static_cast<uint8_t>(seed >> 16);
  };
  const char* titles[] = {"Bardzo długi tytuł utworu, który przewija się w strefie środkowej", "Krótki", "",
                          "Inny długi tytuł z polskimi znakami: zażółć gęślą jaźń, a potem jeszcze trochę tekstu"};
  int maxStep = 0;
  for (int i = 0; i < 400; ++i) {
    vm.nowMs += 33;
    const uint8_t k = rnd();
    vm.vu.left = k < 20 ? 0 : k > 235 ? 255 : rnd();
    vm.vu.right = rnd();
    vm.vu.peakLeft = (k & 3) == 0 ? 0 : std::max(vm.vu.left, rnd());
    vm.vu.peakRight = std::max(vm.vu.right, rnd());
    if (i % 100 == 0) {
      vm.title = titles[(i / 100) % 4];
      vm.titleSinceMs = vm.nowMs;
    }
    c.renderer.render(vm);
    if (i % 100 != 0) maxStep = std::max(maxStep, dirtyArea(c.canvas));
    c.canvas.clearDirty();
    ColorRig fresh;
    fresh.renderer.render(vm);
    TEST_ASSERT_EQUAL_UINT64_MESSAGE(fresh.canvas.hash(), c.canvas.hash(), std::to_string(i).c_str());
  }
  // without a title change: VU spans (2 x 420 x 24 at most) and the title ink rows (< 448 x 42)
  TEST_ASSERT_TRUE(maxStep < 2 * 420 * 24 + 448 * 42);
  // a scroll step alone: only the ink rows of the title region
  vm.title = titles[0];
  vm.titleSinceMs = vm.nowMs;
  c.renderer.render(vm);
  c.canvas.clearDirty();
  vm.nowMs += 2000;  // past the initial pause: the title moves, the VU stays
  c.renderer.render(vm);
  TEST_ASSERT_EQUAL(1, c.canvas.dirty().size());
  TEST_ASSERT_TRUE(c.canvas.dirty()[0].h < 42);
  TEST_ASSERT_EQUAL(448, c.canvas.dirty()[0].w);
  // M5c: at 30 frames/s the title moves at most 20 times per second (a 50 ms step), and a frame
  // without movement sends nothing for it.
  vm.vu = {};
  c.renderer.render(vm);
  c.canvas.clearDirty();
  int moves = 0;
  for (int i = 0; i < 30; ++i) {
    vm.nowMs += 33;
    c.renderer.render(vm);
    if (!c.canvas.dirty().empty()) ++moves;
    c.canvas.clearDirty();
  }
  TEST_ASSERT_TRUE(moves >= 18 && moves <= 21);
}

// VOX-GEN2-23: a marquee step of the list centre redraws only the centre band (ink rows of the
// strip), not the whole centre zone; a frame without a pixel of movement sends nothing.
void test_center_marquee_steps_touch_only_the_band() {
  ui::ViewModel vm{};
  bool found = false;
  for (const auto& [name, v] : scenes())
    if (name == "stations_long") {
      vm = v;
      found = true;
    }
  TEST_ASSERT_TRUE(found);
  vm.center = "Bardzo długa nazwa stacji radiowej, która na pewno się nie mieści";
  vm.centerSinceMs = vm.nowMs;
  ColorRig c;
  c.renderer.render(vm);
  c.canvas.clearDirty();
  const ui::Rect band{44, 132, 392, 60};
  int moved = 0;
  long total = 0;
  for (int i = 0; i < 200; ++i) {
    vm.nowMs += 33;
    c.renderer.render(vm);
    long area = 0;
    for (const auto& r : c.canvas.dirty()) {
      TEST_ASSERT_TRUE(r.x >= band.x && r.y >= band.y);
      TEST_ASSERT_TRUE(r.x + r.w <= band.x + band.w && r.y + r.h <= band.y + band.h);
      area += long(r.w) * r.h;
    }
    if (area) ++moved;
    total += area;
    c.canvas.clearDirty();
    if (i % 20 == 0) {
      ColorRig fresh;
      fresh.renderer.render(vm);
      TEST_ASSERT_EQUAL_UINT64_MESSAGE(fresh.canvas.hash(), c.canvas.hash(), std::to_string(i).c_str());
    }
  }
  TEST_ASSERT_TRUE(moved > 50);                  // it really scrolls (after the start pause)
  TEST_ASSERT_TRUE(total <= long(moved) * 392 * 60);  // never more than the band per step
  // the same instant again: nothing to send
  c.renderer.render(vm);
  TEST_ASSERT_EQUAL(0, c.canvas.dirty().size());
}

// The centre band must hold every kB40 glyph drawn at the centre baseline (the strip and the
// direct band redraw clear only this band).
void test_center_band_holds_every_b40_glyph() {
  namespace a = voxone::ui::assets;
  const int top = 132 - 176, bottom = 132 + 60 - 176;  // relative to the baseline
  for (size_t i = 0; i < a::kB40.count; ++i) {
    const a::Glyph& g = a::kB40.glyphs[i];
    if (!g.h) continue;
    TEST_ASSERT_TRUE_MESSAGE(g.yoff >= top, std::to_string(g.code).c_str());
    TEST_ASSERT_TRUE_MESSAGE(g.yoff + g.h <= bottom, std::to_string(g.code).c_str());
  }
}

// M5c: a full redraw does not depend on what the frame held before (no blanket 300 KiB fill):
// every scene drawn over garbage equals the same scene drawn into a fresh frame.
void test_full_redraw_covers_the_panel() {
  for (const auto& [name, vm] : scenes()) {
    ColorRig fresh;
    fresh.renderer.render(vm);
    ColorRig dirty;
    std::fill(dirty.buf.begin(), dirty.buf.end(), uint16_t{0xF81F});
    dirty.renderer.render(vm);
    TEST_ASSERT_EQUAL_UINT64_MESSAGE(fresh.canvas.hash(), dirty.canvas.hash(), name.c_str());
  }
}

void test_renderer_makes_no_port_calls() {
  Rig r;
  const size_t n = r.svc.log.size();
  ColorRig c;
  GrayRig g;
  for (const auto& [name, vm] : scenes()) {
    c.renderer.render(vm);
    g.renderer.render(vm);
  }
  TEST_ASSERT_EQUAL(n, r.svc.log.size());
}

void test_canvas_clipping() {
  std::vector<uint16_t> buf(32 * 16, 0);
  ui::Rgb565Canvas c(32, 16, buf.data());
  c.fill(ui::Rect{-10, -10, 100, 100}, ui::Rgb{255, 255, 255});
  for (uint16_t p : buf) TEST_ASSERT_EQUAL_HEX16(0xFFFF, p);
  c.setClip(ui::Rect{4, 4, 8, 8});
  c.text(ui::assets::kB40, -20, 40, "ŻÓŁW długi tekst", ui::Rgb{0, 0, 0});  // far out, clipped
  c.resetClip();
  for (int y = 0; y < 16; ++y) {
    for (int x = 0; x < 32; ++x) {
      if (x < 4 || x >= 12 || y < 4 || y >= 12) TEST_ASSERT_EQUAL_HEX16(0xFFFF, buf[y * 32 + x]);
    }
  }
  std::vector<uint8_t> gb(16 * 8 / 2, 0);
  ui::Gray4Canvas g(16, 8, gb.data());
  g.fill(ui::Rect{3, 0, 1, 8}, 15);
  TEST_ASSERT_EQUAL_HEX8(0x0F, gb[1]);  // x=3: low nibble of byte 1
  g.fill(ui::Rect{2, 0, 1, 1}, 9);
  TEST_ASSERT_EQUAL_HEX8(0x9F, gb[1]);  // x=2: high nibble
  TEST_ASSERT_EQUAL_UINT8(9, g.get(2, 0));
  g.fill(ui::Rect{14, 6, 10, 10}, 15);  // partly outside
  TEST_ASSERT_EQUAL_UINT8(15, g.get(15, 7));
}

// M0 display tester feed: always marked TEST, deterministic VU, the same gesture rules.
void test_demo_feed() {
  ui::DemoFeed feed;
  ui::UiCore core(feed);
  core.begin(0);
  core.bootDone(10);
  ui::UiInput in = feed.input(1000);
  TEST_ASSERT_TRUE(in.demo);
  TEST_ASSERT_FALSE(in.network);
  TEST_ASSERT_EQUAL(1, in.sources.size());
  ui::ViewModel v = core.view(in, 1000);
  TEST_ASSERT_NOT_NULL(std::strstr(v.toText().c_str(), "demo=1"));
  TEST_ASSERT_EQUAL_UINT8(ui::demoVu(5000, 0), ui::demoVu(5000, 0));
  bool moved = false;
  for (uint32_t t = 0; t < 4000; t += 33) {
    if (ui::demoVu(t, 0) != ui::demoVu(t + 33, 0)) moved = true;
  }
  TEST_ASSERT_TRUE(moved);
  core.handle(Action::Long, feed.input(1100), 1100);  // list
  TEST_ASSERT_EQUAL(Screen::Stations, core.screen());
  core.handle(Action::RotateRight, feed.input(1200), 1200);
  core.tick(feed.input(1200), 1200);
  TEST_ASSERT_EQUAL_STRING("2/4", core.view(feed.input(1200), 1200).footerLeft.c_str());
  core.handle(Action::Click, feed.input(1300), 1300);
  TEST_ASSERT_EQUAL(1, feed.station());
  core.handle(Action::Click, feed.input(1400), 1400);  // play/pause
  TEST_ASSERT_FALSE(feed.playing());
  TEST_ASSERT_EQUAL_UINT8(0, feed.input(1500).vuLeft);  // stopped: no level
}

}  // namespace

// --- M5b: MENU, POWER, SOFT_STANDBY ---------------------------------------------------------

void test_menu_opens_only_from_player_and_navigates_levels() {
  Rig r;
  r.act(Action::RotateRight);  // GŁOŚNOŚĆ
  r.act(Action::PowerDouble);  // no MENU outside PLAYER
  TEST_ASSERT_EQUAL(Screen::Volume, r.core.screen());
  r.act(Action::PowerClick);
  r.act(Action::PowerDouble);
  TEST_ASSERT_EQUAL(Screen::Menu, r.core.screen());
  ui::ViewModel v = r.core.view(r.svc.input(), r.now);
  TEST_ASSERT_EQUAL_STRING("MENU", v.header.c_str());
  TEST_ASSERT_EQUAL_STRING("Audio", v.center.c_str());
  TEST_ASSERT_EQUAL_STRING("1/3", v.footerLeft.c_str());
  r.act(Action::RotateLeft);  // edge: no wrap
  TEST_ASSERT_EQUAL_STRING("1/3", r.core.view(r.svc.input(), r.now).footerLeft.c_str());
  r.act(Action::RotateRight);
  r.act(Action::RotateRight);
  r.act(Action::RotateRight);
  v = r.core.view(r.svc.input(), r.now);
  TEST_ASSERT_EQUAL_STRING("Informacje", v.center.c_str());
  TEST_ASSERT_EQUAL_STRING("3/3", v.footerLeft.c_str());
  r.act(Action::Click);
  v = r.core.view(r.svc.input(), r.now);
  TEST_ASSERT_EQUAL_STRING("INFORMACJE", v.header.c_str());
  TEST_ASSERT_EQUAL_STRING("Wersja: 2.0.7 (test)", v.center.c_str());
  TEST_ASSERT_EQUAL_STRING("1/6", v.footerLeft.c_str());
  std::string all;
  for (int i = 0; i < 6; ++i) {
    all += r.core.view(r.svc.input(), r.now).center + "\n";
    r.act(Action::RotateRight);
  }
  TEST_ASSERT_TRUE(all.find("IP: 192.0.2.10") != std::string::npos);
  TEST_ASSERT_TRUE(all.find("Sieć: LabNet, -61 dBm") != std::string::npos);
  TEST_ASSERT_TRUE(all.find("Źródło: Radio internetowe") != std::string::npos);
  TEST_ASSERT_TRUE(all.find("Pamięć: 120 KiB / PSRAM 7000 KiB") != std::string::npos);
  TEST_ASSERT_TRUE(all.find("Czas pracy: 3 h 25 min") != std::string::npos);
  TEST_ASSERT_TRUE(all.find("MAC") == std::string::npos);
  const size_t n = r.svc.log.size();
  r.act(Action::Click);  // read only: nothing
  TEST_ASSERT_EQUAL(n, r.svc.log.size());
  r.act(Action::DoubleClick);  // a level up, at the parent item
  v = r.core.view(r.svc.input(), r.now);
  TEST_ASSERT_EQUAL_STRING("MENU", v.header.c_str());
  TEST_ASSERT_EQUAL_STRING("Informacje", v.center.c_str());
  r.act(Action::Long);  // at the root: PLAYER
  TEST_ASSERT_EQUAL(Screen::Player, r.core.screen());
  TEST_ASSERT_EQUAL(n, r.svc.log.size());
}

void test_menu_edit_is_a_draft_with_preview() {
  Rig r;
  r.act(Action::PowerDouble);
  r.act(Action::RotateRight);
  r.act(Action::Click);  // WYŚWIETLACZ
  ui::ViewModel v = r.core.view(r.svc.input(), r.now);
  TEST_ASSERT_EQUAL_STRING("WYŚWIETLACZ", v.header.c_str());
  TEST_ASSERT_EQUAL_STRING("Jasność: 100%", v.center.c_str());
  r.act(Action::Click);  // edit
  TEST_ASSERT_TRUE(r.core.editing());
  r.act(Action::RotateLeft);
  r.act(Action::RotateLeft);
  v = r.core.view(r.svc.input(), r.now);
  TEST_ASSERT_EQUAL_STRING("WYŚWIETLACZ • EDYCJA", v.header.c_str());
  TEST_ASSERT_EQUAL_STRING("Jasność: 90%", v.center.c_str());
  TEST_ASSERT_EQUAL_UINT8(90, v.brightness);           // live preview
  TEST_ASSERT_EQUAL_UINT8(100, r.svc.settings.brightness);  // nothing saved (WWW sees 100)
  r.act(Action::DoubleClick);  // the draft is dropped, the item stays (UXD-057)
  TEST_ASSERT_FALSE(r.core.editing());
  v = r.core.view(r.svc.input(), r.now);
  TEST_ASSERT_EQUAL_UINT8(100, v.brightness);
  TEST_ASSERT_EQUAL_STRING("WYŚWIETLACZ", v.header.c_str());
  TEST_ASSERT_EQUAL_STRING("Jasność: 100%", v.center.c_str());
  r.act(Action::Click);
  for (int i = 0; i < 30; ++i) r.act(Action::RotateLeft, 20);  // clamped at the minimum
  r.act(Action::Long);  // DŁUGO also drops it
  TEST_ASSERT_EQUAL_UINT8(100, r.svc.settings.brightness);
  r.act(Action::Click);
  r.act(Action::RotateLeft);
  r.act(Action::Click);  // KLIK saves and stays
  TEST_ASSERT_FALSE(r.core.editing());
  TEST_ASSERT_EQUAL(Screen::Menu, r.core.screen());
  TEST_ASSERT_EQUAL_UINT8(95, r.svc.settings.brightness);
  TEST_ASSERT_EQUAL_UINT8(95, r.core.view(r.svc.input(), r.now).brightness);
  // edit, then POWER-KLIK: PLAYER, draft dropped
  r.act(Action::Click);
  r.act(Action::RotateLeft);
  r.act(Action::PowerClick);
  TEST_ASSERT_EQUAL(Screen::Player, r.core.screen());
  TEST_ASSERT_EQUAL_UINT8(95, r.core.view(r.svc.input(), r.now).brightness);
}

void test_menu_timeout_drops_the_draft() {
  Rig r;
  r.act(Action::PowerDouble);
  r.act(Action::RotateRight);
  r.act(Action::Click);
  r.act(Action::Click);
  r.act(Action::RotateLeft);
  r.wait(9000);  // 9 s: still editing
  TEST_ASSERT_TRUE(r.core.editing());
  r.act(Action::RotateLeft);  // a gesture restarts the count
  r.wait(9900);
  TEST_ASSERT_EQUAL(Screen::Menu, r.core.screen());
  r.wait(200);
  TEST_ASSERT_EQUAL(Screen::Player, r.core.screen());
  TEST_ASSERT_FALSE(r.core.editing());
  TEST_ASSERT_EQUAL_UINT8(100, r.svc.settings.brightness);
  TEST_ASSERT_EQUAL_UINT8(100, r.core.view(r.svc.input(), r.now).brightness);
}

void test_menu_conflict_with_www_is_not_overwritten() {
  Rig r;
  r.act(Action::PowerDouble);
  r.act(Action::RotateRight);
  r.act(Action::Click);
  r.act(Action::Click);  // edit brightness at revision 1
  r.act(Action::RotateLeft);
  audio::SettingsPatch www;  // another tab saves 50 in between (no precondition)
  www.brightness = 50;
  TEST_ASSERT_TRUE(r.svc.applySettings(www) == audio::LevelStatus::Changed);
  r.act(Action::Click);
  TEST_ASSERT_EQUAL_UINT8(50, r.svc.settings.brightness);  // the WWW value stays
  ui::ViewModel v = r.core.view(r.svc.input(), r.now);
  TEST_ASSERT_EQUAL_STRING("Zmieniono w WWW", v.overlay.c_str());
  TEST_ASSERT_EQUAL_STRING("Jasność: 50%", v.center.c_str());  // immediate sync
}

void test_menu_audio_toggles_and_labels() {
  Rig r;
  r.act(Action::PowerDouble);
  r.act(Action::Click);  // AUDIO
  ui::ViewModel v = r.core.view(r.svc.input(), r.now);
  TEST_ASSERT_EQUAL_STRING("AUDIO", v.header.c_str());
  TEST_ASSERT_EQUAL_STRING("Tryb wyjścia: Lokalne", v.center.c_str());
  TEST_ASSERT_EQUAL_STRING("1/5", v.footerLeft.c_str());
  r.act(Action::RotateRight);
  TEST_ASSERT_EQUAL_STRING("Maksymalna głośność: 75%", r.core.view(r.svc.input(), r.now).center.c_str());
  r.act(Action::RotateLeft);
  r.act(Action::Click);  // toggle: saved at once, stays
  TEST_ASSERT_TRUE(r.svc.settings.outputMode == config::OutputMode::Line);
  v = r.core.view(r.svc.input(), r.now);
  TEST_ASSERT_EQUAL_STRING("Tryb wyjścia: LINE", v.center.c_str());
  TEST_ASSERT_EQUAL_STRING("1/4", v.footerLeft.c_str());  // start value hidden in LINE
  r.act(Action::RotateRight);
  TEST_ASSERT_EQUAL_STRING("Poziom LINE: 75%", r.core.view(r.svc.input(), r.now).center.c_str());
  r.act(Action::RotateRight);
  r.act(Action::Click);  // startup mode fixed -> last
  TEST_ASSERT_TRUE(r.svc.settings.startupMode == config::StartupMode::Last);
  r.act(Action::RotateRight);
  TEST_ASSERT_EQUAL_STRING("Tryb enkodera: Głośność", r.core.view(r.svc.input(), r.now).center.c_str());
  r.act(Action::Click);
  TEST_ASSERT_TRUE(r.svc.settings.encoderMode == config::EncoderMode::Navigation);
  TEST_ASSERT_EQUAL(Screen::Menu, r.core.screen());
}

void test_power_long_enters_standby_from_every_screen() {
  for (int start = 0; start < 5; ++start) {
    Rig r;
    if (start == 1) r.act(Action::RotateRight);   // GŁOŚNOŚĆ
    if (start == 2) r.act(Action::Long);          // STACJA
    if (start == 3) r.act(Action::DoubleClick);   // ŹRÓDŁA
    if (start == 4) r.act(Action::PowerDouble);   // MENU
    r.act(Action::PowerLong);
    TEST_ASSERT_EQUAL(Screen::Goodbye, r.core.screen());
    TEST_ASSERT_TRUE(r.svc.standbyOn);
    TEST_ASSERT_FALSE(r.svc.selOpen);  // no pending highlight survives
    TEST_ASSERT_TRUE(r.core.powerOnly());
    ui::ViewModel v = r.core.view(r.svc.input(), r.now);
    TEST_ASSERT_EQUAL_STRING("Do widzenia!", v.center.c_str());
    TEST_ASSERT_FALSE(v.panelOff);
    r.wait(1300);
    TEST_ASSERT_EQUAL(Screen::Standby, r.core.screen());
    TEST_ASSERT_TRUE(r.core.view(r.svc.input(), r.now).panelOff);
    // only POWER: the rest is ignored, no audio, no screen
    const size_t n = r.svc.log.size();
    for (Action a : {Action::RotateLeft, Action::RotateRight, Action::Click, Action::DoubleClick, Action::Long,
                     Action::PowerDouble, Action::PowerLong}) {
      r.act(a);
    }
    TEST_ASSERT_EQUAL(n, r.svc.log.size());
    TEST_ASSERT_EQUAL(Screen::Standby, r.core.screen());
    TEST_ASSERT_FALSE(r.core.keyDoubleHasAction());
    TEST_ASSERT_FALSE(r.core.powerDoubleHasAction());  // POWER-KLIK wakes without a window
    r.act(Action::PowerClick);
    TEST_ASSERT_EQUAL(Screen::Player, r.core.screen());
    TEST_ASSERT_EQUAL_STRING("wake", r.last().c_str());
    TEST_ASSERT_FALSE(r.svc.standbyOn);
  }
}

void test_standby_follows_the_api_and_wake_by_play() {
  Rig r;
  r.act(Action::PowerDouble);
  r.svc.standbyOn = true;  // API "standby"
  r.wait(10);
  TEST_ASSERT_EQUAL(Screen::Goodbye, r.core.screen());
  r.wait(1300);
  TEST_ASSERT_EQUAL(Screen::Standby, r.core.screen());
  r.svc.standbyOn = false;  // an explicit play from WWW woke it
  r.wait(10);
  TEST_ASSERT_EQUAL(Screen::Player, r.core.screen());
  TEST_ASSERT_FALSE(r.core.view(r.svc.input(), r.now).panelOff);
}

void test_double_window_only_where_double_acts() {
  Rig r;
  TEST_ASSERT_TRUE(r.core.keyDoubleHasAction());    // PLAYER: ŹRÓDŁA
  TEST_ASSERT_TRUE(r.core.powerDoubleHasAction());  // PLAYER: MENU
  r.act(Action::RotateRight);
  TEST_ASSERT_FALSE(r.core.keyDoubleHasAction());
  TEST_ASSERT_FALSE(r.core.powerDoubleHasAction());
  r.act(Action::PowerClick);
  r.act(Action::PowerDouble);
  TEST_ASSERT_TRUE(r.core.keyDoubleHasAction());    // MENU: a level up
  TEST_ASSERT_FALSE(r.core.powerDoubleHasAction());
}

void test_headless_power_rules() {
  using H = ui::HeadlessPower;
  TEST_ASSERT_TRUE(ui::headlessPower(Action::PowerClick, false, false) == H::ToggleMute);
  TEST_ASSERT_TRUE(ui::headlessPower(Action::PowerClick, false, true) == H::None);  // LINE: no MUTE
  TEST_ASSERT_TRUE(ui::headlessPower(Action::PowerLong, false, true) == H::Standby);
  TEST_ASSERT_TRUE(ui::headlessPower(Action::PowerDouble, false, false) == H::None);  // no MENU
  TEST_ASSERT_TRUE(ui::headlessPower(Action::PowerClick, true, false) == H::Wake);
  TEST_ASSERT_TRUE(ui::headlessPower(Action::PowerLong, true, false) == H::None);
  TEST_ASSERT_TRUE(ui::headlessPower(Action::RotateRight, false, false) == H::None);
  TEST_ASSERT_TRUE(ui::headlessPower(Action::Click, false, false) == H::None);
}

// PowerState: the hooks (console log, level rule) see the cause of this transition, not the last one.
void test_power_state_hooks_see_the_cause() {
  using voxone::core::PowerCause;
  using voxone::core::PowerState;
  std::vector<std::string> seen;
  PowerState p;
  p.setHooks({[&](uint32_t) { seen.push_back(std::string("enter:") + voxone::core::powerCauseId(p.lastCause())); },
              [&](uint32_t) { seen.push_back(std::string("wake:") + voxone::core::powerCauseId(p.lastCause())); }});
  TEST_ASSERT_TRUE(p.enter(PowerCause::Button, 10));
  TEST_ASSERT_FALSE(p.enter(PowerCause::Api, 20));  // already in standby: no hook, cause kept
  TEST_ASSERT_TRUE(p.wake(PowerCause::Play, 30));
  TEST_ASSERT_TRUE(p.enter(PowerCause::Api, 40));
  TEST_ASSERT_EQUAL(3, static_cast<int>(seen.size()));
  TEST_ASSERT_EQUAL_STRING("enter:button", seen[0].c_str());
  TEST_ASSERT_EQUAL_STRING("wake:play", seen[1].c_str());
  TEST_ASSERT_EQUAL_STRING("enter:api", seen[2].c_str());
  TEST_ASSERT_TRUE(p.standby());
}

void test_menu_and_standby_frames_render() {
  std::vector<uint16_t> fb(480 * 320);
  ui::Rgb565Canvas c(480, 320, fb.data());
  ui::ColorRenderer cr(c);
  Rig r;
  r.act(Action::PowerDouble);
  r.act(Action::RotateRight);
  r.act(Action::Click);
  r.act(Action::Click);
  cr.render(r.core.view(r.svc.input(), r.now));
  r.act(Action::PowerLong);
  cr.render(r.core.view(r.svc.input(), r.now));
  r.wait(1300);
  cr.render(r.core.view(r.svc.input(), r.now));
  for (uint16_t px : fb) TEST_ASSERT_EQUAL_HEX16(0, px);  // STANDBY: black, nothing stale
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_boot_takes_no_gestures);
  RUN_TEST(test_player_volume_mode_row);
  RUN_TEST(test_player_navigation_mode_row);
  RUN_TEST(test_player_line_row);
  RUN_TEST(test_line_closes_volume_screen);
  RUN_TEST(test_volume_screen_row_and_mute_view);
  RUN_TEST(test_volume_ip_unknown);
  RUN_TEST(test_volume_adaptive_step);
  RUN_TEST(test_volume_timeout_and_off);
  RUN_TEST(test_station_list_pending_confirm);
  RUN_TEST(test_gra_not_shown_when_stopped);
  RUN_TEST(test_external_selection_and_session_timeout);
  RUN_TEST(test_empty_list_and_source_without_list);
  RUN_TEST(test_sources_carousel);
  RUN_TEST(test_no_forbidden_jumps);
  RUN_TEST(test_vu_filter);
  RUN_TEST(test_vu_deterministic_and_in_view);
  RUN_TEST(test_state_and_format_texts);
  RUN_TEST(test_bt_player_texts);
  RUN_TEST(test_bt_gestures);
  RUN_TEST(test_stream_title_split);
  RUN_TEST(test_scroll_restart_and_marquee);
  RUN_TEST(test_text_fit_and_utf8);
  RUN_TEST(test_net_setup_fits);
  RUN_TEST(test_net_setup_renders);
  RUN_TEST(test_setup_code_redacted);
  RUN_TEST(test_renderers_golden_frames);
  RUN_TEST(test_renderers_redraw_only_changes);
  RUN_TEST(test_renderers_incremental_equals_full);
  RUN_TEST(test_color_vu_and_title_incremental);
  RUN_TEST(test_menu_opens_only_from_player_and_navigates_levels);
  RUN_TEST(test_menu_edit_is_a_draft_with_preview);
  RUN_TEST(test_menu_timeout_drops_the_draft);
  RUN_TEST(test_menu_conflict_with_www_is_not_overwritten);
  RUN_TEST(test_menu_audio_toggles_and_labels);
  RUN_TEST(test_power_long_enters_standby_from_every_screen);
  RUN_TEST(test_standby_follows_the_api_and_wake_by_play);
  RUN_TEST(test_double_window_only_where_double_acts);
  RUN_TEST(test_headless_power_rules);
  RUN_TEST(test_menu_and_standby_frames_render);
  RUN_TEST(test_power_state_hooks_see_the_cause);
  RUN_TEST(test_center_marquee_steps_touch_only_the_band);
  RUN_TEST(test_center_band_holds_every_b40_glyph);
  RUN_TEST(test_full_redraw_covers_the_panel);
  RUN_TEST(test_renderer_makes_no_port_calls);
  RUN_TEST(test_canvas_clipping);
  RUN_TEST(test_demo_feed);
  return UNITY_END();
}
