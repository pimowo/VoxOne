// Host test (VOX-GEN2-25, M4f): VoxOneBT as a GEN2 source.
//  - bt::Link (UART protocol 2): identification, unity PCM, fragmentation, garbage, over-long and
//    stale lines, no reply, reboot, loss, metadata (burst, UTF-8 clipping, no stale metadata),
//    privacy (no names stored), AVRCP and Absolute Volume session commands;
//  - core::SourceManager: listing, explicit switch only, the PCM route, BT -> Radio resume after
//    the flush, disconnect / reconnect;
//  - audio::PcmFeed: priming, gaps, bounded ring, clock drift correction, sample format;
//  - bt::VolumeSync: one attenuation stage, LINE, throttling, no echo;
//  - ui::btUiState.
#include <unity.h>

#include <cstring>
#include <string>
#include <vector>

#include "audio/pcm_feed.h"
#include "bt/bt_control.h"
#include "bt/bt_link.h"
#include "bt/volume_sync.h"
#include "core/source_manager.h"
#include "ui/ui_services.h"

using namespace voxone;
using bt::Link;
using bt::ModuleState;

void setUp() {}
void tearDown() {}

namespace {

void feed(Link& l, const std::string& s, uint32_t now) {
  l.feed(reinterpret_cast<const uint8_t*>(s.data()), s.size(), now);
}

std::vector<std::string> drain(Link& l) {
  std::vector<std::string> out;
  std::string line;
  while (l.nextOut(line)) out.push_back(line);
  return out;
}

bool sent(const std::vector<std::string>& v, const char* line) {
  for (const auto& s : v) {
    if (s == line) return true;
  }
  return false;
}

const char* kCaps = "CAPS VOL_SESSION_1 PCM_UNITY_1 BT_NAME_1\n";

std::string snapshot(const char* body, int unity) {
  std::string s = "STATUS_BEGIN\nPROTO 2\nFW_VERSION 0.7.0\n";
  s += kCaps;
  s += "BT_NAME VoxOneBT-A1B2\nBT_DEFAULT_NAME VoxOneBT-A1B2\n";
  s += body;
  s += "PCM_UNITY " + std::to_string(unity) + "\nSTATUS_END\n";
  return s;
}

// An identified, usable module (unity PCM confirmed), no phone.
void identify(Link& l, uint32_t& now) {
  l.begin(now);
  l.tick(now);
  TEST_ASSERT_TRUE(sent(drain(l), "GET_STATUS"));
  feed(l, snapshot("DISCONNECTED\nSTOPPED\n", 0), now += 10);
  TEST_ASSERT_EQUAL(ModuleState::Boot, l.view().state);
  TEST_ASSERT_FALSE(l.usable());
  const auto out = drain(l);
  TEST_ASSERT_TRUE(sent(out, "PCM_UNITY 1"));
  TEST_ASSERT_TRUE(sent(out, "GET_STATUS"));
  feed(l, "OK\n", now += 5);
  feed(l, snapshot("DISCONNECTED\nSTOPPED\n", 1), now += 5);
  TEST_ASSERT_EQUAL(ModuleState::Ready, l.view().state);
  TEST_ASSERT_TRUE(l.usable());
}

void connect(Link& l, uint32_t& now) {
  feed(l, "CONNECTED\nVOL_SESSION_BEGIN 7 1\nSAMPLE_RATE 44100\n", now += 10);
}

// --- Link -------------------------------------------------------------------------------------

void test_link_identifies_and_requests_unity_pcm() {
  Link l;
  uint32_t now = 1000;
  identify(l, now);
  const bt::LinkView v = l.view();
  TEST_ASSERT_TRUE(v.everSeen);
  TEST_ASSERT_TRUE(v.compatible);
  TEST_ASSERT_TRUE(v.pcmUnity);
  TEST_ASSERT_EQUAL_UINT8(2, v.proto);
  TEST_ASSERT_EQUAL_STRING("0.7.0", v.firmware.c_str());
  TEST_ASSERT_EQUAL_UINT32(1, v.counters.identifies);
  TEST_ASSERT_EQUAL_UINT32(0, v.counters.unknown);
  TEST_ASSERT_EQUAL_STRING("ready", bt::moduleStateId(v.state));
}

void test_link_byte_by_byte_equals_whole() {
  Link l;
  uint32_t now = 0;
  l.begin(now);
  l.tick(now);
  drain(l);
  const std::string s = snapshot("DISCONNECTED\nSTOPPED\n", 1);
  for (char c : s) {
    const uint8_t b = static_cast<uint8_t>(c);
    l.feed(&b, 1, now);  // same ms: no partial-line timeout
  }
  TEST_ASSERT_TRUE(l.usable());
  TEST_ASSERT_EQUAL(ModuleState::Ready, l.view().state);
  // CRLF line ends are accepted too
  feed(l, "CONNECTED\r\n", now += 1);
  TEST_ASSERT_TRUE(l.view().connected);
}

void test_link_rejects_garbage_and_overlong() {
  Link l;
  uint32_t now = 0;
  identify(l, now);
  const bt::LinkCounters before = l.view().counters;
  const uint8_t junk[] = {0x00, 0xFF, 0x01, 'A', 0x1B, '\n'};
  l.feed(junk, sizeof(junk), now += 1);
  TEST_ASSERT_EQUAL_UINT32(before.badLines + 1, l.view().counters.badLines);
  std::string longLine(bt::kLineMax + 40, 'X');
  feed(l, "TITLE " + longLine + "\n", now += 1);
  TEST_ASSERT_EQUAL_UINT32(before.overlong + 1, l.view().counters.overlong);
  feed(l, "SOMETHING_NEW 1 2 3\n", now += 1);  // forward compatible: ignored, counted
  TEST_ASSERT_EQUAL_UINT32(before.unknown + 1, l.view().counters.unknown);
  // the stream is still in sync
  feed(l, "CONNECTED\n", now += 1);
  TEST_ASSERT_TRUE(l.view().connected);
  TEST_ASSERT_TRUE(l.usable());
}

void test_link_drops_stale_partial_line() {
  Link l;
  uint32_t now = 0;
  identify(l, now);
  feed(l, "CONNEC", now += 1);
  l.tick(now += 250);  // > lineTimeoutMs
  TEST_ASSERT_EQUAL_UINT32(1, l.view().counters.partialDrops);
  feed(l, "TED\n", now += 1);  // the tail alone is not a command
  TEST_ASSERT_FALSE(l.view().connected);
  feed(l, "CONNECTED\n", now += 1);
  TEST_ASSERT_TRUE(l.view().connected);
}

void test_link_no_reply_becomes_absent_and_keeps_probing() {
  Link l;
  uint32_t now = 0;
  l.begin(now);
  int probes = 0;
  for (; now <= 4000; now += 100) {
    l.tick(now);
    for (const auto& s : drain(l)) probes += s == "GET_STATUS";
  }
  TEST_ASSERT_EQUAL(ModuleState::Absent, l.view().state);
  TEST_ASSERT_TRUE(probes >= 7 && probes <= 9);  // every 500 ms in the window
  probes = 0;
  for (; now <= 14000; now += 100) {
    l.tick(now);
    for (const auto& s : drain(l)) probes += s == "GET_STATUS";
  }
  TEST_ASSERT_TRUE(probes >= 1 && probes <= 3);  // every 5 s afterwards
  TEST_ASSERT_FALSE(l.usable());
  TEST_ASSERT_EQUAL(bt::CommandResult::NotReady, l.play());
  // a late module is still identified
  feed(l, snapshot("DISCONNECTED\nSTOPPED\n", 1), now);
  TEST_ASSERT_TRUE(l.usable());
}

void test_link_incompatible_module() {
  Link l;
  uint32_t now = 0;
  l.begin(now);
  // 0.6.x: protocol 2 without PCM_UNITY_1
  feed(l, "STATUS_BEGIN\nPROTO 2\nFW_VERSION 0.6.7\nCAPS VOL_SESSION_1 BT_NAME_1\nDISCONNECTED\nSTATUS_END\n", 10);
  TEST_ASSERT_EQUAL(ModuleState::Incompatible, l.view().state);
  TEST_ASSERT_FALSE(l.view().compatible);
  TEST_ASSERT_FALSE(sent(drain(l), "PCM_UNITY 1"));
  TEST_ASSERT_FALSE(l.usable());
  // protocol 1
  Link l1;
  l1.begin(0);
  feed(l1, "STATUS_BEGIN\nPROTO 1\nSTATUS_END\n", 10);
  TEST_ASSERT_EQUAL(ModuleState::Incompatible, l1.view().state);
  // unity PCM refused: the snapshot after the request still says 0
  Link l2;
  l2.begin(0);
  feed(l2, snapshot("DISCONNECTED\n", 0), 10);
  drain(l2);
  feed(l2, "ERR NOT_IMPLEMENTED\n", 20);
  feed(l2, snapshot("DISCONNECTED\n", 0), 30);
  TEST_ASSERT_EQUAL(ModuleState::Incompatible, l2.view().state);
  TEST_ASSERT_FALSE(l2.usable());
  TEST_ASSERT_EQUAL_UINT32(1, l2.view().counters.errors);
}

void test_link_status_without_end_times_out() {
  Link l;
  uint32_t now = 0;
  l.begin(now);
  feed(l, "STATUS_BEGIN\nPROTO 2\n", now += 10);
  l.tick(now += 1600);
  TEST_ASSERT_EQUAL_UINT32(1, l.view().counters.statusTimeouts);
  TEST_ASSERT_FALSE(l.view().everSeen);
  // the next snapshot is read normally
  feed(l, snapshot("DISCONNECTED\n", 1), now += 10);
  TEST_ASSERT_TRUE(l.usable());
}

void test_link_metadata_burst_and_clipping() {
  Link l;
  uint32_t now = 0;
  identify(l, now);
  feed(l, "ARTIST before connect\n", now += 1);  // not connected: not kept
  TEST_ASSERT_TRUE(l.view().artist.empty());
  connect(l, now);
  TEST_ASSERT_EQUAL_UINT32(44100, l.view().sampleRate);
  const uint32_t seq0 = l.view().metaSeq;
  std::string burst;
  for (int i = 0; i < 50; ++i) {
    burst += "ARTIST Artysta " + std::to_string(i) + "\nTITLE Tytuł " + std::to_string(i) + "\nALBUM Album\n";
  }
  feed(l, burst, now += 1);
  TEST_ASSERT_EQUAL_STRING("Artysta 49", l.view().artist.c_str());
  TEST_ASSERT_EQUAL_STRING("Tytuł 49", l.view().title.c_str());
  TEST_ASSERT_EQUAL_STRING("Album", l.view().album.c_str());
  TEST_ASSERT_TRUE(l.view().metaSeq > seq0);
  // the same value again: no change
  const uint32_t seq1 = l.view().metaSeq;
  feed(l, "ALBUM Album\n", now += 1);
  TEST_ASSERT_EQUAL_UINT32(seq1, l.view().metaSeq);
  // 2-byte UTF-8 characters: cut at kTextMax without splitting one
  std::string pl;
  for (int i = 0; i < 100; ++i) pl += "ż";
  feed(l, "TITLE " + pl + "\n", now += 1);
  const std::string t = l.view().title;
  TEST_ASSERT_TRUE(t.size() <= bt::kTextMax);
  TEST_ASSERT_EQUAL(0, t.size() % 2);
  TEST_ASSERT_TRUE((static_cast<unsigned char>(t.back()) & 0xC0) == 0x80);
  // disconnect: no stale metadata
  feed(l, "DISCONNECTED\n", now += 1);
  TEST_ASSERT_TRUE(l.view().artist.empty() && l.view().title.empty() && l.view().album.empty());
  TEST_ASSERT_EQUAL_UINT32(0, l.view().sampleRate);
  // a new connection starts empty
  connect(l, now);
  TEST_ASSERT_TRUE(l.view().title.empty());
}

void test_link_never_stores_names() {
  Link l;
  uint32_t now = 0;
  identify(l, now);
  connect(l, now);
  feed(l, "DEVICE Telefon Ani\nBT_SESSION 1 2\nBT_RESULT OK\nBT_NAME VoxOneBT-A1B2\n", now += 1);
  const bt::LinkView v = l.view();
  for (const std::string* s : {&v.firmware, &v.artist, &v.title, &v.album}) {
    TEST_ASSERT_TRUE(s->find("Ani") == std::string::npos);
    TEST_ASSERT_TRUE(s->find("A1B2") == std::string::npos);
  }
  TEST_ASSERT_EQUAL_UINT32(0, v.counters.unknown);
}

void test_link_reboot_clears_state() {
  Link l;
  uint32_t now = 0;
  identify(l, now);
  connect(l, now);
  feed(l, "PLAYING\nTITLE Utwór\n", now += 1);
  TEST_ASSERT_EQUAL(ModuleState::Playing, l.view().state);
  const uint32_t conn = l.view().connectionSeq;
  feed(l, "READY\n", now += 1);
  bt::LinkView v = l.view();
  TEST_ASSERT_EQUAL(ModuleState::Boot, v.state);
  TEST_ASSERT_EQUAL_UINT32(1, v.counters.reboots);
  TEST_ASSERT_FALSE(v.connected);
  TEST_ASSERT_TRUE(v.title.empty());
  TEST_ASSERT_FALSE(v.pcmUnity);
  TEST_ASSERT_TRUE(v.connectionSeq != conn);
  TEST_ASSERT_FALSE(l.usable());
  TEST_ASSERT_TRUE(sent(drain(l), "GET_STATUS"));
  // after a reboot the module starts with unity off: MAIN asks again
  feed(l, snapshot("DISCONNECTED\n", 0), now += 10);
  TEST_ASSERT_TRUE(sent(drain(l), "PCM_UNITY 1"));
  feed(l, snapshot("DISCONNECTED\n", 1), now += 10);
  TEST_ASSERT_TRUE(l.usable());
}

void test_link_rate_before_connected() {
  // HIL L0 (GEN2-25): the ESP32 A2DP sink reports the codec configuration before CONNECTED.
  Link l;
  uint32_t now = 0;
  identify(l, now);
  feed(l, "SAMPLE_RATE 48000\n", now += 5);
  TEST_ASSERT_EQUAL_UINT32(0, l.view().sampleRate);
  feed(l, "CONNECTED\nVOL_SESSION_BEGIN 7 1\n", now += 5);
  TEST_ASSERT_EQUAL_UINT32(48000, l.view().sampleRate);
  feed(l, "DISCONNECTED\n", now += 5);
  TEST_ASSERT_EQUAL_UINT32(0, l.view().sampleRate);
  // the same rate again: announced during the next setup, not carried over by MAIN
  feed(l, "CONNECTED\n", now += 5);
  TEST_ASSERT_EQUAL_UINT32(0, l.view().sampleRate);
  feed(l, "DISCONNECTED\nSAMPLE_RATE 44100\nCONNECTED\n", now += 5);
  TEST_ASSERT_EQUAL_UINT32(44100, l.view().sampleRate);
  feed(l, "SAMPLE_RATE 48000\n", now += 5);  // a change while connected
  TEST_ASSERT_EQUAL_UINT32(48000, l.view().sampleRate);
  // a module reboot forgets a pending rate
  feed(l, "DISCONNECTED\nSAMPLE_RATE 44100\nREADY\n", now += 5);
  feed(l, snapshot("DISCONNECTED\n", 1), now += 10);
  feed(l, "CONNECTED\n", now += 5);
  TEST_ASSERT_EQUAL_UINT32(0, l.view().sampleRate);
}

void test_link_keepalive_and_loss() {
  Link l;
  uint32_t now = 0;
  identify(l, now);
  connect(l, now);
  l.tick(now += 2100);
  TEST_ASSERT_TRUE(sent(drain(l), "PING"));
  feed(l, "PONG\n", now += 5);
  l.tick(now += 5000);
  TEST_ASSERT_TRUE(l.usable());  // < lostAfterMs since the PONG
  l.tick(now += 1100);
  TEST_ASSERT_EQUAL(ModuleState::Lost, l.view().state);
  TEST_ASSERT_FALSE(l.usable());
  TEST_ASSERT_FALSE(l.view().connected);
  TEST_ASSERT_EQUAL_UINT32(1, l.view().counters.lost);
  // probing again; a snapshot brings it back
  l.tick(now += 10);
  TEST_ASSERT_TRUE(sent(drain(l), "GET_STATUS"));
  feed(l, snapshot("DISCONNECTED\n", 1), now += 10);
  TEST_ASSERT_TRUE(l.usable());
}

void test_link_commands() {
  Link l;
  uint32_t now = 0;
  identify(l, now);
  drain(l);
  TEST_ASSERT_EQUAL(bt::CommandResult::NotConnected, l.play());
  TEST_ASSERT_EQUAL(bt::CommandResult::NotConnected, l.setVolume(64));
  connect(l, now);
  uint8_t abs = 0;
  TEST_ASSERT_TRUE(l.takeSessionStart());
  TEST_ASSERT_FALSE(l.takeSessionStart());
  TEST_ASSERT_EQUAL(bt::CommandResult::Sent, l.play());
  TEST_ASSERT_EQUAL(bt::CommandResult::Sent, l.pause());
  TEST_ASSERT_EQUAL(bt::CommandResult::Sent, l.setVolume(200));  // clamped to 127
  auto out = drain(l);
  TEST_ASSERT_EQUAL(3, out.size());
  TEST_ASSERT_EQUAL_STRING("PLAY", out[0].c_str());
  TEST_ASSERT_EQUAL_STRING("PAUSE", out[1].c_str());
  TEST_ASSERT_EQUAL_STRING("SET_VOLUME_SESSION 7 1 1 127", out[2].c_str());
  // bounded queue
  int sentN = 0;
  for (int i = 0; i < 20; ++i) sentN += l.play() == bt::CommandResult::Sent;
  TEST_ASSERT_EQUAL(static_cast<int>(bt::kOutMax), sentN);
  TEST_ASSERT_EQUAL(bt::CommandResult::Busy, l.play());
  TEST_ASSERT_TRUE(l.view().counters.outDrops > 0);
  drain(l);
  // peer volume of the live session, in sequence only
  feed(l, "VOL_PEER 7 1 3 100\n", now += 1);
  TEST_ASSERT_TRUE(l.takePeerVolume(abs));
  TEST_ASSERT_EQUAL_UINT8(100, abs);
  TEST_ASSERT_FALSE(l.takePeerVolume(abs));
  feed(l, "VOL_PEER 7 1 2 50\nVOL_PEER 6 1 9 50\nVOL_PEER 7 2 9 50\nVOL_PEER 7 1 9 200\n", now += 1);
  TEST_ASSERT_FALSE(l.takePeerVolume(abs));
  TEST_ASSERT_EQUAL_UINT32(4, l.view().counters.staleVolumes);
  feed(l, "VOL_SESSION_END 7 1\n", now += 1);
  TEST_ASSERT_EQUAL(bt::CommandResult::NotConnected, l.setVolume(10));
  TEST_ASSERT_EQUAL_UINT32(1, l.view().counters.peerVolumes);
}

void test_volume_mapping() {
  TEST_ASSERT_EQUAL_UINT8(0, bt::toAbsolute(0));
  TEST_ASSERT_EQUAL_UINT8(127, bt::toAbsolute(100));
  TEST_ASSERT_EQUAL_UINT8(127, bt::toAbsolute(150));
  TEST_ASSERT_EQUAL_UINT8(64, bt::toAbsolute(50));
  TEST_ASSERT_EQUAL_UINT8(100, bt::toPercent(127));
  for (int p = 0; p <= 100; ++p) TEST_ASSERT_EQUAL_UINT8(p, bt::toPercent(bt::toAbsolute(static_cast<uint8_t>(p))));
}

// --- SourceManager ----------------------------------------------------------------------------

struct Ports {
  bool radioPlaying = false;
  int stops = 0, resumes = 0;
  core::Route last;
  int routes = 0;
  uint32_t appliedGen = 0;
  core::SourcePorts make() {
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
    p.route = [this](const core::Route& r) {
      last = r;
      ++routes;
    };
    p.routeApplied = [this](uint32_t g) { return appliedGen >= g; };
    return p;
  }
};

core::BtFacts facts(bool connected, uint32_t rate, uint32_t seq = 1) {
  core::BtFacts f;
  f.linked = f.listed = f.usable = true;
  f.connected = connected;
  f.sampleRate = rate;
  f.connectionSeq = seq;
  return f;
}

void test_sources_listing() {
  Ports p;
  core::SourceManager m(p.make());
  core::BtFacts none;
  TEST_ASSERT_EQUAL(1, m.available(none).size());
  core::BtFacts linked;
  linked.linked = true;  // wired, but never identified: not offered (no placeholder)
  TEST_ASSERT_EQUAL(1, m.available(linked).size());
  TEST_ASSERT_EQUAL(core::SelectResult::Unavailable, m.select(core::Source::Bluetooth, linked, 0));
  const auto two = m.available(facts(false, 0));
  TEST_ASSERT_EQUAL(2, two.size());
  TEST_ASSERT_EQUAL(core::Source::Radio, two[0]);
  TEST_ASSERT_EQUAL(core::Source::Bluetooth, two[1]);
  TEST_ASSERT_EQUAL(core::SelectResult::Unavailable, m.select(core::Source::HomeAssistant, facts(false, 0), 0));
  TEST_ASSERT_EQUAL(core::SelectResult::Unchanged, m.select(core::Source::Radio, facts(false, 0), 0));
}

void test_phone_connect_never_switches() {
  Ports p;
  p.radioPlaying = true;
  core::SourceManager m(p.make());
  for (uint32_t t = 0; t < 1000; t += 100) m.tick(facts(true, 44100), t);
  TEST_ASSERT_EQUAL(core::Source::Radio, m.active());
  TEST_ASSERT_FALSE(m.route().on);
  TEST_ASSERT_EQUAL(0, p.routes);
  TEST_ASSERT_EQUAL(0, p.stops);
}

void test_switch_radio_to_bt_and_back() {
  Ports p;
  p.radioPlaying = true;
  core::SourceManager m(p.make());
  TEST_ASSERT_EQUAL(core::SelectResult::Changed, m.select(core::Source::Bluetooth, facts(false, 0), 0));
  TEST_ASSERT_EQUAL(1, p.stops);  // the radio stops at once
  TEST_ASSERT_FALSE(m.route().on);  // no phone yet
  m.tick(facts(true, 44100), 100);
  TEST_ASSERT_TRUE(p.last.on);
  TEST_ASSERT_EQUAL_UINT32(44100, p.last.sampleRate);
  const uint32_t g1 = p.last.generation;
  m.tick(facts(true, 48000), 200);  // rate change: a new route
  TEST_ASSERT_EQUAL_UINT32(48000, p.last.sampleRate);
  TEST_ASSERT_TRUE(p.last.generation > g1);
  m.tick(facts(true, 8000), 250);  // unsupported rate: closed
  TEST_ASSERT_FALSE(p.last.on);
  m.tick(facts(true, 48000), 260);
  // back to the radio: route closed first, the radio resumes only after the flush
  TEST_ASSERT_EQUAL(core::SelectResult::Changed, m.select(core::Source::Radio, facts(true, 48000), 300));
  TEST_ASSERT_FALSE(p.last.on);
  TEST_ASSERT_TRUE(m.switching());
  TEST_ASSERT_EQUAL(0, p.resumes);
  TEST_ASSERT_EQUAL(core::SelectResult::Busy, m.select(core::Source::Bluetooth, facts(true, 48000), 310));
  m.tick(facts(true, 48000), 320);
  TEST_ASSERT_EQUAL(0, p.resumes);
  p.appliedGen = p.last.generation;  // AudioTask flushed
  m.tick(facts(true, 48000), 330);
  TEST_ASSERT_EQUAL(1, p.resumes);
  TEST_ASSERT_FALSE(m.switching());
  TEST_ASSERT_EQUAL_UINT32(2, m.switches());
}

void test_back_to_radio_timeout_and_no_resume_when_stopped() {
  Ports p;
  p.radioPlaying = true;
  core::SourceManager m(p.make());
  m.select(core::Source::Bluetooth, facts(true, 44100), 0);
  m.select(core::Source::Radio, facts(true, 44100), 100);
  m.tick(facts(true, 44100), 399);
  TEST_ASSERT_EQUAL(0, p.resumes);
  m.tick(facts(true, 44100), 400);  // kRouteWaitMs without an ack
  TEST_ASSERT_EQUAL(1, p.resumes);
  // the radio was stopped before BT: nothing resumes
  Ports q;
  core::SourceManager n(q.make());
  n.select(core::Source::Bluetooth, facts(true, 44100), 0);
  n.select(core::Source::Radio, facts(true, 44100), 10);
  TEST_ASSERT_FALSE(n.switching());
  n.tick(facts(true, 44100), 1000);
  TEST_ASSERT_EQUAL(0, q.resumes);
}

void test_disconnect_keeps_bt_and_reconnect_restarts_route() {
  Ports p;
  core::SourceManager m(p.make());
  m.select(core::Source::Bluetooth, facts(true, 44100, 1), 0);
  TEST_ASSERT_TRUE(p.last.on);
  m.tick(facts(false, 0, 2), 100);
  TEST_ASSERT_EQUAL(core::Source::Bluetooth, m.active());
  TEST_ASSERT_FALSE(p.last.on);
  m.tick(facts(true, 44100, 3), 200);
  TEST_ASSERT_TRUE(p.last.on);
  // a reconnect between two ticks (same rate): off and on again, never the old buffer
  const int routes = p.routes;
  m.tick(facts(true, 44100, 5), 300);
  TEST_ASSERT_EQUAL(routes + 2, p.routes);
  TEST_ASSERT_TRUE(p.last.on);
  // module lost: BT stays, route closed
  core::BtFacts lost = facts(false, 0, 6);
  lost.usable = false;
  m.tick(lost, 400);
  TEST_ASSERT_EQUAL(core::Source::Bluetooth, m.active());
  TEST_ASSERT_FALSE(p.last.on);
  TEST_ASSERT_EQUAL(2, m.available(lost).size());  // the active source stays listed
}

// --- PcmFeed ----------------------------------------------------------------------------------

struct Feed {
  std::vector<int16_t> store;
  audio::PcmFeed f;
  explicit Feed(size_t frames, audio::PcmFeedConfig cfg = {}) : store(frames * 2), f(store.data(), frames, cfg) {}
};

std::vector<int16_t> frames(size_t n, int16_t l = 100, int16_t r = -100) {
  std::vector<int16_t> v(n * 2);
  for (size_t i = 0; i < n; ++i) {
    v[2 * i] = l;
    v[2 * i + 1] = r;
  }
  return v;
}

void test_pcm_priming_and_format() {
  audio::PcmFeedConfig cfg;
  cfg.dmaFrames = 100;
  cfg.targetMs = 10;  // 441 frames at 44.1 kHz
  Feed x(4096, cfg);
  x.f.reset(44100);
  TEST_ASSERT_EQUAL_UINT32(541, x.f.primeFrames());
  std::vector<int32_t> out(8192);
  auto a = frames(500, -1, 0x7FFF);
  x.f.push(a.data(), 500, 0);
  TEST_ASSERT_TRUE(x.f.takeRestart());
  TEST_ASSERT_FALSE(x.f.takeRestart());
  TEST_ASSERT_EQUAL(0, x.f.pull(out.data(), out.size(), 0, 1));  // not primed
  x.f.push(a.data(), 100, 2);
  const size_t w = x.f.pull(out.data(), out.size(), 0, 3);
  TEST_ASSERT_EQUAL(1200, w);
  TEST_ASSERT_EQUAL_HEX32(0xFFFF0000u, static_cast<uint32_t>(out[0]));  // -1 << 16
  TEST_ASSERT_EQUAL_HEX32(0x7FFF0000u, static_cast<uint32_t>(out[1]));
  TEST_ASSERT_EQUAL_UINT32(1, x.f.stats().starts);
  // odd maxWords: whole frames only
  x.f.push(a.data(), 10, 4);
  TEST_ASSERT_EQUAL(4, x.f.pull(out.data(), 5, 1200, 5));
  // rate 0 = off
  x.f.reset(0);
  x.f.push(a.data(), 10, 6);
  TEST_ASSERT_EQUAL(0, x.f.pull(out.data(), out.size(), 0, 7));
}

void test_pcm_gap_ends_burst_and_reprimes() {
  audio::PcmFeedConfig cfg;
  cfg.dmaFrames = 100;
  cfg.targetMs = 10;
  Feed x(4096, cfg);
  x.f.reset(44100);
  std::vector<int32_t> out(8192);
  auto a = frames(600);
  x.f.push(a.data(), 600, 0);
  TEST_ASSERT_EQUAL(1200, x.f.pull(out.data(), out.size(), 0, 1));
  x.f.takeRestart();
  // PAUSE on the phone: no data; after gapMs the burst ends (no underrun accounting)
  x.f.pull(out.data(), out.size(), 2000, 30);  // the library still plays what it queued
  TEST_ASSERT_EQUAL_UINT32(0, x.f.stats().gaps);
  x.f.pull(out.data(), out.size(), 0, 100);
  TEST_ASSERT_EQUAL_UINT32(1, x.f.stats().gaps);
  // PLAY again: a new start, primed again before the first sample
  x.f.push(a.data(), 200, 200);
  TEST_ASSERT_TRUE(x.f.takeRestart());
  TEST_ASSERT_EQUAL_UINT32(2, x.f.stats().starts);
  TEST_ASSERT_EQUAL(0, x.f.pull(out.data(), out.size(), 0, 201));
  x.f.push(a.data(), 400, 202);
  TEST_ASSERT_EQUAL(1200, x.f.pull(out.data(), out.size(), 0, 203));
  TEST_ASSERT_EQUAL_UINT32(0, x.f.stats().starved);
}

void test_pcm_ring_is_bounded() {
  Feed x(256);
  x.f.reset(48000);
  auto a = frames(1000);
  x.f.push(a.data(), 1000, 0);  // more than the ring
  TEST_ASSERT_EQUAL(256, x.f.held());
  TEST_ASSERT_EQUAL_UINT32(744, x.f.stats().overflowFrames);
  x.f.push(a.data(), 100, 1);
  TEST_ASSERT_EQUAL(256, x.f.held());
  TEST_ASSERT_EQUAL_UINT32(844, x.f.stats().overflowFrames);
}

// The module's clock a bit fast / slow: one frame dropped / repeated at most every 480 output
// frames, the level stays inside the band.
void test_pcm_drift_correction() {
  audio::PcmFeedConfig cfg;
  cfg.dmaFrames = 0;
  cfg.targetMs = 40;  // 1920 frames at 48 kHz
  cfg.bandMs = 10;    // 480 frames
  for (int dir : {+1, -1}) {
    Feed x(8192, cfg);
    x.f.reset(48000);
    std::vector<int32_t> out(8192);
    size_t queued = 0;  // the library's SamplesBuff in frames
    uint32_t now = 0;
    auto a = frames(96);
    // prime at the target
    for (int i = 0; i < 20; ++i) x.f.push(a.data(), 96, now);
    queued += x.f.pull(out.data(), out.size(), queued * 2, now) / 2;
    // 2 ms steps: 96 frames out to the DAC; the module sends 96 +- 1 every 10th step (~0.1 %,
    // far beyond crystal tolerance; the correction capacity is 1/480 = ~0.2 %)
    for (int step = 0; step < 20000; ++step) {
      now += 2;
      const size_t in = 96 + ((step % 10 == 0) ? dir : 0);
      auto b = frames(in);
      x.f.push(b.data(), in, now);
      queued -= queued >= 96 ? 96 : queued;
      queued += x.f.pull(out.data(), 2 * (4096 - queued), queued * 2, now) / 2;
    }
    const size_t level = queued + x.f.held();
    TEST_ASSERT_TRUE_MESSAGE(level > 1920 - 600 && level < 1920 + 600, dir > 0 ? "fast" : "slow");
    if (dir > 0) {
      TEST_ASSERT_TRUE(x.f.stats().drops > 0);
      TEST_ASSERT_EQUAL_UINT32(0, x.f.stats().repeats);
    } else {
      TEST_ASSERT_TRUE(x.f.stats().repeats > 0);
      TEST_ASSERT_EQUAL_UINT32(0, x.f.stats().drops);
    }
    // at most one correction per 480 output frames
    TEST_ASSERT_TRUE(static_cast<uint64_t>(x.f.stats().drops + x.f.stats().repeats) * 480 <= x.f.stats().outFrames);
    TEST_ASSERT_EQUAL_UINT32(0, x.f.stats().overflowFrames);
    TEST_ASSERT_EQUAL_UINT32(0, x.f.stats().starved);
  }
}

// --- VolumeSync -------------------------------------------------------------------------------

struct FakeBt final : bt::Control {
  bool connected = true;
  std::vector<uint8_t> pushes;
  bool peer = false;
  uint8_t peerVol = 0;
  bool session = false;
  bt::LinkView view() const override {
    bt::LinkView v;
    v.connected = connected;
    return v;
  }
  bt::StreamView stream() const override { return {}; }
  bool usable() const override { return true; }
  bt::CommandResult play() override { return bt::CommandResult::Sent; }
  bt::CommandResult pause() override { return bt::CommandResult::Sent; }
  bt::CommandResult setVolume(uint8_t a) override {
    if (!connected) return bt::CommandResult::NotConnected;
    pushes.push_back(a);
    return bt::CommandResult::Sent;
  }
  bool takePeerVolume(uint8_t& a) override {
    if (!peer) return false;
    peer = false;
    a = peerVol;
    return true;
  }
  bool takeSessionStart() override {
    const bool s = session;
    session = false;
    return s;
  }
};

void test_volume_sync_local_output() {
  FakeBt b;
  bt::VolumeSync s;
  // not active: nothing goes out, the phone changes nothing
  b.peer = true;
  b.peerVol = 30;
  auto r = s.tick(b, false, false, 40, 0);
  TEST_ASSERT_FALSE(r.apply);
  TEST_ASSERT_EQUAL(0, b.pushes.size());
  // active: MAIN's level once
  r = s.tick(b, true, false, 40, 10);
  TEST_ASSERT_TRUE(r.pushed);
  TEST_ASSERT_EQUAL_UINT8(bt::toAbsolute(40), b.pushes.back());
  r = s.tick(b, true, false, 40, 20);
  TEST_ASSERT_EQUAL(1, b.pushes.size());
  // the phone's slider moves MAIN's volume; no echo back
  b.peer = true;
  b.peerVol = 100;
  r = s.tick(b, true, false, 40, 30);
  TEST_ASSERT_TRUE(r.apply);
  TEST_ASSERT_EQUAL_UINT8(bt::toPercent(100), r.percent);
  TEST_ASSERT_EQUAL(1, b.pushes.size());
  r = s.tick(b, true, false, r.percent, 40);
  TEST_ASSERT_EQUAL(1, b.pushes.size());
  // MAIN's own changes: throttled to one push per 150 ms, the last value wins
  s.tick(b, true, false, 10, 200);
  TEST_ASSERT_EQUAL(2, b.pushes.size());
  s.tick(b, true, false, 11, 250);
  s.tick(b, true, false, 12, 300);
  TEST_ASSERT_EQUAL(2, b.pushes.size());
  s.tick(b, true, false, 12, 350);
  TEST_ASSERT_EQUAL(3, b.pushes.size());
  TEST_ASSERT_EQUAL_UINT8(bt::toAbsolute(12), b.pushes.back());
  // a new session: MAIN's level again
  b.session = true;
  s.tick(b, true, false, 12, 600);
  TEST_ASSERT_EQUAL(4, b.pushes.size());
}

void test_volume_sync_line() {
  FakeBt b;
  bt::VolumeSync s;
  auto r = s.tick(b, true, true, 40, 0);
  TEST_ASSERT_TRUE(r.pushed);
  TEST_ASSERT_EQUAL_UINT8(127, b.pushes.back());
  // the phone lowers its slider: MAIN's level stays, 127 goes back
  b.peer = true;
  b.peerVol = 20;
  r = s.tick(b, true, true, 40, 200);
  TEST_ASSERT_FALSE(r.apply);
  TEST_ASSERT_EQUAL(2, b.pushes.size());
  TEST_ASSERT_EQUAL_UINT8(127, b.pushes.back());
  // its echo of 127 ends it (no loop)
  b.peer = true;
  b.peerVol = 127;
  s.tick(b, true, true, 40, 400);
  s.tick(b, true, true, 40, 800);
  TEST_ASSERT_EQUAL(2, b.pushes.size());
}

// --- UI state ---------------------------------------------------------------------------------

void test_bt_ui_state() {
  bt::LinkView v;
  bt::StreamView st;
  TEST_ASSERT_EQUAL(ui::BtUiState::Unavailable, ui::btUiState(v, false, st));
  TEST_ASSERT_EQUAL(ui::BtUiState::Waiting, ui::btUiState(v, true, st));
  v.connected = true;
  v.state = ModuleState::Connected;
  TEST_ASSERT_EQUAL(ui::BtUiState::Connected, ui::btUiState(v, true, st));
  v.state = ModuleState::Playing;
  st.route = true;
  TEST_ASSERT_EQUAL(ui::BtUiState::Switching, ui::btUiState(v, true, st));
  st.applied = true;
  TEST_ASSERT_EQUAL(ui::BtUiState::Playing, ui::btUiState(v, true, st));
  v.state = ModuleState::Paused;
  TEST_ASSERT_EQUAL(ui::BtUiState::Paused, ui::btUiState(v, true, st));
}

}  // namespace

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_link_identifies_and_requests_unity_pcm);
  RUN_TEST(test_link_byte_by_byte_equals_whole);
  RUN_TEST(test_link_rejects_garbage_and_overlong);
  RUN_TEST(test_link_drops_stale_partial_line);
  RUN_TEST(test_link_no_reply_becomes_absent_and_keeps_probing);
  RUN_TEST(test_link_incompatible_module);
  RUN_TEST(test_link_status_without_end_times_out);
  RUN_TEST(test_link_metadata_burst_and_clipping);
  RUN_TEST(test_link_never_stores_names);
  RUN_TEST(test_link_reboot_clears_state);
  RUN_TEST(test_link_rate_before_connected);
  RUN_TEST(test_link_keepalive_and_loss);
  RUN_TEST(test_link_commands);
  RUN_TEST(test_volume_mapping);
  RUN_TEST(test_sources_listing);
  RUN_TEST(test_phone_connect_never_switches);
  RUN_TEST(test_switch_radio_to_bt_and_back);
  RUN_TEST(test_back_to_radio_timeout_and_no_resume_when_stopped);
  RUN_TEST(test_disconnect_keeps_bt_and_reconnect_restarts_route);
  RUN_TEST(test_pcm_priming_and_format);
  RUN_TEST(test_pcm_gap_ends_burst_and_reprimes);
  RUN_TEST(test_pcm_ring_is_bounded);
  RUN_TEST(test_pcm_drift_correction);
  RUN_TEST(test_volume_sync_local_output);
  RUN_TEST(test_volume_sync_line);
  RUN_TEST(test_bt_ui_state);
  return UNITY_END();
}
