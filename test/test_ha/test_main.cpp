// Host test (VOX-GEN2-26, M4g): Home Assistant as a plain GEN2 source.
//  - audio::Engine PlayKind::Media: natural end -> finished (idle, no retry), failures final, a
//    network wait only before the start, stations still limited to kUrlMax, media to kMediaUrlMax;
//  - ha::checkMedia: http:// and https:// (GEN2-27, verified TLS), no user info, length, metadata UTF-8;
//  - ha::HaSource: states over the real Controller, new media replaces old, stop / resume
//    (no_media) / leave, a replaced session reads idle, the URL never in the view;
//  - core::SourceManager: HA listed last when present, explicit select only, Radio -> HA -> Radio
//    resumes the radio only if it played, BT -> HA waits for the route flush, leaving HA stops it;
//  - ui: PLAYER texts for HA (ready without pretending to play, finished, error).
#include <unity.h>

#include <cstring>
#include <string>

#include "audio/audio_control.h"
#include "audio/audio_engine.h"
#include "core/source_manager.h"
#include "ha/ha_source.h"
#include "radio/radio_player.h"
#include "ui/ui_core.h"
#include "ui/ui_services.h"

using namespace voxone;

void setUp() {}
void tearDown() {}

namespace {

struct FakeBackend : audio::AudioBackend {
  audio::BackendStatus st;
  int connects = 0;
  bool failConnect = false;
  voxone::net::TlsFailure tls = voxone::net::TlsFailure::None;  // TLS verdict of a failed connect
  std::string lastUrl;
  bool connect(const char* url) override {
    ++connects;
    lastUrl = url;
    st.httpStatus = 0;
    st.tls = failConnect ? tls : voxone::net::TlsFailure::None;
    st.running = !failConnect;
    return !failConnect;
  }
  void stop() override { st.running = false; }
  void setVolume(uint8_t) override {}
  void status(audio::BackendStatus& out) override { out = st; }
  void decode() {
    if (st.running) st.pcmFrames += 1152;
  }
};

struct Rig {
  FakeBackend be;
  bool net = true;
  audio::Engine engine{be, audio::WatchdogConfig{}, [this] { return net; }, [](const char*) {}};
  audio::Controller ctl{engine};
  radio::ControllerPort port{ctl};
  ha::HaSource ha{&port};
  uint32_t t = 0;
  void run(int steps = 1) {
    for (int i = 0; i < steps; ++i) {
      be.decode();
      t += 50;
      ctl.step(t, true);
    }
  }
};

const char* kMedia = "http://ha.local:8123/api/tts_proxy/abc.mp3?authSig=SECRET";

ha::Media media(const char* url = kMedia) {
  ha::Media m;
  m.url = url;
  m.title = "Dzwonek";
  m.artist = "Home Assistant";
  return m;
}

// ---- engine: finite media ----

void test_engine_media_ends_finished_without_retry() {
  FakeBackend be;
  audio::Engine e(be, audio::WatchdogConfig{}, [] { return true; }, [](const char*) {});
  TEST_ASSERT_EQUAL(audio::Error::None, e.play(kMedia, 0, audio::PlayKind::Media));
  TEST_ASSERT_EQUAL(audio::PlayKind::Media, e.snapshot().kind);
  be.decode();
  e.tick(50);
  TEST_ASSERT_EQUAL(audio::State::Playing, e.snapshot().state);
  be.decode();
  be.st.running = false;  // natural EOF: no failure hint
  e.tick(100);
  TEST_ASSERT_EQUAL(audio::State::Idle, e.snapshot().state);
  TEST_ASSERT_TRUE(e.snapshot().finished);
  TEST_ASSERT_FALSE(e.snapshot().hasSource);
  TEST_ASSERT_EQUAL_UINT32(1, e.snapshot().finishedCount);
  for (uint32_t t = 150; t < 5000; t += 50) e.tick(t);
  TEST_ASSERT_EQUAL(1, be.connects);  // never reconnected
  // the same end for a stream is a transient failure (retry)
  TEST_ASSERT_EQUAL(audio::Error::None, e.play("http://radio.example/live", 6000));
  TEST_ASSERT_FALSE(e.snapshot().finished);
  be.decode();
  e.tick(6050);
  be.st.running = false;
  e.tick(6100);
  TEST_ASSERT_EQUAL(audio::State::Retrying, e.snapshot().state);
  e.stop();
  TEST_ASSERT_FALSE(e.snapshot().finished);
}

void test_engine_media_short_file_and_failures() {
  FakeBackend be;
  audio::Engine e(be, audio::WatchdogConfig{}, [] { return true; }, [](const char*) {});
  e.play(kMedia, 0, audio::PlayKind::Media);
  be.decode();
  be.st.running = false;  // decoded completely between two ticks
  e.tick(50);
  TEST_ASSERT_TRUE(e.snapshot().finished);
  // ended before any audio: not finished, a final error (no retry for media)
  e.play(kMedia, 100, audio::PlayKind::Media);
  be.st.running = false;
  e.tick(150);
  TEST_ASSERT_EQUAL(audio::State::Error, e.snapshot().state);
  TEST_ASSERT_EQUAL(audio::Error::StreamEnded, e.snapshot().error);
  TEST_ASSERT_FALSE(e.snapshot().finished);
  // HTTP 503 (transient for radio): final for media
  e.play(kMedia, 200, audio::PlayKind::Media);
  be.st.httpStatus = 503;
  be.st.running = false;
  e.tick(250);
  TEST_ASSERT_EQUAL(audio::State::Error, e.snapshot().state);
  TEST_ASSERT_EQUAL(audio::Error::HttpStatus, e.snapshot().error);
  const int c = be.connects;
  for (uint32_t t = 300; t < 40000; t += 100) e.tick(t);
  TEST_ASSERT_EQUAL(c, be.connects);
}

void test_engine_media_network_wait_only_before_start() {
  FakeBackend be;
  bool net = false;
  audio::Engine e(be, audio::WatchdogConfig{}, [&net] { return net; }, [](const char*) {});
  e.play(kMedia, 0, audio::PlayKind::Media);
  TEST_ASSERT_EQUAL(audio::State::WaitingNetwork, e.snapshot().state);
  net = true;
  e.tick(100);
  e.tick(1200);
  TEST_ASSERT_EQUAL(audio::State::Connecting, e.snapshot().state);
  be.decode();
  e.tick(1250);
  TEST_ASSERT_EQUAL(audio::State::Playing, e.snapshot().state);
  net = false;  // lost while playing: the file does not start again later
  be.st.running = false;
  e.tick(1300);
  TEST_ASSERT_EQUAL(audio::State::Error, e.snapshot().state);
  TEST_ASSERT_EQUAL(audio::Error::NoNetwork, e.snapshot().error);
  net = true;
  for (uint32_t t = 1400; t < 10000; t += 100) e.tick(t);
  TEST_ASSERT_EQUAL(audio::State::Error, e.snapshot().state);
  TEST_ASSERT_EQUAL(1, be.connects);
}

void test_url_limits_stations_vs_media() {
  std::string u = "http://ha.local/" + std::string(audio::kUrlMax, 'a');
  TEST_ASSERT_FALSE(audio::validUrl(u.c_str()));
  TEST_ASSERT_TRUE(audio::validUrl(u.c_str(), audio::kMediaUrlMax));
  FakeBackend be;
  audio::Engine e(be, audio::WatchdogConfig{}, [] { return true; }, [](const char*) {});
  TEST_ASSERT_EQUAL(audio::Error::BadUrl, e.play(u.c_str(), 0));
  TEST_ASSERT_EQUAL(audio::Error::None, e.play(u.c_str(), 0, audio::PlayKind::Media));
  TEST_ASSERT_EQUAL_STRING(u.c_str(), be.lastUrl.c_str());
  std::string max = "http://h/" + std::string(audio::kMediaUrlMax - 9, 'b');
  TEST_ASSERT_TRUE(audio::validUrl(max.c_str(), audio::kMediaUrlMax));
  max += 'b';
  TEST_ASSERT_FALSE(audio::validUrl(max.c_str(), audio::kMediaUrlMax));
  audio::Controller ctl(e);
  TEST_ASSERT_EQUAL(audio::Error::BadUrl, ctl.requestPlay(u.c_str(), 1));
  TEST_ASSERT_EQUAL(audio::Error::None, ctl.requestPlay(u.c_str(), 0, nullptr, audio::PlayKind::Media));
  char origin[80];
  audio::urlOrigin(u.c_str(), origin, sizeof(origin));
  TEST_ASSERT_EQUAL_STRING("http://ha.local", origin);
}

// ---- validation ----

void test_check_media() {
  const char* field = nullptr;
  TEST_ASSERT_EQUAL(ha::MediaCheck::Ok, ha::checkMedia(media(), &field));
  TEST_ASSERT_NULL(field);
  TEST_ASSERT_EQUAL(ha::MediaCheck::InvalidUrl, ha::checkMedia(media("HTTP://HA.local/x.mp3")));  // as stations
  TEST_ASSERT_EQUAL(ha::MediaCheck::Ok, ha::checkMedia(media("https://ha.local/x.mp3")));  // GEN2-27: verified TLS
  TEST_ASSERT_EQUAL(ha::MediaCheck::Ok, ha::checkMedia(media("https://ha.example:8123/api/tts_proxy/a.mp3?t=1")));
  TEST_ASSERT_EQUAL(ha::MediaCheck::InvalidUrl, ha::checkMedia(media("HTTPS://ha.local/x.mp3")));
  TEST_ASSERT_EQUAL(ha::MediaCheck::InvalidUrl, ha::checkMedia(media("https://")));
  TEST_ASSERT_EQUAL(ha::MediaCheck::UserInfo, ha::checkMedia(media("https://u:p@ha.local/x.mp3")));
  TEST_ASSERT_EQUAL(ha::MediaCheck::Ok, ha::checkMedia(media("https://ha.local/x@y.mp3")));
  TEST_ASSERT_EQUAL(ha::MediaCheck::UserInfo, ha::checkMedia(media("http://u:p@ha.local/x.mp3")));
  TEST_ASSERT_EQUAL(ha::MediaCheck::Ok, ha::checkMedia(media("http://ha.local/x@y.mp3")));  // '@' in the path
  TEST_ASSERT_EQUAL(ha::MediaCheck::InvalidUrl, ha::checkMedia(media("ftp://ha.local/x.mp3")));
  TEST_ASSERT_EQUAL(ha::MediaCheck::InvalidUrl, ha::checkMedia(media("http://")));
  TEST_ASSERT_EQUAL(ha::MediaCheck::InvalidUrl, ha::checkMedia(media("http://ha.local/a b")));
  ha::Media nul = media();
  nul.url = std::string("http://ha.local/a\0b", 19);
  TEST_ASSERT_EQUAL(ha::MediaCheck::InvalidUrl, ha::checkMedia(nul));
  ha::Media m = media();
  m.title = std::string(ha::kTextMax, 'x');
  TEST_ASSERT_EQUAL(ha::MediaCheck::Ok, ha::checkMedia(m));
  m.title += 'x';
  TEST_ASSERT_EQUAL(ha::MediaCheck::InvalidText, ha::checkMedia(m, &field));
  TEST_ASSERT_EQUAL_STRING("title", field);
  m = media();
  m.artist = "\xC3\x28";  // invalid UTF-8
  TEST_ASSERT_EQUAL(ha::MediaCheck::InvalidText, ha::checkMedia(m, &field));
  TEST_ASSERT_EQUAL_STRING("artist", field);
  m = media();
  m.album = "a\nb";
  TEST_ASSERT_EQUAL(ha::MediaCheck::InvalidText, ha::checkMedia(m, &field));
  TEST_ASSERT_EQUAL_STRING("album", field);
  m = media();
  m.album = "Zażółć gęślą jaźń";
  m.contentType = "audio/mpeg";
  TEST_ASSERT_EQUAL(ha::MediaCheck::Ok, ha::checkMedia(m));
  m.contentType = "audio/\x01";
  TEST_ASSERT_EQUAL(ha::MediaCheck::InvalidText, ha::checkMedia(m, &field));
  TEST_ASSERT_EQUAL_STRING("contentType", field);
}

// ---- HaSource ----

void test_ha_source_states() {
  Rig r;
  ha::View v = r.ha.view();
  TEST_ASSERT_EQUAL(ha::State::Idle, v.state);
  TEST_ASSERT_EQUAL_UINT32(0, v.mediaId);
  TEST_ASSERT_EQUAL(ha::Status::NoMedia, r.ha.resume().status);
  TEST_ASSERT_EQUAL(ha::Status::Unchanged, r.ha.stop().status);
  ha::Outcome o = r.ha.play(media());
  TEST_ASSERT_EQUAL(ha::Status::Accepted, o.status);
  TEST_ASSERT_EQUAL_UINT32(1, o.mediaId);
  TEST_ASSERT_TRUE(o.ticket > 0);
  v = r.ha.view();
  TEST_ASSERT_EQUAL(ha::State::Connecting, v.state);  // pending in the queue
  TEST_ASSERT_EQUAL_STRING("Dzwonek", v.title.c_str());
  TEST_ASSERT_EQUAL_STRING("ha.local:8123", v.host.c_str());
  r.run(2);
  v = r.ha.view();
  TEST_ASSERT_EQUAL(ha::State::Playing, v.state);
  TEST_ASSERT_TRUE(r.ha.live());
  TEST_ASSERT_EQUAL(ha::Status::Unchanged, r.ha.resume().status);
  TEST_ASSERT_EQUAL_STRING(kMedia, r.be.lastUrl.c_str());
  // new media replaces the old one
  ha::Media m2 = media("http://ha.local:8123/local/b.mp3");
  m2.title = "";
  std::strcpy(r.be.st.title, "ID3 tytuł");
  o = r.ha.play(m2);
  TEST_ASSERT_EQUAL_UINT32(2, o.mediaId);
  r.run(2);
  v = r.ha.view();
  TEST_ASSERT_EQUAL(ha::State::Playing, v.state);
  TEST_ASSERT_EQUAL_STRING("ID3 tytuł", v.title.c_str());  // the stream's own title as fallback
  TEST_ASSERT_EQUAL(2, r.be.connects);
  // natural end
  r.be.st.running = false;
  r.run(1);
  v = r.ha.view();
  TEST_ASSERT_EQUAL(ha::State::Finished, v.state);
  TEST_ASSERT_EQUAL_UINT32(1, v.finished);
  TEST_ASSERT_EQUAL_UINT32(1, r.ha.view().finished);  // counted once
  TEST_ASSERT_FALSE(r.ha.live());
  TEST_ASSERT_EQUAL(ha::Status::NoMedia, r.ha.resume().status);
  TEST_ASSERT_EQUAL(ha::Status::Unchanged, r.ha.stop().status);
  TEST_ASSERT_EQUAL(ha::State::Idle, r.ha.view().state);
  TEST_ASSERT_TRUE(r.ha.view().title.empty());
  // stop while playing
  r.ha.play(media());
  r.run(2);
  o = r.ha.stop();
  TEST_ASSERT_EQUAL(ha::Status::Accepted, o.status);
  r.run(1);
  TEST_ASSERT_EQUAL(audio::State::Idle, r.ctl.snapshot().state);
  TEST_ASSERT_EQUAL(ha::State::Idle, r.ha.view().state);
  // error
  r.be.failConnect = true;
  r.ha.play(media());
  r.run(2);
  v = r.ha.view();
  TEST_ASSERT_EQUAL(ha::State::Error, v.state);
  TEST_ASSERT_EQUAL(audio::Error::ConnectFailed, v.error);
  TEST_ASSERT_EQUAL_UINT32(1, v.errors);
  TEST_ASSERT_EQUAL(voxone::net::TlsFailure::None, v.tls);
  // GEN2-27: https media refused by the TLS policy -> error tls with the reason, no retry
  r.be.tls = voxone::net::TlsFailure::Untrusted;
  o = r.ha.play(media("https://ha.local/x.mp3"));
  TEST_ASSERT_EQUAL(ha::Status::Accepted, o.status);
  r.run(2);
  v = r.ha.view();
  TEST_ASSERT_EQUAL(ha::State::Error, v.state);
  TEST_ASSERT_EQUAL(audio::Error::Tls, v.error);
  TEST_ASSERT_EQUAL(voxone::net::TlsFailure::Untrusted, v.tls);
  TEST_ASSERT_EQUAL_UINT32(2, v.errors);
  r.be.failConnect = false;
  r.be.tls = voxone::net::TlsFailure::None;
  // invalid media: nothing changes
  o = r.ha.play(media("https://u:p@ha.local/x.mp3"));
  TEST_ASSERT_EQUAL(ha::Status::Invalid, o.status);
  TEST_ASSERT_EQUAL(ha::MediaCheck::UserInfo, o.check);
  TEST_ASSERT_EQUAL(ha::State::Error, r.ha.view().state);
  TEST_ASSERT_EQUAL_UINT32(5, r.ha.view().mediaId);
}

void test_ha_source_replaced_session_and_leave() {
  Rig r;
  r.ha.play(media());
  r.run(2);
  TEST_ASSERT_EQUAL(ha::State::Playing, r.ha.view().state);
  // another request (e.g. the bench console) replaces the media: HA reads idle, not playing
  r.port.play("http://radio.example/live", 7, nullptr);
  r.run(2);
  ha::View v = r.ha.view();
  TEST_ASSERT_EQUAL(ha::State::Idle, v.state);
  TEST_ASSERT_TRUE(v.title.empty());
  TEST_ASSERT_FALSE(r.ha.live());
  r.ha.play(media());
  r.run(2);
  r.ha.leave();
  r.run(1);
  TEST_ASSERT_EQUAL(audio::State::Idle, r.ctl.snapshot().state);
  v = r.ha.view();
  TEST_ASSERT_EQUAL(ha::State::Idle, v.state);
  TEST_ASSERT_TRUE(v.host.empty());
  TEST_ASSERT_EQUAL_UINT32(2, v.mediaId);  // monotonic
  // the radio never sees HA media as a station
  radio::StationStore store(nullptr, "/x");
  radio::RadioPlayer player(store, &r.port);
  r.ha.play(media());
  r.run(2);
  TEST_ASSERT_EQUAL_UINT32(0, player.activeStation());
}

// ---- SourceManager ----

struct Ports {
  bool radioPlaying = false;
  int stops = 0, resumes = 0, haStops = 0;
  core::Route last;
  uint32_t appliedGen = 0;
  core::SourcePorts make(bool ha = true) {
    core::SourcePorts p;
    p.radioActive = [this] { return radioPlaying; };
    p.radioStop = [this] {
      ++stops;
      radioPlaying = false;
    };
    p.radioResume = [this] {
      ++resumes;
      radioPlaying = true;
    };
    p.route = [this](const core::Route& r) { last = r; };
    p.routeApplied = [this](uint32_t g) { return appliedGen >= g; };
    p.homeAssistant = ha;
    p.haStop = [this] { ++haStops; };
    return p;
  }
};

core::BtFacts bt(bool connected, uint32_t rate) {
  core::BtFacts f;
  f.linked = f.listed = f.usable = true;
  f.connected = connected;
  f.sampleRate = rate;
  f.connectionSeq = 1;
  return f;
}

void test_sources_listing_with_ha() {
  Ports p;
  core::SourceManager m(p.make());
  auto l = m.available(core::BtFacts{});
  TEST_ASSERT_EQUAL(2, l.size());
  TEST_ASSERT_EQUAL(core::Source::HomeAssistant, l[1]);
  l = m.available(bt(false, 0));
  TEST_ASSERT_EQUAL(3, l.size());
  TEST_ASSERT_EQUAL(core::Source::Bluetooth, l[1]);
  TEST_ASSERT_EQUAL(core::Source::HomeAssistant, l[2]);
  Ports q;
  core::SourceManager n(q.make(false));
  TEST_ASSERT_EQUAL(1, n.available(core::BtFacts{}).size());
  TEST_ASSERT_EQUAL(core::SelectResult::Unavailable, n.select(core::Source::HomeAssistant, core::BtFacts{}, 0));
  TEST_ASSERT_FALSE(core::sourceHasList(core::Source::HomeAssistant));
}

void test_radio_ha_radio() {
  Ports p;
  p.radioPlaying = true;
  core::SourceManager m(p.make());
  for (uint32_t t = 0; t < 500; t += 100) m.tick(core::BtFacts{}, t);
  TEST_ASSERT_EQUAL(core::Source::Radio, m.active());  // never by itself
  TEST_ASSERT_EQUAL(core::SelectResult::Changed, m.select(core::Source::HomeAssistant, core::BtFacts{}, 600));
  TEST_ASSERT_EQUAL(1, p.stops);
  TEST_ASSERT_FALSE(m.switching());  // no BT route: nothing to flush
  TEST_ASSERT_EQUAL(core::SelectResult::Unchanged, m.select(core::Source::HomeAssistant, core::BtFacts{}, 650));
  for (uint32_t t = 700; t < 5000; t += 100) m.tick(core::BtFacts{}, t);
  TEST_ASSERT_EQUAL(core::Source::HomeAssistant, m.active());  // no automatic return
  TEST_ASSERT_EQUAL(0, p.resumes);
  TEST_ASSERT_EQUAL(core::SelectResult::Changed, m.select(core::Source::Radio, core::BtFacts{}, 5000));
  TEST_ASSERT_EQUAL(1, p.haStops);
  TEST_ASSERT_EQUAL(1, p.resumes);  // it played before HA
  // the radio stopped before HA stays stopped
  p.radioPlaying = false;
  m.select(core::Source::HomeAssistant, core::BtFacts{}, 6000);
  m.select(core::Source::Radio, core::BtFacts{}, 7000);
  TEST_ASSERT_EQUAL(1, p.resumes);
  TEST_ASSERT_EQUAL(2, p.haStops);
}

void test_bt_ha_waits_for_flush() {
  Ports p;
  p.radioPlaying = true;
  core::SourceManager m(p.make());
  m.select(core::Source::Bluetooth, bt(true, 44100), 0);
  TEST_ASSERT_TRUE(p.last.on);
  TEST_ASSERT_EQUAL(core::SelectResult::Changed, m.select(core::Source::HomeAssistant, bt(true, 44100), 100));
  TEST_ASSERT_FALSE(p.last.on);
  TEST_ASSERT_TRUE(m.switching());  // HA media waits for the flush
  TEST_ASSERT_EQUAL(core::SelectResult::Busy, m.select(core::Source::Radio, bt(true, 44100), 110));
  m.tick(bt(true, 44100), 150);
  TEST_ASSERT_TRUE(m.switching());
  p.appliedGen = p.last.generation;
  m.tick(bt(true, 44100), 160);
  TEST_ASSERT_FALSE(m.switching());
  TEST_ASSERT_FALSE(p.last.on);  // the phone plays on, the route stays closed
  // HA -> BT: HA stops, the route opens again
  TEST_ASSERT_EQUAL(core::SelectResult::Changed, m.select(core::Source::Bluetooth, bt(true, 44100), 200));
  TEST_ASSERT_EQUAL(1, p.haStops);
  TEST_ASSERT_TRUE(p.last.on);
  // timeout instead of the flush confirmation
  m.select(core::Source::HomeAssistant, bt(true, 44100), 300);
  TEST_ASSERT_TRUE(m.switching());
  m.tick(bt(true, 44100), 300 + core::SourceManager::kRouteWaitMs);
  TEST_ASSERT_FALSE(m.switching());
  // back to the radio: it played before BT, so it resumes
  p.appliedGen = p.last.generation;
  m.select(core::Source::Radio, bt(true, 44100), 1000);
  m.tick(bt(true, 44100), 1010);
  TEST_ASSERT_EQUAL(1, p.resumes);
}

// ---- UI ----

void test_ui_player_texts() {
  ui::UiInput in;
  in.source = core::Source::HomeAssistant;
  in.haState = ui::HaUiState::Idle;
  TEST_ASSERT_EQUAL_STRING("Czeka na Home Assistant", ui::stateText(in).c_str());
  in.haState = ui::HaUiState::Playing;
  TEST_ASSERT_EQUAL_STRING("Gra", ui::stateText(in).c_str());
  in.haState = ui::HaUiState::Finished;
  TEST_ASSERT_EQUAL_STRING("Zakończono", ui::stateText(in).c_str());
  in.haState = ui::HaUiState::Error;
  in.audioError = audio::Error::HttpStatus;
  in.httpStatus = 404;
  TEST_ASSERT_EQUAL_STRING("Błąd: serwer odmówił (HTTP 404)", ui::stateText(in).c_str());
  TEST_ASSERT_EQUAL(ui::HaUiState::Finished, ui::haUiState(ha::State::Finished));
  TEST_ASSERT_EQUAL(ui::HaUiState::Connecting, ui::haUiState(ha::State::Connecting));
}

void test_ui_services_ha_input_and_playpause() {
  Rig r;
  Ports p;
  core::SourceManager m(p.make());
  ui::Services s;
  s.sources = &m;
  s.ha = &r.ha;
  ui::ServicePort port(s, [&r] { return r.ctl.snapshot(); });
  m.select(core::Source::HomeAssistant, core::BtFacts{}, 0);
  ui::UiInput in = ui::buildInput(s, r.ctl.snapshot(), ui::NetInfo{});
  TEST_ASSERT_EQUAL(ui::HaUiState::Idle, in.haState);
  TEST_ASSERT_EQUAL(3, static_cast<int>(in.sources.size()) + 1);  // radio, HA (no BT link)
  port.playPause();
  TEST_ASSERT_EQUAL_STRING("ha play no_media", port.last().c_str());
  ha::Media md = media();
  md.album = "Ogłoszenia";
  r.ha.play(md);
  r.run(2);
  in = ui::buildInput(s, r.ctl.snapshot(), ui::NetInfo{});
  TEST_ASSERT_EQUAL(ui::HaUiState::Playing, in.haState);
  TEST_ASSERT_EQUAL_STRING("Dzwonek", in.title.c_str());
  TEST_ASSERT_EQUAL_STRING("Ogłoszenia", in.album.c_str());
  port.playPause();
  TEST_ASSERT_EQUAL_STRING("ha stop accepted", port.last().c_str());
  r.run(1);
  TEST_ASSERT_EQUAL(audio::State::Idle, r.ctl.snapshot().state);
}

}  // namespace

int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(test_engine_media_ends_finished_without_retry);
  RUN_TEST(test_engine_media_short_file_and_failures);
  RUN_TEST(test_engine_media_network_wait_only_before_start);
  RUN_TEST(test_url_limits_stations_vs_media);
  RUN_TEST(test_check_media);
  RUN_TEST(test_ha_source_states);
  RUN_TEST(test_ha_source_replaced_session_and_leave);
  RUN_TEST(test_sources_listing_with_ha);
  RUN_TEST(test_radio_ha_radio);
  RUN_TEST(test_bt_ha_waits_for_flush);
  RUN_TEST(test_ui_player_texts);
  RUN_TEST(test_ui_services_ha_input_and_playpause);
  return UNITY_END();
}
