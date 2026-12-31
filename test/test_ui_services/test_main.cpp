// Host test (VOX-GEN2-20, M5a): UI Core over the real CORE services (one source of truth).
// UI Core + ServicePort + buildInput against the real RadioPlayer, StationStore, LevelControl,
// UserSettingsStore and the audio Controller with a fake backend: the gestures go to the same
// service calls as the API, so the limit, MUTE, LINE, the pending selection, the session timeout
// and "the playing station is not reloaded" hold for the display exactly as for the API.
#include <unity.h>

#include <atomic>
#include <cstring>
#include <string>

#include "audio/audio_control.h"
#include "audio/audio_engine.h"
#include "audio/level_control.h"
#include "config/user_settings.h"
#include "radio/radio_player.h"
#include "radio/station_store.h"
#include "support/memory_fs.h"
#include "ui/ui_core.h"
#include "ui/ui_services.h"

using namespace voxone;
using ui::Action;
using ui::Screen;

void setUp() {}
void tearDown() {}

namespace {

struct FakeBackend : audio::AudioBackend {
  audio::BackendStatus st;
  std::atomic<int> connects{0};
  int lastVolume = -1;
  bool connect(const char*) override {
    ++connects;
    st.httpStatus = 0;
    st.running = true;
    return true;
  }
  void stop() override { st.running = false; }
  void setVolume(uint8_t p) override { lastVolume = p; }
  void status(audio::BackendStatus& out) override { out = st; }
  void decode() {
    if (!st.running) return;
    st.pcmFrames += 1152;
    st.bitrate = 128000;
    st.vuLeft = 120;
    st.vuRight = 90;
    std::strcpy(st.codec, "MP3");
    std::strcpy(st.title, "Wykonawca - Utwór");
  }
};

struct World {
  test::MemoryFs fs;
  FakeBackend be;
  audio::Engine engine{be, audio::WatchdogConfig{}, [] { return true; }, [](const char*) {}};
  audio::Controller ctl{engine};
  radio::ControllerPort audioPort{ctl};
  audio::ControllerLevelPort levelPort{ctl};
  radio::StationStore stations{&fs, "/voxone"};
  config::UserSettingsStore settings{&fs, "/voxone"};
  audio::LevelControl levels{settings, &levelPort};
  radio::RadioPlayer player{stations, &audioPort};
  uint32_t t = 1000;
  ui::Services svc;
  ui::ServicePort* port = nullptr;
  ui::UiCore* core = nullptr;
  uint32_t a = 0, b = 0, c = 0;

  World() {
    stations.load();
    settings.load();
    levels.begin(t);
    a = stations.add("Alfa", "http://a.example/a.mp3").id;
    b = stations.add("Beta", "http://b.example/b.mp3").id;
    c = stations.add("Gamma", "http://c.example/c.mp3").id;
    // Firmware order (app/main.cpp): the port exists from the boot splash on, the services are
    // wired later in setup(). The port must see them (HIL 2.0.6: a copy left every command dead).
    port = new ui::ServicePort(svc, [this] { return ctl.snapshot(); });
    svc.player = &player;
    svc.stations = &stations;
    svc.levels = &levels;
    svc.clock = [this] { return t; };
    core = new ui::UiCore(*port);
    core->begin(t);
    core->bootDone(t);
  }
  ~World() {
    delete core;
    delete port;
  }
  World(const World&) = delete;
  World& operator=(const World&) = delete;

  void step(int n = 4) {
    for (int i = 0; i < n; ++i) {
      t += 50;
      ctl.step(t, false);
      be.decode();
      ctl.step(t, true);
      player.tick(core::Source::Radio, t, levels.returnTimeoutMs());
      levels.tick(t);
    }
  }
  ui::UiInput in() { return ui::buildInput(svc, ctl.snapshot(), ui::NetInfo{true, "192.0.2.10"}); }
  void act(Action x) {
    t += 100;
    core->handle(x, in(), t);
    step();
    core->tick(in(), t);
  }
  void wait(uint32_t ms) {
    const uint32_t end = t + ms;
    while (t < end) {
      step(1);
      core->tick(in(), t);
    }
  }
};

void test_play_pause_and_now_playing() {
  World w;
  TEST_ASSERT_EQUAL_STRING("", w.in().station.c_str());  // cold start: no station (UX-PWR-005)
  w.player.play(w.b);
  w.step(6);
  w.core->tick(w.in(), w.t);
  ui::UiInput in = w.in();
  TEST_ASSERT_EQUAL(audio::State::Playing, in.audioState);
  TEST_ASSERT_EQUAL_STRING("Beta", in.station.c_str());
  TEST_ASSERT_EQUAL_UINT32(w.b, in.playingId);
  TEST_ASSERT_EQUAL_STRING("Wykonawca", in.artist.c_str());
  TEST_ASSERT_EQUAL_STRING("Utwór", in.title.c_str());
  TEST_ASSERT_EQUAL_UINT8(120, in.vuLeft);
  ui::ViewModel v = w.core->view(in, w.t);
  TEST_ASSERT_EQUAL_STRING("Gra", v.state.c_str());
  TEST_ASSERT_EQUAL_STRING("MP3 · 128 kbit/s", v.format.c_str());
  w.act(Action::Click);  // stop
  TEST_ASSERT_EQUAL(audio::State::Idle, w.in().audioState);
  TEST_ASSERT_EQUAL_STRING("stop accepted", w.port->last().c_str());
  // Stopped: PLAYER names the station PLAY resumes (UX-PWR-002), nothing plays.
  TEST_ASSERT_EQUAL_STRING("Beta", w.in().station.c_str());
  TEST_ASSERT_EQUAL_UINT32(0, w.in().playingId);
  TEST_ASSERT_EQUAL_STRING("", w.in().artist.c_str());  // no track of the ended stream
  TEST_ASSERT_EQUAL_STRING("", w.in().title.c_str());
  const int connects = w.be.connects;
  w.act(Action::Click);  // resume the same station
  w.step(4);
  TEST_ASSERT_EQUAL(audio::State::Playing, w.in().audioState);
  TEST_ASSERT_EQUAL_UINT32(w.b, w.in().playingId);
  TEST_ASSERT_EQUAL(connects + 1, w.be.connects);
}

void test_selection_through_radio_player() {
  World w;
  w.player.play(w.a);
  w.step(6);
  w.core->tick(w.in(), w.t);
  const int connects = w.be.connects;
  w.act(Action::Long);  // Głośność mode: list at the current station
  TEST_ASSERT_EQUAL(Screen::Stations, w.core->screen());
  TEST_ASSERT_EQUAL_UINT32(w.a, w.in().selectionId);
  w.act(Action::RotateRight);
  w.act(Action::RotateRight);
  w.act(Action::RotateRight);  // edge (3 stations)
  ui::UiInput in = w.in();
  TEST_ASSERT_EQUAL_UINT32(w.c, in.selectionId);
  TEST_ASSERT_EQUAL(2, in.selectionIndex);
  TEST_ASSERT_EQUAL_STRING("Gamma", in.selectionName.c_str());
  TEST_ASSERT_EQUAL(connects, w.be.connects);  // pending only
  TEST_ASSERT_EQUAL_STRING("3/3", w.core->view(in, w.t).footerLeft.c_str());
  w.act(Action::Click);
  w.step(4);
  TEST_ASSERT_EQUAL(Screen::Player, w.core->screen());
  TEST_ASSERT_EQUAL_UINT32(w.c, w.in().playingId);
  TEST_ASSERT_EQUAL(connects + 1, w.be.connects);
  // confirm on the station that plays: no reload
  w.act(Action::Long);
  w.act(Action::Click);
  TEST_ASSERT_EQUAL(connects + 1, w.be.connects);
  TEST_ASSERT_EQUAL_STRING("confirm unchanged", w.port->last().c_str());
}

void test_api_next_and_session_timeout() {
  World w;
  w.player.play(w.a);
  w.step(6);
  w.core->tick(w.in(), w.t);
  // API "next" (another client): the same session shows on the display
  w.player.move(core::Source::Radio, 1, w.t, w.levels.returnTimeoutMs());
  w.core->tick(w.in(), w.t);
  TEST_ASSERT_EQUAL(Screen::Stations, w.core->screen());
  TEST_ASSERT_EQUAL_STRING("Beta", w.core->view(w.in(), w.t).center.c_str());
  // "Czas powrotu" (10 s default) in the radio player closes it, the display follows
  w.wait(10500);
  TEST_ASSERT_FALSE(w.in().selectionOpen);
  TEST_ASSERT_EQUAL(Screen::Player, w.core->screen());
  TEST_ASSERT_EQUAL_UINT32(w.a, w.in().playingId);
}

void test_levels_limit_mute_line() {
  World w;
  audio::SettingsPatch p;
  p.maxVolume = 40;
  w.levels.update(p, w.t);
  w.act(Action::RotateRight);
  TEST_ASSERT_EQUAL(Screen::Volume, w.core->screen());
  for (int i = 0; i < 40; ++i) w.act(Action::RotateRight);
  TEST_ASSERT_TRUE(w.in().volume <= 100);
  TEST_ASSERT_TRUE(w.levels.view().output <= 40);  // the limit holds for the encoder path
  w.act(Action::Click);  // MUTE
  TEST_ASSERT_TRUE(w.in().muted);
  TEST_ASSERT_EQUAL_STRING("MUTE", w.core->view(w.in(), w.t).center.c_str());
  w.act(Action::Long);
  // LINE: no GŁOŚNOŚĆ, no MUTE, the turn navigates
  audio::SettingsPatch line;
  line.outputMode = config::OutputMode::Line;
  w.levels.update(line, w.t);
  w.step();
  ui::UiInput in = w.in();
  TEST_ASSERT_TRUE(in.line);
  TEST_ASSERT_FALSE(in.muted);  // entering LINE ends MUTE (level control)
  TEST_ASSERT_EQUAL(config::EncoderMode::Navigation, in.encoder);
  const uint8_t vol = w.levels.view().volume;
  w.act(Action::PowerClick);
  TEST_ASSERT_FALSE(w.levels.view().muted);
  w.act(Action::RotateRight);
  TEST_ASSERT_EQUAL(Screen::Stations, w.core->screen());
  TEST_ASSERT_EQUAL_UINT8(vol, w.levels.view().volume);
  w.act(Action::Long);
  w.act(Action::Long);  // LINE: message, no GŁOŚNOŚĆ
  TEST_ASSERT_EQUAL(Screen::Player, w.core->screen());
  TEST_ASSERT_EQUAL_STRING("LINE — stały poziom", w.core->view(w.in(), w.t).overlay.c_str());
}

void test_sources_only_real_ones() {
  World w;
  ui::UiInput in = w.in();
  TEST_ASSERT_EQUAL(1, in.sources.size());
  w.act(Action::DoubleClick);
  ui::ViewModel v = w.core->view(w.in(), w.t);
  TEST_ASSERT_EQUAL_STRING("1/1", v.footerLeft.c_str());
  TEST_ASSERT_EQUAL_STRING("AKTYWNE", v.footerRight.c_str());
  TEST_ASSERT_FALSE(v.hasNext);
  w.act(Action::Click);  // the active one: no command
  TEST_ASSERT_EQUAL(Screen::Player, w.core->screen());
}

void test_no_radio_service() {
  test::MemoryFs fs;
  config::UserSettingsStore settings{&fs, "/voxone"};
  settings.load();
  audio::LevelControl levels{settings, nullptr};
  levels.begin(0);
  ui::Services s;
  s.levels = &levels;
  ui::ServicePort port(s, nullptr);
  ui::UiCore core(port);
  core.begin(0);
  core.bootDone(0);
  ui::UiInput in = ui::buildInput(s, audio::Snapshot{}, ui::NetInfo{});
  core.handle(Action::Click, in, 10);
  TEST_ASSERT_EQUAL_STRING("playpause unavailable", port.last().c_str());
  core.handle(Action::Long, in, 20);
  TEST_ASSERT_EQUAL(Screen::Player, core.screen());
  TEST_ASSERT_EQUAL_STRING("Brak stacji", core.view(in, 20).overlay.c_str());
}

}  // namespace

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_play_pause_and_now_playing);
  RUN_TEST(test_selection_through_radio_player);
  RUN_TEST(test_api_next_and_session_timeout);
  RUN_TEST(test_levels_limit_mute_line);
  RUN_TEST(test_sources_only_real_ones);
  RUN_TEST(test_no_radio_service);
  return UNITY_END();
}
