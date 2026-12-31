// Host test (VOX-GEN2-13, M4a): station selection and the M4a API contract.
//  - core::SelectionSession over a fake list: open/move without wrap, anchor rules, ids kept on
//    reorder, deleted item / other source closes, timeout from the last event with a fake clock,
//    0 = no timeout, sources without a list;
//  - RadioPlayer over the real Controller + Engine and a fake backend: next/previous/browse/
//    select never reach the audio queue (no ticket, no connect) in PLAY and in STOP; confirm:
//    another station in PLAY switches, any station in STOP starts, the live station is not
//    reloaded (same session, no connect); cancel and timeout keep the sound; resume / no_media;
//  - API (Router, real AuthService, memory FS, fake clock): playback actions and codes
//    (unsupported_for_source, unsupported_in_output_mode, no_media, no_selection), settings
//    GET/PATCH (public read, session + CSRF write, validation without writes), LINE status,
//    nothing changed on errors, no URLs in public JSON or logs.
#include <unity.h>

#include <cstring>
#include <string>
#include <vector>

#include "api/api_v2.h"
#include "app/mechanisms.h"
#include "audio/audio_control.h"
#include "audio/audio_engine.h"
#include "audio/level_control.h"
#include "auth/auth_service.h"
#include "board/board.h"
#include "config/settings_store.h"
#include "config/user_settings.h"
#include "core/selection_session.h"
#include "radio/radio_player.h"
#include "radio/station_store.h"
#include "support/memory_fs.h"
#include "support/pbkdf2_ref.h"

using namespace voxone;
using core::CloseReason;
using core::MoveResult;
using core::Source;

void setUp() {}
void tearDown() {}

namespace {

struct FakeList final : core::SelectableList {
  std::vector<uint32_t> ids;
  size_t size() const override { return ids.size(); }
  uint32_t idAt(size_t i) const override { return ids[i]; }
  int indexOf(uint32_t id) const override {
    for (size_t i = 0; i < ids.size(); ++i) {
      if (ids[i] == id) return static_cast<int>(i);
    }
    return -1;
  }
};

const char* mv(MoveResult r) { return core::moveResultId(r); }

struct FakeBackend : audio::AudioBackend {
  audio::BackendStatus st;
  int connects = 0;
  int stops = 0;
  int lastVolume = -1;
  std::string lastUrl;
  bool connect(const char* url) override {
    ++connects;
    lastUrl = url;
    st.running = true;
    return true;
  }
  void stop() override {
    ++stops;
    st.running = false;
  }
  void setVolume(uint8_t p) override { lastVolume = p; }
  void status(audio::BackendStatus& out) override { out = st; }
  void decode() {
    if (!st.running) return;
    st.pcmFrames += 1152;
    std::strcpy(st.codec, "MP3");
  }
};

struct AudioRig {
  FakeBackend be;
  audio::Engine engine{be, audio::WatchdogConfig{}, [] { return true; }, [](const char*) {}};
  audio::Controller ctl{engine};
  radio::ControllerPort port{ctl};
  uint32_t t = 0;
  void step() {
    t += 50;
    ctl.step(t, false);
    be.decode();
    ctl.step(t, true);
  }
  audio::Snapshot snap() { return ctl.snapshot(); }
};

struct PlayerRig {
  test::MemoryFs fs;
  radio::StationStore store{&fs, "/voxone"};
  AudioRig a;
  radio::RadioPlayer player{store, &a.port};
  uint32_t ids[5] = {};
  uint32_t now = 1000;
  static constexpr uint32_t kTimeout = 10000;
  PlayerRig() {
    store.load();
    const char* urls[5] = {"http://s1.example/a.mp3", "http://s2.example/b.mp3", "http://s3.example/c.mp3",
                           "http://s4.example/d.mp3", "http://s5.example/e.mp3"};
    for (int i = 0; i < 5; ++i) ids[i] = store.add("S" + std::to_string(i + 1), urls[i]).id;
  }
  radio::SelectOutcome next() { return player.move(Source::Radio, 1, now, kTimeout); }
  radio::SelectOutcome prev() { return player.move(Source::Radio, -1, now, kTimeout); }
  radio::PlayOutcome confirm() { return player.confirm(Source::Radio, now, kTimeout); }
  radio::SelectionView sel() { return player.selection(Source::Radio, now, kTimeout); }
  void playAndSettle(uint32_t id) {
    TEST_ASSERT_EQUAL_STRING("accepted", radio::playStatusId(player.play(id).status));
    a.step();
    a.step();
    TEST_ASSERT_EQUAL_STRING("playing", audio::stateId(a.snap().state));
  }
};

}  // namespace

// ---------------------------------------------------------------- SelectionSession

void test_session_moves_without_wrap() {
  FakeList l;
  l.ids = {11, 12, 13, 14, 15};
  core::SelectionSession s;
  TEST_ASSERT_FALSE(s.isOpen());
  // Closed + next with anchor 13 (playing 3/5): open on 14 (UX-PLY-002).
  TEST_ASSERT_EQUAL_STRING("moved", mv(s.move(l, Source::Radio, 1, 13, 0)));
  TEST_ASSERT_EQUAL_UINT32(14, s.highlighted());
  TEST_ASSERT_EQUAL_STRING("moved", mv(s.move(l, Source::Radio, 1, 13, 1)));
  TEST_ASSERT_EQUAL_UINT32(15, s.highlighted());
  TEST_ASSERT_EQUAL_STRING("at_edge", mv(s.move(l, Source::Radio, 1, 13, 2)));  // no wrap
  TEST_ASSERT_EQUAL_UINT32(15, s.highlighted());
  for (int i = 0; i < 4; ++i) s.move(l, Source::Radio, -1, 13, 3);
  TEST_ASSERT_EQUAL_UINT32(11, s.highlighted());
  TEST_ASSERT_EQUAL_STRING("at_edge", mv(s.move(l, Source::Radio, -1, 13, 4)));
  TEST_ASSERT_EQUAL_UINT32(11, s.highlighted());
  TEST_ASSERT_EQUAL_UINT32(1, s.opened());
  // Closed on the last item: next opens on the last (5/5 stays 5/5), a change of state.
  s.close(CloseReason::Cancelled);
  TEST_ASSERT_EQUAL_STRING("moved", mv(s.move(l, Source::Radio, 1, 15, 5)));
  TEST_ASSERT_EQUAL_UINT32(15, s.highlighted());
  s.close(CloseReason::Cancelled);
  TEST_ASSERT_EQUAL_STRING("moved", mv(s.move(l, Source::Radio, -1, 11, 5)));
  TEST_ASSERT_EQUAL_UINT32(11, s.highlighted());
  // No anchor: the first item in both directions.
  s.close(CloseReason::Cancelled);
  s.move(l, Source::Radio, -1, 0, 6);
  TEST_ASSERT_EQUAL_UINT32(11, s.highlighted());
  s.close(CloseReason::Cancelled);
  s.move(l, Source::Radio, 1, 99, 6);
  TEST_ASSERT_EQUAL_UINT32(11, s.highlighted());
  // open: on the anchor, without moving; a second open keeps the highlight.
  s.close(CloseReason::Cancelled);
  TEST_ASSERT_EQUAL_STRING("moved", mv(s.open(l, Source::Radio, 13, 7)));
  TEST_ASSERT_EQUAL_UINT32(13, s.highlighted());
  s.move(l, Source::Radio, 1, 13, 7);
  TEST_ASSERT_EQUAL_STRING("at_edge", mv(s.open(l, Source::Radio, 13, 8)));
  TEST_ASSERT_EQUAL_UINT32(14, s.highlighted());
  // select: a specific id; unknown id changes nothing.
  TEST_ASSERT_TRUE(s.select(l, Source::Radio, 12, 9));
  TEST_ASSERT_FALSE(s.select(l, Source::Radio, 99, 9));
  TEST_ASSERT_EQUAL_UINT32(12, s.highlighted());
  // Single item and empty list.
  FakeList one;
  one.ids = {7};
  core::SelectionSession o;
  TEST_ASSERT_EQUAL_STRING("moved", mv(o.move(one, Source::Radio, 1, 7, 0)));
  TEST_ASSERT_EQUAL_STRING("at_edge", mv(o.move(one, Source::Radio, 1, 7, 0)));
  TEST_ASSERT_EQUAL_STRING("at_edge", mv(o.move(one, Source::Radio, -1, 7, 0)));
  FakeList empty;
  core::SelectionSession e;
  TEST_ASSERT_EQUAL_STRING("empty", mv(e.move(empty, Source::Radio, 1, 0, 0)));
  TEST_ASSERT_EQUAL_STRING("empty", mv(e.open(empty, Source::Radio, 0, 0)));
  TEST_ASSERT_FALSE(e.isOpen());
}

void test_session_sources_list_changes_and_timeout() {
  FakeList l;
  l.ids = {1, 2, 3};
  // Sources without a list never open a session (UX-LST-006, UXD-034).
  for (Source src : {Source::Bluetooth, Source::HomeAssistant, Source::None}) {
    core::SelectionSession s;
    TEST_ASSERT_FALSE(core::sourceHasList(src));
    TEST_ASSERT_EQUAL_STRING("unsupported", mv(s.move(l, src, 1, 1, 0)));
    TEST_ASSERT_EQUAL_STRING("unsupported", mv(s.open(l, src, 1, 0)));
    TEST_ASSERT_FALSE(s.select(l, src, 1, 0));
    TEST_ASSERT_FALSE(s.isOpen());
  }
  TEST_ASSERT_TRUE(core::sourceHasList(Source::Radio));
  // Another active source closes a radio session: never a pending choice for a silent source.
  core::SelectionSession s;
  s.move(l, Source::Radio, 1, 1, 0);
  TEST_ASSERT_FALSE(s.refresh(l, Source::Bluetooth, 1, 10000));
  TEST_ASSERT_EQUAL_STRING("source_changed", core::closeReasonId(s.lastClose()));
  // Reorder keeps the highlighted id; deleting it closes the session.
  s.move(l, Source::Radio, 1, 1, 0);
  TEST_ASSERT_EQUAL_UINT32(2, s.highlighted());
  l.ids = {2, 3, 1};
  TEST_ASSERT_TRUE(s.refresh(l, Source::Radio, 1, 10000));
  TEST_ASSERT_EQUAL_UINT32(2, s.highlighted());
  s.move(l, Source::Radio, 1, 1, 1);
  TEST_ASSERT_EQUAL_UINT32(3, s.highlighted());  // follows the new order
  l.ids = {2, 1};
  TEST_ASSERT_FALSE(s.refresh(l, Source::Radio, 2, 10000));
  TEST_ASSERT_EQUAL_STRING("list_changed", core::closeReasonId(s.lastClose()));
  // Timeout from the last user event; an event at 9 s restarts it (UX-TMO-002).
  l.ids = {1, 2, 3};
  core::SelectionSession t;
  t.move(l, Source::Radio, 1, 1, 1000);
  TEST_ASSERT_EQUAL_UINT32(10000, t.leftMs(1000, 10000));
  TEST_ASSERT_TRUE(t.refresh(l, Source::Radio, 10000, 10000));  // 9 s
  t.move(l, Source::Radio, 1, 1, 10000);
  TEST_ASSERT_TRUE(t.refresh(l, Source::Radio, 19999, 10000));
  TEST_ASSERT_EQUAL_UINT32(1, t.leftMs(19999, 10000));
  TEST_ASSERT_FALSE(t.refresh(l, Source::Radio, 20000, 10000));
  TEST_ASSERT_EQUAL_STRING("timeout", core::closeReasonId(t.lastClose()));
  TEST_ASSERT_EQUAL_UINT32(0, t.highlighted());
  // 0 = no automatic return; clock wrap-around is handled.
  core::SelectionSession z;
  z.move(l, Source::Radio, 1, 1, 0xFFFFF000u);
  TEST_ASSERT_TRUE(z.refresh(l, Source::Radio, 0xFFFFF000u + 3600000u, 0));
  TEST_ASSERT_EQUAL_UINT32(0, z.leftMs(5, 0));
  TEST_ASSERT_TRUE(z.refresh(l, Source::Radio, 0x00000F00u, 10000));  // 0x1F00 ms after the event
  TEST_ASSERT_FALSE(z.refresh(l, Source::Radio, 0x00002000u, 10000));
  // A tick stamped before the last event (the main loop's time, the event from another task or
  // later in the same round; HIL 2.0.6) is not "10 s later": nothing elapsed yet.
  core::SelectionSession st;
  st.move(l, Source::Radio, 1, 1, 5000);
  TEST_ASSERT_TRUE(st.refresh(l, Source::Radio, 4950, 10000));
  TEST_ASSERT_EQUAL_UINT32(10000, st.leftMs(4950, 10000));
  TEST_ASSERT_TRUE(st.refresh(l, Source::Radio, 14999, 10000));
  TEST_ASSERT_FALSE(st.refresh(l, Source::Radio, 15000, 10000));
  TEST_ASSERT_EQUAL_STRING("timeout", core::closeReasonId(st.lastClose()));
}

// ---------------------------------------------------------------- RadioPlayer selection

void test_next_previous_never_touch_audio_in_play_and_stop() {
  PlayerRig r;
  r.playAndSettle(r.ids[1]);  // S2 plays
  const audio::Snapshot before = r.a.snap();
  const int connects = r.a.be.connects;
  // next: the highlight shows S3, S2 keeps playing (UX-LST-006 test).
  radio::SelectOutcome n = r.next();
  TEST_ASSERT_EQUAL_STRING("moved", radio::selectStatusId(n.status));
  TEST_ASSERT_EQUAL_UINT32(r.ids[2], n.selection.stationId);
  TEST_ASSERT_EQUAL(2, n.selection.index);
  TEST_ASSERT_EQUAL_UINT32(5, n.selection.count);
  for (int i = 0; i < 6; ++i) r.next();  // runs into the end, no wrap
  TEST_ASSERT_EQUAL_UINT32(r.ids[4], r.sel().stationId);
  TEST_ASSERT_EQUAL_STRING("at_edge", radio::selectStatusId(r.next().status));
  for (int i = 0; i < 9; ++i) r.prev();
  TEST_ASSERT_EQUAL_UINT32(r.ids[0], r.sel().stationId);
  TEST_ASSERT_EQUAL_STRING("at_edge", radio::selectStatusId(r.prev().status));
  r.player.browse(Source::Radio, r.now, PlayerRig::kTimeout);
  r.player.select(Source::Radio, r.ids[3], r.now, PlayerRig::kTimeout);
  for (int i = 0; i < 5; ++i) r.a.step();
  // Nothing reached the audio queue: no ticket, no connect, same session, same station.
  const audio::Snapshot after = r.a.snap();
  TEST_ASSERT_EQUAL_UINT32(before.requestsAccepted, after.requestsAccepted);
  TEST_ASSERT_EQUAL(connects, r.a.be.connects);
  TEST_ASSERT_EQUAL_UINT32(before.session, after.session);
  TEST_ASSERT_EQUAL_UINT32(r.ids[1], after.sourceTag);
  TEST_ASSERT_EQUAL_STRING("playing", audio::stateId(after.state));
  // In STOP the same: moving never starts anything.
  TEST_ASSERT_EQUAL_STRING("accepted", radio::playStatusId(r.player.stop().status));
  r.a.step();
  const uint32_t acceptedStop = r.a.snap().requestsAccepted;
  for (int i = 0; i < 3; ++i) r.prev();
  for (int i = 0; i < 2; ++i) r.next();
  r.a.step();
  TEST_ASSERT_EQUAL_UINT32(acceptedStop, r.a.snap().requestsAccepted);
  TEST_ASSERT_EQUAL_STRING("idle", audio::stateId(r.a.snap().state));
  TEST_ASSERT_EQUAL(connects, r.a.be.connects);
}

void test_confirm_switches_starts_or_keeps() {
  // Another station while playing: switches and plays it.
  PlayerRig r;
  r.playAndSettle(r.ids[1]);
  r.next();
  const radio::PlayOutcome c = r.confirm();
  TEST_ASSERT_EQUAL_STRING("accepted", radio::playStatusId(c.status));
  TEST_ASSERT_TRUE(c.ticket != 0);
  TEST_ASSERT_EQUAL_UINT32(r.ids[2], c.stationId);
  TEST_ASSERT_FALSE(r.sel().open);
  TEST_ASSERT_EQUAL_STRING("confirmed", core::closeReasonId(r.sel().lastClose));
  r.a.step();
  TEST_ASSERT_TRUE(r.a.snap().requestsApplied >= c.ticket);
  TEST_ASSERT_EQUAL_UINT32(r.ids[2], r.a.snap().sourceTag);
  TEST_ASSERT_EQUAL(2, r.a.be.connects);
  // The station that is playing: no reload, no new session or connection (UX-LST-004).
  const uint32_t session = r.a.snap().session;
  r.next();
  r.prev();  // back on S3, which plays
  const radio::PlayOutcome same = r.confirm();
  TEST_ASSERT_EQUAL_STRING("unchanged", radio::playStatusId(same.status));
  TEST_ASSERT_EQUAL_UINT32(0, same.ticket);
  TEST_ASSERT_FALSE(r.sel().open);
  for (int i = 0; i < 3; ++i) r.a.step();
  TEST_ASSERT_EQUAL_UINT32(session, r.a.snap().session);
  TEST_ASSERT_EQUAL(2, r.a.be.connects);
  // STOP, then confirm of any station (also the one played last) starts it.
  r.player.stop();
  r.a.step();
  r.player.browse(Source::Radio, r.now, PlayerRig::kTimeout);  // anchor: S3 played last
  TEST_ASSERT_EQUAL_UINT32(r.ids[2], r.sel().stationId);
  const radio::PlayOutcome start = r.confirm();
  TEST_ASSERT_EQUAL_STRING("accepted", radio::playStatusId(start.status));
  r.a.step();
  TEST_ASSERT_EQUAL(3, r.a.be.connects);
  TEST_ASSERT_EQUAL_UINT32(r.ids[2], r.a.snap().sourceTag);
  // Without an open selection there is nothing to confirm.
  TEST_ASSERT_EQUAL_STRING("no_selection", radio::playStatusId(r.confirm().status));
  // Busy queue: confirm changes nothing and the selection stays open.
  r.next();
  for (int i = 0; i < 4; ++i) r.a.ctl.requestStop();
  TEST_ASSERT_EQUAL_STRING("busy", radio::playStatusId(r.confirm().status));
  TEST_ASSERT_TRUE(r.sel().open);
}

void test_cancel_timeout_and_play_close_the_selection() {
  PlayerRig r;
  r.playAndSettle(r.ids[0]);
  const uint32_t accepted = r.a.snap().requestsAccepted;
  r.next();
  r.next();
  TEST_ASSERT_EQUAL_STRING("cancelled",
                           radio::selectStatusId(r.player.cancel(Source::Radio, r.now, PlayerRig::kTimeout).status));
  TEST_ASSERT_EQUAL_STRING("unchanged",
                           radio::selectStatusId(r.player.cancel(Source::Radio, r.now, PlayerRig::kTimeout).status));
  TEST_ASSERT_FALSE(r.sel().open);
  core::CloseReason first = CloseReason::None;
  TEST_ASSERT_TRUE(r.player.tick(Source::Radio, r.now, PlayerRig::kTimeout, &first));  // reports the cancel once
  TEST_ASSERT_EQUAL_STRING("cancelled", core::closeReasonId(first));
  TEST_ASSERT_FALSE(r.player.tick(Source::Radio, r.now, PlayerRig::kTimeout));
  // Timeout ("Czas powrotu"): from the last move; the sound is unchanged.
  r.next();
  r.now += 9000;
  r.next();  // restarts the count
  r.now += 9999;
  TEST_ASSERT_FALSE(r.player.tick(Source::Radio, r.now, PlayerRig::kTimeout));
  TEST_ASSERT_TRUE(r.sel().open);
  r.now += 1;
  TEST_ASSERT_FALSE(r.sel().open);  // a reader sees the timeout first ...
  core::CloseReason why = CloseReason::None;
  TEST_ASSERT_TRUE(r.player.tick(Source::Radio, r.now, PlayerRig::kTimeout, &why));  // ... the tick still reports it
  TEST_ASSERT_EQUAL_STRING("timeout", core::closeReasonId(why));
  r.a.step();
  TEST_ASSERT_EQUAL_UINT32(accepted, r.a.snap().requestsAccepted);
  TEST_ASSERT_EQUAL_UINT32(r.ids[0], r.a.snap().sourceTag);
  // 0 = no automatic return.
  r.next();
  r.now += 3600000;
  TEST_ASSERT_FALSE(r.player.tick(Source::Radio, r.now, 0));
  TEST_ASSERT_TRUE(r.player.selection(Source::Radio, r.now, 0).open);
  // An explicit play of a station is a choice: it closes the selection.
  r.player.play(r.ids[4]);
  TEST_ASSERT_FALSE(r.sel().open);
  // Stop keeps an open selection (confirm afterwards starts the highlight).
  r.a.step();
  r.prev();
  r.player.stop();
  TEST_ASSERT_TRUE(r.sel().open);
  // Deleting the highlighted station closes the selection.
  const uint32_t h = r.sel().stationId;
  r.a.step();
  r.store.remove(h);
  TEST_ASSERT_FALSE(r.sel().open);
  TEST_ASSERT_EQUAL_STRING("list_changed", core::closeReasonId(r.sel().lastClose));
  // Another source: list actions are refused, an open selection is closed.
  r.next();
  TEST_ASSERT_EQUAL_STRING("unsupported_for_source",
                           radio::selectStatusId(r.player.move(Source::Bluetooth, 1, r.now, PlayerRig::kTimeout).status));
  TEST_ASSERT_FALSE(r.player.selection(Source::Bluetooth, r.now, PlayerRig::kTimeout).open);
  TEST_ASSERT_EQUAL_STRING("unsupported_for_source",
                           radio::playStatusId(r.player.confirm(Source::HomeAssistant, r.now, PlayerRig::kTimeout).status));
}

void test_resume_and_no_media() {
  PlayerRig r;
  // Cold start: nothing to resume (UXD-039, UXD-059).
  TEST_ASSERT_EQUAL_STRING("no_media", radio::playStatusId(r.player.resume().status));
  r.a.step();
  TEST_ASSERT_EQUAL(0, r.a.be.connects);
  TEST_ASSERT_EQUAL_UINT32(0, r.a.snap().requestsAccepted);
  // Moving the selection does not choose a station to resume.
  r.next();
  TEST_ASSERT_EQUAL_STRING("no_media", radio::playStatusId(r.player.resume().status));
  r.player.cancel(Source::Radio, r.now, PlayerRig::kTimeout);
  r.playAndSettle(r.ids[3]);
  TEST_ASSERT_EQUAL_STRING("unchanged", radio::playStatusId(r.player.resume().status));  // already live
  r.player.stop();
  r.a.step();
  const radio::PlayOutcome o = r.player.resume();  // PLAY after STOP: a new LIVE session
  TEST_ASSERT_EQUAL_STRING("accepted", radio::playStatusId(o.status));
  TEST_ASSERT_EQUAL_UINT32(r.ids[3], o.stationId);
  r.a.step();
  TEST_ASSERT_EQUAL_UINT32(2, r.a.snap().session);
  r.player.stop();
  r.a.step();
  r.store.remove(r.ids[3]);
  TEST_ASSERT_EQUAL_STRING("no_media", radio::playStatusId(r.player.resume().status));
  // No audio service.
  test::MemoryFs fs;
  radio::StationStore st(&fs, "/voxone");
  radio::RadioPlayer none(st, nullptr);
  TEST_ASSERT_EQUAL_STRING("audio_unavailable",
                           radio::selectStatusId(none.move(Source::Radio, 1, 0, 1000).status));
  TEST_ASSERT_EQUAL_STRING("audio_unavailable", radio::playStatusId(none.confirm(Source::Radio, 0, 1000).status));
  TEST_ASSERT_EQUAL_STRING("audio_unavailable", radio::playStatusId(none.resume().status));
}

// ---------------------------------------------------------------- API

namespace {

struct ApiRig {
  const BoardDescriptor& board = voxone::board();
  config::BuildContext ctx{config::catalog(), builtMechanisms(), {board.fitted, board.fittedCount}};
  test::MemoryFs fs;
  config::SettingsStore settings{ctx, &fs, "/voxone"};
  api::ServiceStates services{"ready", "ready", "absent", "absent"};
  uint32_t now = 1000;
  uint8_t seed = 1;
  auth::AuthService auth{&fs,
                         "/voxone",
                         test::pbkdf2Sha256,
                         [this](uint8_t* p, size_t n) {
                           for (size_t i = 0; i < n; ++i) p[i] = static_cast<uint8_t>(seed++ * 167u + 13u);
                         },
                         [] {
                           auth::AuthConfig c;
                           c.iterations = auth::kMinIterations;
                           c.sessions.capacity = 4;
                           return c;
                         }()};
  radio::StationStore stations{&fs, "/voxone"};
  AudioRig a;
  radio::RadioPlayer player{stations, &a.port};
  config::UserSettingsStore user{&fs, "/voxone"};
  audio::ControllerLevelPort levelPort{a.ctl};
  audio::LevelControl levels{user, &levelPort};
  Source source = Source::Radio;
  std::vector<std::string> events;
  api::Sources src{ctx,
                   settings,
                   board.name,
                   services,
                   [] { return api::SystemInfo{}; },
                   [](const std::string&, api::Asset&) { return false; },
                   [this] { return a.snap(); },
                   &auth,
                   [this] { return now; },
                   [this](const std::string& l) { events.push_back(l); },
                   &stations,
                   &player,
                   &levels,
                   [this] { return source; }};
  api::Router router{src};
  std::string sid, csrf;

  ApiRig() {
    settings.load();
    auth.begin();
    stations.load();
    user.load();
    levels.begin(now, false);
    a.engine.setVolume(levels.view().output);
    a.step();
    auth.issueSetupCode(now);
    TEST_ASSERT_TRUE(auth.setup(auth.setupCodeDisplay(now), "a long test passphrase", 7, now).status ==
                     auth::AuthStatus::Ok);
    sid = auth.login("a long test passphrase", 7, now).sessionId;
    csrf = auth.view(sid, now).csrf;
  }

  api::Response call(const char* method, const std::string& path, const std::string& body = std::string(),
                     const std::string* cookieSid = nullptr, const std::string* csrfTok = nullptr,
                     const char* origin = nullptr) {
    net::HttpRequest q;
    q.method = method;
    q.path = path;
    q.headers.emplace_back("host", "192.0.2.1");
    if (!body.empty()) q.headers.emplace_back("content-type", "application/json");
    if (origin != nullptr) q.headers.emplace_back("origin", origin);
    if (cookieSid != nullptr) q.headers.emplace_back("cookie", "vx_session=" + *cookieSid);
    if (csrfTok != nullptr) q.headers.emplace_back("x-csrf-token", *csrfTok);
    q.hasContentLength = !body.empty();
    q.contentLength = body.size();
    api::Response e;
    size_t maxBody = 0;
    if (!router.accept(q, e, maxBody)) return e;
    TEST_ASSERT_TRUE(body.size() <= maxBody);
    q.body = body;
    return router.handle(q);
  }
  api::Response admin(const char* method, const std::string& path, const std::string& body = std::string()) {
    return call(method, path, body, &sid, &csrf);
  }
  api::Response pb(const std::string& body) { return admin("POST", "/api/v2/playback", body); }
  api::Response settingsPatch(const std::string& body) { return admin("PATCH", "/api/v2/settings", body); }
  void addStations(int n) {
    for (int i = 1; i <= n; ++i) {
      const std::string body = "{\"name\":\"Stacja " + std::to_string(i) + "\",\"url\":\"http://s" + std::to_string(i) +
                               ".example/live?token=t0p" + std::to_string(i) + "\"}";
      TEST_ASSERT_EQUAL(201, admin("POST", "/api/v2/stations", body).status);
    }
  }
};

std::string code(const api::Response& r) {
  const size_t at = r.body.find("\"code\":\"");
  if (at == std::string::npos) return {};
  return r.body.substr(at + 8, r.body.find('"', at + 8) - at - 8);
}

bool has(const api::Response& r, const std::string& s) { return r.body.find(s) != std::string::npos; }

}  // namespace

void test_api_selection_contract() {
  ApiRig r;
  TEST_ASSERT_EQUAL_STRING("no_stations", code(r.pb("{\"action\":\"next\"}")).c_str());
  r.addStations(3);
  TEST_ASSERT_EQUAL(202, r.pb("{\"action\":\"play\",\"stationId\":2}").status);
  r.a.step();
  r.a.step();
  const uint32_t accepted = r.a.snap().requestsAccepted;
  const int connects = r.a.be.connects;
  // next: 200, result moved, no ticket, the highlight is station 3, station 2 plays.
  const api::Response n = r.pb("{\"action\":\"next\"}");
  TEST_ASSERT_EQUAL(200, n.status);
  TEST_ASSERT_TRUE(has(n, "\"result\":\"moved\",\"action\":\"next\",\"ticket\":null"));
  TEST_ASSERT_TRUE(has(n, "\"selection\":{\"open\":true,\"source\":\"radio\",\"stationId\":3,\"stationName\":\"Stacja 3\",\"index\":2,\"count\":3,\"timeoutS\":10"));
  const api::Response edge = r.pb("{\"action\":\"next\"}");  // last: nothing changes
  TEST_ASSERT_EQUAL(200, edge.status);
  TEST_ASSERT_TRUE(has(edge, "\"result\":\"unchanged\""));
  TEST_ASSERT_EQUAL(200, r.pb("{\"action\":\"previous\"}").status);
  TEST_ASSERT_EQUAL(200, r.pb("{\"action\":\"browse\"}").status);
  TEST_ASSERT_EQUAL(200, r.pb("{\"action\":\"select\",\"stationId\":1}").status);
  TEST_ASSERT_EQUAL_STRING("station_not_found", code(r.pb("{\"action\":\"select\",\"stationId\":9}")).c_str());
  r.a.step();
  TEST_ASSERT_EQUAL_UINT32(accepted, r.a.snap().requestsAccepted);
  TEST_ASSERT_EQUAL(connects, r.a.be.connects);
  // The public audio state shows the playing station and the pending selection separately.
  const api::Response au = r.call("GET", "/api/v2/audio");
  TEST_ASSERT_TRUE(has(au, "\"radio\":{\"stationId\":2,\"stationName\":\"Stacja 2\",\"temporary\":false}"));
  TEST_ASSERT_TRUE(has(au, "\"selection\":{\"open\":true,\"source\":\"radio\",\"stationId\":1"));
  TEST_ASSERT_TRUE(has(au, "\"activeSource\":\"radio\",\"lastStationId\":2"));
  // confirm: station 1 plays (202 + ticket); the selection is closed.
  const api::Response c = r.pb("{\"action\":\"confirm\"}");
  TEST_ASSERT_EQUAL(202, c.status);
  TEST_ASSERT_TRUE(has(c, "\"result\":\"accepted\",\"action\":\"confirm\",\"ticket\":"));
  TEST_ASSERT_TRUE(has(c, "\"station\":{\"id\":1,\"name\":\"Stacja 1\"}"));
  TEST_ASSERT_TRUE(has(c, "\"selection\":{\"open\":false"));
  r.a.step();
  TEST_ASSERT_EQUAL_UINT32(1, r.a.snap().sourceTag);
  // Confirm of the live station: 200 unchanged, no new session.
  const uint32_t session = r.a.snap().session;
  r.pb("{\"action\":\"browse\"}");
  const api::Response same = r.pb("{\"action\":\"confirm\"}");
  TEST_ASSERT_EQUAL(200, same.status);
  TEST_ASSERT_TRUE(has(same, "\"result\":\"unchanged\",\"action\":\"confirm\",\"ticket\":null"));
  r.a.step();
  TEST_ASSERT_EQUAL_UINT32(session, r.a.snap().session);
  TEST_ASSERT_EQUAL_STRING("no_selection", code(r.pb("{\"action\":\"confirm\"}")).c_str());
  TEST_ASSERT_EQUAL(409, r.pb("{\"action\":\"confirm\"}").status);
  // cancel.
  r.pb("{\"action\":\"next\"}");
  const api::Response cancel = r.pb("{\"action\":\"cancel\"}");
  TEST_ASSERT_TRUE(has(cancel, "\"result\":\"cancelled\""));
  TEST_ASSERT_TRUE(has(r.pb("{\"action\":\"cancel\"}"), "\"result\":\"unchanged\""));
  // Timeout through the API clock and the settings: 0 disables it.
  r.pb("{\"action\":\"next\"}");
  r.now += 10000;
  TEST_ASSERT_TRUE(has(r.call("GET", "/api/v2/audio"), "\"selection\":{\"open\":false"));
  TEST_ASSERT_EQUAL(200, r.settingsPatch("{\"returnTimeoutS\":0}").status);
  r.pb("{\"action\":\"next\"}");
  r.now += 600000;
  TEST_ASSERT_TRUE(has(r.call("GET", "/api/v2/audio"), "\"selection\":{\"open\":true"));
  // PLAY without a station resumes the last one; stop; play resumes (new session).
  TEST_ASSERT_EQUAL(202, r.pb("{\"action\":\"stop\"}").status);
  r.a.step();
  const api::Response resume = r.pb("{\"action\":\"play\"}");
  TEST_ASSERT_EQUAL(202, resume.status);
  TEST_ASSERT_TRUE(has(resume, "\"station\":{\"id\":1"));
  // Source without a list: 409 unsupported_for_source and nothing changes.
  r.a.step();
  const uint32_t acc = r.a.snap().requestsAccepted;
  r.source = Source::Bluetooth;
  for (const char* a : {"next", "previous", "browse", "confirm", "cancel"}) {
    const api::Response e = r.pb(std::string("{\"action\":\"") + a + "\"}");
    TEST_ASSERT_EQUAL_MESSAGE(409, e.status, a);
    TEST_ASSERT_EQUAL_STRING_MESSAGE("unsupported_for_source", code(e).c_str(), a);
    TEST_ASSERT_TRUE(has(e, "\"reason\":\"bluetooth\""));
  }
  r.source = Source::HomeAssistant;
  TEST_ASSERT_EQUAL_STRING("unsupported_for_source", code(r.pb("{\"action\":\"select\",\"stationId\":1}")).c_str());
  r.a.step();
  TEST_ASSERT_EQUAL_UINT32(acc, r.a.snap().requestsAccepted);
  // Logs: ids and results only.
  std::string log;
  for (const auto& l : r.events) log += l + "\n";
  TEST_ASSERT_TRUE(log.find("RADIO playback action=next result=moved selection=3") != std::string::npos);
  TEST_ASSERT_TRUE(log.find("RADIO playback action=next result=unsupported_for_source source=bluetooth") !=
                   std::string::npos);
  for (const char* secret : {"http", "example", "token", "t0p", "Stacja"}) {
    TEST_ASSERT_TRUE_MESSAGE(log.find(secret) == std::string::npos, secret);
  }
  // Public JSON: station names yes, URLs and their tokens never.
  for (const char* secret : {"http://", "example", "token", "t0p"}) {
    TEST_ASSERT_TRUE_MESSAGE(au.body.find(secret) == std::string::npos, secret);
    TEST_ASSERT_TRUE_MESSAGE(n.body.find(secret) == std::string::npos, secret);
    TEST_ASSERT_TRUE_MESSAGE(c.body.find(secret) == std::string::npos, secret);
  }
}

void test_api_no_media_after_cold_start() {
  ApiRig r;
  r.addStations(2);
  const api::Response e = r.pb("{\"action\":\"play\"}");
  TEST_ASSERT_EQUAL(409, e.status);
  TEST_ASSERT_EQUAL_STRING("no_media", code(e).c_str());
  r.a.step();
  TEST_ASSERT_EQUAL(0, r.a.be.connects);
  TEST_ASSERT_TRUE(has(r.call("GET", "/api/v2/audio"), "\"lastStationId\":null"));
}

void test_api_volume_mute_and_line() {
  ApiRig r;
  r.addStations(1);
  // Public status: the level object (default local 25 % of 75 = 19).
  const api::Response a0 = r.call("GET", "/api/v2/audio");
  TEST_ASSERT_TRUE(has(a0, "\"volume\":19,"));
  TEST_ASSERT_TRUE(has(a0, "\"level\":{\"outputMode\":\"local\",\"volume\":25,\"muted\":false,\"maxVolume\":75,\"output\":19,"
                           "\"volumeAdjustable\":true,\"muteAvailable\":true,\"encoderMode\":\"volume\","
                           "\"encoderModeEffective\":\"volume\",\"transition\":false}"));
  const api::Response v = r.pb("{\"action\":\"volume\",\"volume\":100}");
  TEST_ASSERT_EQUAL(202, v.status);
  TEST_ASSERT_TRUE(has(v, "\"result\":\"accepted\",\"action\":\"volume\",\"ticket\":"));
  TEST_ASSERT_TRUE(has(v, "\"volume\":100,\"muted\":false,\"maxVolume\":75,\"output\":75"));
  r.a.step();
  TEST_ASSERT_EQUAL(75, r.a.snap().volume);  // the limit holds for the API
  TEST_ASSERT_EQUAL(75, r.a.be.lastVolume);
  TEST_ASSERT_EQUAL(200, r.pb("{\"action\":\"volume\",\"volume\":100}").status);  // unchanged
  for (const char* b : {"{\"action\":\"volume\",\"volume\":101}", "{\"action\":\"volume\",\"volume\":-3}"}) {
    TEST_ASSERT_EQUAL_STRING("invalid_volume", code(r.pb(b)).c_str());
  }
  TEST_ASSERT_EQUAL_STRING("invalid_request", code(r.pb("{\"action\":\"mute\"}")).c_str());
  TEST_ASSERT_EQUAL_STRING("invalid_request", code(r.pb("{\"action\":\"mute\",\"muted\":1}")).c_str());
  TEST_ASSERT_EQUAL(202, r.pb("{\"action\":\"mute\",\"muted\":true}").status);
  r.a.step();
  TEST_ASSERT_EQUAL(0, r.a.snap().volume);
  TEST_ASSERT_EQUAL(202, r.pb("{\"action\":\"volume\",\"volume\":40}").status);  // MUTE stays
  r.a.step();
  TEST_ASSERT_EQUAL(0, r.a.snap().volume);
  TEST_ASSERT_TRUE(has(r.call("GET", "/api/v2/audio"), "\"volume\":40,\"muted\":true"));
  // Lowering maxVolume through settings lowers the output at once.
  r.pb("{\"action\":\"mute\",\"muted\":false}");
  r.a.step();
  TEST_ASSERT_EQUAL(30, r.a.snap().volume);
  const api::Response low = r.settingsPatch("{\"maxVolume\":50}");
  TEST_ASSERT_EQUAL(200, low.status);
  TEST_ASSERT_TRUE(has(low, "\"result\":\"changed\",\"changed\":true,\"ticket\":"));
  r.a.step();
  TEST_ASSERT_EQUAL(20, r.a.snap().volume);
  // LINE: fixed level, volume and MUTE refused (409), nothing changes; MUTE ended on entry.
  r.pb("{\"action\":\"mute\",\"muted\":true}");
  r.a.step();
  TEST_ASSERT_EQUAL(200, r.settingsPatch("{\"outputMode\":\"line\"}").status);
  r.a.step();
  r.a.t += audio::Controller::kLevelTransitionMs;
  r.a.step();
  TEST_ASSERT_EQUAL(50, r.a.snap().volume);
  const uint32_t acc = r.a.snap().requestsAccepted;
  const auto files = r.fs.files;
  for (const char* b : {"{\"action\":\"volume\",\"volume\":10}", "{\"action\":\"mute\",\"muted\":true}",
                        "{\"action\":\"mute\",\"muted\":false}"}) {
    const api::Response e = r.pb(b);
    TEST_ASSERT_EQUAL_MESSAGE(409, e.status, b);
    TEST_ASSERT_EQUAL_STRING_MESSAGE("unsupported_in_output_mode", code(e).c_str(), b);
  }
  r.a.step();
  TEST_ASSERT_EQUAL_UINT32(acc, r.a.snap().requestsAccepted);
  TEST_ASSERT_EQUAL(50, r.a.snap().volume);
  TEST_ASSERT_TRUE(r.fs.files == files);
  const api::Response line = r.call("GET", "/api/v2/audio");
  TEST_ASSERT_TRUE(has(line, "\"level\":{\"outputMode\":\"line\",\"volume\":40,\"muted\":false,\"maxVolume\":50,\"output\":50,"
                             "\"volumeAdjustable\":false,\"muteAvailable\":false,\"encoderMode\":\"volume\","
                             "\"encoderModeEffective\":\"navigation\""));
  // The selection still works in LINE (encoder behaves as navigation).
  TEST_ASSERT_EQUAL(200, r.pb("{\"action\":\"next\"}").status);
  // Back to local: remembered volume, no MUTE.
  TEST_ASSERT_EQUAL(200, r.settingsPatch("{\"outputMode\":\"local\"}").status);
  r.a.step();
  r.a.t += audio::Controller::kLevelTransitionMs;
  r.a.step();
  TEST_ASSERT_EQUAL(20, r.a.snap().volume);
  TEST_ASSERT_TRUE(has(r.call("GET", "/api/v2/audio"), "\"outputMode\":\"local\",\"volume\":40,\"muted\":false"));
  // No level control in the image: volume/mute 503, settings route absent.
  ApiRig n;
  n.src.levels = nullptr;
  n.addStations(1);
  TEST_ASSERT_EQUAL_STRING("audio_unavailable", code(n.pb("{\"action\":\"volume\",\"volume\":5}")).c_str());
  TEST_ASSERT_EQUAL(404, n.call("GET", "/api/v2/settings").status);
}

void test_api_settings_read_write_and_validation() {
  ApiRig r;
  // Public read (no secrets), no write without session + CSRF + same origin.
  const api::Response g = r.call("GET", "/api/v2/settings");
  TEST_ASSERT_EQUAL(200, g.status);
  TEST_ASSERT_TRUE(has(g, "\"format\":{\"magic\":\"VXUS\",\"version\":2},\"load\":{\"status\":\"defaults\",\"reason\":null},\"revision\":1"));
  TEST_ASSERT_TRUE(has(g, "\"settings\":{\"maxVolume\":75,\"startupMode\":\"fixed\",\"startupVolume\":25,\"lastVolume\":25,"
                          "\"outputMode\":\"local\",\"encoderMode\":\"volume\",\"returnTimeoutS\":10,"
                          "\"brightness\":100,\"scrollSpeed\":40,\"scrollPauseDs\":15}"));
  TEST_ASSERT_TRUE(has(g, "\"maxVolumeLabel\":\"Maksymalna głośność\""));
  TEST_ASSERT_TRUE(has(g, "\"restartRequired\":false,\"writable\":true"));
  bool noStore = false;
  for (const auto& h : g.headers) noStore = noStore || (h.first == "Cache-Control" && h.second == "no-store");
  TEST_ASSERT_TRUE(noStore);
  const std::string body = "{\"maxVolume\":60}";
  TEST_ASSERT_EQUAL(401, r.call("PATCH", "/api/v2/settings", body).status);
  TEST_ASSERT_EQUAL_STRING("csrf_invalid", code(r.call("PATCH", "/api/v2/settings", body, &r.sid, nullptr)).c_str());
  const std::string wrong(r.csrf.size(), 'a');
  TEST_ASSERT_EQUAL(403, r.call("PATCH", "/api/v2/settings", body, &r.sid, &wrong).status);
  TEST_ASSERT_EQUAL_STRING("origin_mismatch",
                           code(r.call("PATCH", "/api/v2/settings", body, &r.sid, &r.csrf, "http://evil.example")).c_str());
  for (const char* m : {"POST", "PUT", "DELETE"}) {
    const api::Response e = r.call(m, "/api/v2/settings");
    TEST_ASSERT_EQUAL_MESSAGE(405, e.status, m);
    bool allow = false;
    for (const auto& h : e.headers) allow = allow || (h.first == "Allow" && h.second == "GET, PATCH");
    TEST_ASSERT_TRUE(allow);
  }
  TEST_ASSERT_EQUAL(413, r.settingsPatch(std::string(api::kSettingsBodyMax + 1, ' ')).status);
  TEST_ASSERT_TRUE(r.fs.files.count("/voxone/user.cfg") == 0);
  // Validation: nothing written, nothing applied.
  const uint32_t acc = r.a.snap().requestsAccepted;
  struct Bad {
    const char* body;
    int status;
    const char* code;
    const char* field;
  };
  for (const Bad& b : {Bad{"{}", 400, "invalid_request", nullptr},
                       Bad{"{\"lastVolume\":50}", 400, "invalid_request", nullptr},
                       Bad{"{\"mute\":true}", 400, "invalid_request", nullptr},
                       Bad{"{\"maxVolume\":\"60\"}", 400, "invalid_request", "maxVolume"},
                       Bad{"{\"outputMode\":1}", 400, "invalid_request", "outputMode"},
                       Bad{"{\"maxVolume\":0}", 400, "invalid_value", "maxVolume"},
                       Bad{"{\"maxVolume\":101}", 400, "invalid_value", "maxVolume"},
                       Bad{"{\"startupVolume\":-1}", 400, "invalid_value", "startupVolume"},
                       Bad{"{\"returnTimeoutS\":121}", 400, "invalid_value", "returnTimeoutS"},
                       Bad{"{\"outputMode\":\"LINE\"}", 400, "invalid_value", "outputMode"},
                       Bad{"{\"encoderMode\":\"stations\"}", 400, "invalid_value", "encoderMode"},
                       Bad{"{\"startupMode\":\"auto\"}", 400, "invalid_value", "startupMode"},
                       Bad{"{\"maxVolume\":50,\"returnTimeoutS\":500}", 400, "invalid_value", "returnTimeoutS"},
                       Bad{"{\"maxVolume\":50", 400, "invalid_json", nullptr}}) {
    const api::Response e = r.settingsPatch(b.body);
    TEST_ASSERT_EQUAL_MESSAGE(b.status, e.status, b.body);
    TEST_ASSERT_EQUAL_STRING_MESSAGE(b.code, code(e).c_str(), b.body);
    if (b.field != nullptr) {
      TEST_ASSERT_TRUE_MESSAGE(has(e, std::string("\"field\":\"") + b.field + "\""), b.body);
    }
  }
  TEST_ASSERT_TRUE(r.fs.files.count("/voxone/user.cfg") == 0);
  r.a.step();
  TEST_ASSERT_EQUAL_UINT32(acc, r.a.snap().requestsAccepted);
  // A valid change: one atomic write, the document reflects it, unchanged writes nothing.
  const api::Response ok = r.settingsPatch(
      "{\"maxVolume\":60,\"startupMode\":\"last\",\"startupVolume\":30,\"encoderMode\":\"navigation\","
      "\"returnTimeoutS\":20}");
  TEST_ASSERT_EQUAL(200, ok.status);
  TEST_ASSERT_TRUE(has(ok, "\"settings\":{\"maxVolume\":60,\"startupMode\":\"last\",\"startupVolume\":30,\"lastVolume\":25,"
                           "\"outputMode\":\"local\",\"encoderMode\":\"navigation\",\"returnTimeoutS\":20,\"brightness\":100"));
  TEST_ASSERT_TRUE(r.fs.files.count("/voxone/user.cfg") == 1);
  const int w = r.fs.writes;
  const api::Response same = r.settingsPatch("{\"maxVolume\":60}");
  TEST_ASSERT_TRUE(has(same, "\"result\":\"unchanged\",\"changed\":false,\"ticket\":null"));
  TEST_ASSERT_EQUAL(w, r.fs.writes);
  // The selection timeout follows the setting at once.
  r.addStations(1);
  TEST_ASSERT_TRUE(has(r.pb("{\"action\":\"next\"}"), "\"timeoutS\":20"));
  // LINE label and the encoder mode reported as effective navigation.
  r.settingsPatch("{\"outputMode\":\"line\"}");
  const api::Response gl = r.call("GET", "/api/v2/settings");
  TEST_ASSERT_TRUE(has(gl, "\"maxVolumeLabel\":\"Poziom LINE\""));
  TEST_ASSERT_TRUE(has(gl, "\"startupVolumeActive\":false"));
  // Storage error: 500, file and values unchanged.
  const auto files = r.fs.files;
  r.fs.failRename = true;
  const api::Response sf = r.settingsPatch("{\"maxVolume\":40}");
  TEST_ASSERT_EQUAL(500, sf.status);
  TEST_ASSERT_EQUAL_STRING("storage_failed", code(sf).c_str());
  r.fs.files.erase("/voxone/user.cfg.tmp");
  TEST_ASSERT_TRUE(r.fs.files == files);
  TEST_ASSERT_TRUE(has(r.call("GET", "/api/v2/settings"), "\"maxVolume\":60"));
  // Logs: keys and results, no values that could be secrets (there are none) and no session data.
  std::string log;
  for (const auto& l : r.events) log += l + "\n";
  TEST_ASSERT_TRUE(log.find("SETTINGS write keys=maxVolume result=invalid_value field=maxVolume") != std::string::npos);
  TEST_ASSERT_TRUE(log.find(r.sid) == std::string::npos);
  TEST_ASSERT_TRUE(log.find(r.csrf) == std::string::npos);
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_session_moves_without_wrap);
  RUN_TEST(test_session_sources_list_changes_and_timeout);
  RUN_TEST(test_next_previous_never_touch_audio_in_play_and_stop);
  RUN_TEST(test_confirm_switches_starts_or_keeps);
  RUN_TEST(test_cancel_timeout_and_play_close_the_selection);
  RUN_TEST(test_resume_and_no_media);
  RUN_TEST(test_api_selection_contract);
  RUN_TEST(test_api_no_media_after_cold_start);
  RUN_TEST(test_api_volume_mute_and_line);
  RUN_TEST(test_api_settings_read_write_and_validation);
  return UNITY_END();
}
