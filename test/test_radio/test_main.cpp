// Host test (M3b-2): radio stations and playback.
//  - station_list: name/URL validation, limits, ids, CRUD, order, VXST encode/decode, CRC,
//    version, corrupt files;
//  - station_store: no write on load, atomic save, faults, rejected file kept, factory reset;
//  - radio_player over the real Controller + Engine and a fake backend: play/resume/stop, edge
//    cases, delete/update of the active station, bursts (one stream), threads (selection and
//    level: test/test_selection, test/test_levels);
//  - API (Router with a real AuthService, memory FS, fake clock): auth/CSRF/origin matrix for
//    every new route, validation without writes, URLs only for the administrator.
#include <unity.h>

#include <atomic>
#include <cstring>
#include <string>
#include <thread>
#include <vector>

#include "api/api_v2.h"
#include "app/mechanisms.h"
#include "audio/audio_control.h"
#include "audio/audio_engine.h"
#include "auth/auth_service.h"
#include "board/board.h"
#include "config/crc32.h"
#include "audio/level_control.h"
#include "config/settings_store.h"
#include "config/user_settings.h"
#include "core/selection_session.h"
#include "radio/radio_player.h"
#include "radio/station_list.h"
#include "radio/station_store.h"
#include "support/memory_fs.h"
#include "support/pbkdf2_ref.h"

using namespace voxone;
using radio::StationError;

void setUp() {}
void tearDown() {}

namespace {

constexpr const char* kTokenUrl = "https://radio.example:8443/live/stream.mp3?token=s3cr3tTOKEN";
constexpr const char* kUrlA = "http://a.example/a.mp3";
constexpr const char* kUrlB = "https://b.example/b.aac";
constexpr const char* kUrlC = "http://c.example:8000/c.m3u8";

const char* err(StationError e) { return radio::stationErrorId(e); }

// CRC as in the VXST header: bytes 0..11, then the payload.
uint32_t fileCrc(const std::string& f) {
  const auto* p = reinterpret_cast<const uint8_t*>(f.data());
  return config::crc32(p + 16, f.size() - 16, config::crc32(p, 12));
}

// ---- fake audio backend (as in test_audio) ----
struct FakeBackend : audio::AudioBackend {
  audio::BackendStatus st;
  std::atomic<int> connects{0};
  std::atomic<int> overlaps{0};
  int lastVolume = -1;
  std::string lastUrl;
  bool connect(const char* url) override {
    ++connects;
    if (st.running) ++overlaps;
    lastUrl = url;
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
    std::strcpy(st.codec, "MP3");
  }
};

struct AudioRig {
  FakeBackend be;
  audio::Engine engine{be, audio::WatchdogConfig{}, [] { return true; }, [](const char*) {}};
  audio::Controller ctl{engine};
  radio::ControllerPort port{ctl};
  uint32_t t = 0;
  // One owner-task iteration: requests, a decoded frame, the engine tick.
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
  uint32_t A = 0, B = 0, C = 0;
  PlayerRig() {
    store.load();
    A = store.add("Alfa", kUrlA).id;
    B = store.add("Beta", kUrlB).id;
    C = store.add("Gamma", kUrlC).id;
  }
};

}  // namespace

// ---------------------------------------------------------------- station_list

void test_name_rules() {
  for (const char* ok : {"a", "Radio Nowy Świat", "Jedynka · PR1", "\xf0\x9f\x93\xbb radio", "A  B"}) {
    TEST_ASSERT_EQUAL_STRING_MESSAGE("ok", err(radio::checkName(ok)), ok);
  }
  TEST_ASSERT_EQUAL_STRING("ok", err(radio::checkName(std::string(radio::kNameMaxBytes, 'x'))));
  TEST_ASSERT_EQUAL_STRING("invalid_name", err(radio::checkName(std::string(radio::kNameMaxBytes + 1, 'x'))));
  // 32 two-byte characters = 64 bytes ok; one more byte is too long.
  std::string pl;
  for (int i = 0; i < 32; ++i) pl += "\xc5\x82";
  TEST_ASSERT_EQUAL_STRING("ok", err(radio::checkName(pl)));
  TEST_ASSERT_EQUAL_STRING("invalid_name", err(radio::checkName(pl + "x")));
  for (const char* bad : {"", " a", "a ", " ", "a\tb", "a\nb", "a\x7f", "\xc2\x85", "\xff", "\xc0\x80", "\xe2\x82",
                          "\xed\xa0\x80", "\xf4\x90\x80\x80"}) {
    TEST_ASSERT_EQUAL_STRING_MESSAGE("invalid_name", err(radio::checkName(bad)), bad);
  }
}

void test_url_rules() {
  for (const char* ok : {"http://a", "https://st01.example.de/x/y.opus", "http://a.example:8000/live?x=1&token=abc",
                         "http://192.0.2.7:8080/", "http://[2001:db8::1]:8000/s", "https://h_x.example/#f",
                         kTokenUrl}) {
    TEST_ASSERT_EQUAL_STRING_MESSAGE("ok", err(radio::checkUrl(ok)), ok);
  }
  for (const char* cred : {"http://user:pass@a.example/x", "http://user@a.example", "https://:pw@a.example/",
                           "http://a.example@evil.example/"}) {
    TEST_ASSERT_EQUAL_STRING_MESSAGE("url_credentials", err(radio::checkUrl(cred)), cred);
  }
  for (const char* bad : {"", "ftp://a", "HTTP://a", "http://", "http:///x", "http://a b", "http://a:0/",
                          "http://a:65536", "http://a:080", "http://a:x", "http://a:", "http://a!b/", "http://.a/",
                          "http://-a/", "http://a\\b", "http://[zz::1]/", "http://[::1]x/", "javascript:alert(1)",
                          "http://\xc5\x82\xc3\xb3" "d\xc5\xba.pl/"}) {
    TEST_ASSERT_EQUAL_STRING_MESSAGE("invalid_url", err(radio::checkUrl(bad)), bad);
  }
  std::string url = "http://a.example/" + std::string(radio::kUrlMaxBytes - 17, 'p');
  TEST_ASSERT_EQUAL_STRING("ok", err(radio::checkUrl(url)));
  TEST_ASSERT_EQUAL_STRING("invalid_url", err(radio::checkUrl(url + "p")));
}

void test_list_ids_crud_and_order() {
  radio::StationList l;
  uint32_t a = 0, b = 0, c = 0;
  TEST_ASSERT_EQUAL_STRING("ok", err(l.add("A", kUrlA, &a)));
  TEST_ASSERT_EQUAL_STRING("ok", err(l.add("B", kUrlB, &b)));
  TEST_ASSERT_EQUAL_UINT32(1, a);
  TEST_ASSERT_EQUAL_UINT32(2, b);
  TEST_ASSERT_EQUAL_STRING("duplicate_url", err(l.add("A2", kUrlA)));
  TEST_ASSERT_EQUAL_STRING("invalid_url", err(l.add("X", "ftp://x")));
  TEST_ASSERT_EQUAL_STRING("invalid_name", err(l.add("", "http://x")));
  TEST_ASSERT_EQUAL(2, l.size());
  // Rename / new URL keep the id; a no-op reports unchanged.
  const std::string n = "A renamed";
  bool changed = false;
  TEST_ASSERT_EQUAL_STRING("ok", err(l.update(a, &n, nullptr, nullptr, &changed)));
  TEST_ASSERT_TRUE(changed);
  TEST_ASSERT_EQUAL_STRING("A renamed", l.find(a)->name.c_str());
  TEST_ASSERT_EQUAL_STRING("ok", err(l.update(a, &n, nullptr, nullptr, &changed)));
  TEST_ASSERT_FALSE(changed);
  const std::string dup = kUrlB;
  TEST_ASSERT_EQUAL_STRING("duplicate_url", err(l.update(a, nullptr, &dup, nullptr)));
  const std::string own = kUrlA;  // its own URL is not a duplicate
  TEST_ASSERT_EQUAL_STRING("ok", err(l.update(a, nullptr, &own, nullptr, &changed)));
  TEST_ASSERT_FALSE(changed);
  TEST_ASSERT_EQUAL_STRING("station_not_found", err(l.update(99, &n, nullptr, nullptr)));
  // Ids are never reused, even after deleting the newest entry.
  TEST_ASSERT_EQUAL_STRING("ok", err(l.remove(b)));
  TEST_ASSERT_EQUAL_STRING("station_not_found", err(l.remove(b)));
  TEST_ASSERT_EQUAL_STRING("ok", err(l.add("B again", kUrlB, &b)));
  TEST_ASSERT_EQUAL_UINT32(3, b);
  TEST_ASSERT_EQUAL_STRING("ok", err(l.add("C", kUrlC, &c)));
  // Order: move C to the front, then A to the end.
  int64_t pos = 0;
  TEST_ASSERT_EQUAL_STRING("ok", err(l.update(c, nullptr, nullptr, &pos, &changed)));
  TEST_ASSERT_TRUE(changed);
  pos = 2;
  TEST_ASSERT_EQUAL_STRING("ok", err(l.update(a, nullptr, nullptr, &pos)));
  TEST_ASSERT_EQUAL_UINT32(c, l.items()[0].id);
  TEST_ASSERT_EQUAL_UINT32(b, l.items()[1].id);
  TEST_ASSERT_EQUAL_UINT32(a, l.items()[2].id);
  for (int64_t badPos : {int64_t{-1}, int64_t{3}, int64_t{1000000}}) {
    TEST_ASSERT_EQUAL_STRING("invalid_position", err(l.update(a, nullptr, nullptr, &badPos)));
  }
  // An invalid field leaves the entry untouched even if another field is valid.
  const std::string bad = "ftp://x";
  TEST_ASSERT_EQUAL_STRING("invalid_url", err(l.update(a, &n, &bad, nullptr)));
}

void test_list_limit() {
  radio::StationList l;
  for (size_t i = 0; i < radio::kMaxStations; ++i) {
    TEST_ASSERT_EQUAL_STRING("ok", err(l.add("S" + std::to_string(i), "http://s" + std::to_string(i) + ".example/")));
  }
  TEST_ASSERT_EQUAL_STRING("stations_full", err(l.add("one more", "http://more.example/")));
  TEST_ASSERT_EQUAL(radio::kMaxStations, l.size());
  // The largest possible list fits the declared maximum.
  radio::StationList big;
  for (size_t i = 0; i < radio::kMaxStations; ++i) {
    std::string url = "http://h" + std::to_string(i) + ".example/";
    url += std::string(radio::kUrlMaxBytes - url.size(), 'u');
    TEST_ASSERT_EQUAL_STRING("ok", err(big.add(std::string(radio::kNameMaxBytes, 'n'), url)));
  }
  const std::string file = radio::encodeStations(big);
  TEST_ASSERT_TRUE(file.size() <= radio::kMaxFileSize);
  radio::StationList back;
  TEST_ASSERT_EQUAL_STRING("ok", radio::stationDecodeId(radio::decodeStations(file, back)));
  TEST_ASSERT_TRUE(back == big);
}

void test_codec_roundtrip_and_errors() {
  radio::StationList l;
  l.add("Zażółć gęślą", kTokenUrl);
  l.add("B", kUrlB);
  l.add("C", kUrlC);
  l.remove(3);  // next stays 4
  const std::string f = radio::encodeStations(l);
  TEST_ASSERT_TRUE(f == radio::encodeStations(l));  // canonical
  TEST_ASSERT_EQUAL_MEMORY("VXST", f.data(), 4);
  radio::StationList back;
  TEST_ASSERT_EQUAL_STRING("ok", radio::stationDecodeId(radio::decodeStations(f, back)));
  TEST_ASSERT_TRUE(back == l);
  TEST_ASSERT_EQUAL_UINT32(4, back.nextId());

  auto decode = [](const std::string& file) {
    radio::StationList out;
    out.add("left over", "http://left.example/");
    const char* id = radio::stationDecodeId(radio::decodeStations(file, out));
    TEST_ASSERT_TRUE(out.empty());  // cleared on any error
    return std::string(id);
  };
  TEST_ASSERT_EQUAL_STRING("truncated", decode(f.substr(0, 10)).c_str());
  TEST_ASSERT_EQUAL_STRING("truncated", decode(f.substr(0, f.size() - 1)).c_str());
  TEST_ASSERT_EQUAL_STRING("trailing_data", decode(f + "x").c_str());
  std::string m = f;
  m[0] = 'Y';
  TEST_ASSERT_EQUAL_STRING("bad_magic", decode(m).c_str());
  m = f;
  m[4] = 2;
  TEST_ASSERT_EQUAL_STRING("unsupported_version", decode(m).c_str());
  m = f;
  m[6] = 17;
  TEST_ASSERT_EQUAL_STRING("bad_header", decode(m).c_str());
  m = f;
  m[f.size() - 2] ^= 0x20;
  TEST_ASSERT_EQUAL_STRING("crc_mismatch", decode(m).c_str());
  m = f;
  m[8] = '\xff';
  m[9] = '\xff';
  TEST_ASSERT_EQUAL_STRING("too_large", decode(m).c_str());

  // Valid header + CRC around a bad payload: built through a list with a forged payload.
  auto withPayload = [&](const std::string& payload) {
    std::string file = f.substr(0, 16) + payload;
    const uint32_t len = static_cast<uint32_t>(payload.size());
    for (int i = 0; i < 4; ++i) file[8 + i] = static_cast<char>((len >> (8 * i)) & 0xFF);
    const uint32_t crc = fileCrc(file);  // valid CRC: the payload checks are what is tested
    for (int i = 0; i < 4; ++i) file[12 + i] = static_cast<char>((crc >> (8 * i)) & 0xFF);
    return decode(file);
  };
  TEST_ASSERT_EQUAL_STRING("bad_structure", withPayload("").c_str());
  TEST_ASSERT_EQUAL_STRING("bad_structure", withPayload("next=1").c_str());          // no newline
  TEST_ASSERT_EQUAL_STRING("bad_structure", withPayload("nxt=1\n").c_str());
  TEST_ASSERT_EQUAL_STRING("bad_structure", withPayload("next=0\n").c_str());
  TEST_ASSERT_EQUAL_STRING("bad_structure", withPayload("next=2\n1\thttp://a\n").c_str());   // missing name
  TEST_ASSERT_EQUAL_STRING("bad_structure", withPayload("next=2\n1\thttp://a\t\n").c_str()); // empty name
  TEST_ASSERT_EQUAL_STRING("bad_structure", withPayload("next=2\n01\thttp://a\tA\n").c_str());
  TEST_ASSERT_EQUAL_STRING("bad_structure", withPayload("next=1\n1\thttp://a\tA\n").c_str());  // next <= id
  TEST_ASSERT_EQUAL_STRING("bad_structure",
                           withPayload("next=3\n1\thttp://a\tA\n1\thttp://b\tB\n").c_str());  // duplicate id
  TEST_ASSERT_EQUAL_STRING("bad_structure",
                           withPayload("next=3\n1\thttp://a\tA\n2\thttp://a\tB\n").c_str());  // duplicate URL
  TEST_ASSERT_EQUAL_STRING("bad_structure", withPayload("next=2\n1\tftp://a\tA\n").c_str());
  TEST_ASSERT_EQUAL_STRING("bad_structure", withPayload("next=2\n1\thttp://u:p@a\tA\n").c_str());
  TEST_ASSERT_EQUAL_STRING("bad_structure", withPayload("next=2\n1\thttp://a\tA\tB\n").c_str());  // tab in name
  TEST_ASSERT_EQUAL_STRING("bad_structure", withPayload("next=2\n1\thttp://a\t\xff\n").c_str());
  TEST_ASSERT_EQUAL_STRING("bad_structure", withPayload("next=2\n\n").c_str());
  std::string many = "next=100\n";
  for (int i = 1; i <= 65; ++i) many += std::to_string(i) + "\thttp://s" + std::to_string(i) + "\tS\n";
  TEST_ASSERT_EQUAL_STRING("bad_structure", withPayload(many).c_str());
  TEST_ASSERT_EQUAL_STRING("ok", withPayload("next=7\n").c_str());  // empty list, ids continue at 7
}

// ---------------------------------------------------------------- station_store

void test_store_load_never_writes_and_saves_atomically() {
  test::MemoryFs fs;
  radio::StationStore s(&fs, "/voxone");
  fs.files["/voxone/stations.tmp"] = "leftover";
  s.load();
  TEST_ASSERT_EQUAL_STRING("empty", radio::storeLoadId(s.loadStatus()));
  TEST_ASSERT_EQUAL(0, fs.writes);
  TEST_ASSERT_EQUAL(0, fs.files.count("/voxone/stations.tmp"));
  TEST_ASSERT_EQUAL(0, fs.files.count("/voxone/stations.bin"));

  const radio::StoreOutcome a = s.add("Alfa", kTokenUrl);
  TEST_ASSERT_EQUAL_STRING("changed", radio::storeResultId(a.result));
  TEST_ASSERT_EQUAL_UINT32(1, a.id);
  TEST_ASSERT_EQUAL(1, fs.files.count("/voxone/stations.bin"));
  TEST_ASSERT_EQUAL(0, fs.files.count("/voxone/stations.tmp"));
  const int writes = fs.writes;
  // Errors and no-ops write nothing.
  TEST_ASSERT_EQUAL_STRING("invalid", radio::storeResultId(s.add("", kUrlA).result));
  TEST_ASSERT_EQUAL_STRING("duplicate_url", err(s.add("dup", kTokenUrl).error));
  const std::string same = "Alfa";
  TEST_ASSERT_EQUAL_STRING("unchanged", radio::storeResultId(s.update(1, &same, nullptr, nullptr).result));
  TEST_ASSERT_EQUAL_STRING("station_not_found", err(s.remove(7).error));
  TEST_ASSERT_EQUAL(writes, fs.writes);

  radio::StationStore again(&fs, "/voxone");
  again.load();
  TEST_ASSERT_EQUAL_STRING("ok", radio::storeLoadId(again.loadStatus()));
  TEST_ASSERT_TRUE(again.list() == s.list());
}

void test_store_faults_leave_file_and_list() {
  test::MemoryFs fs;
  radio::StationStore s(&fs, "/voxone");
  s.load();
  s.add("Alfa", kUrlA);
  const auto files = fs.files;
  const radio::StationList before = s.list();
  fs.writePrefixOnFail = 5;  // power loss during the temp write
  TEST_ASSERT_EQUAL_STRING("storage_failed", radio::storeResultId(s.add("Beta", kUrlB).result));
  fs.failRename = true;
  TEST_ASSERT_EQUAL_STRING("storage_failed", radio::storeResultId(s.add("Beta", kUrlB).result));
  fs.corruptRead = true;  // read-back mismatch
  TEST_ASSERT_EQUAL_STRING("storage_failed", radio::storeResultId(s.remove(1).result));
  TEST_ASSERT_TRUE(fs.files == files);
  TEST_ASSERT_TRUE(s.list() == before);
  TEST_ASSERT_EQUAL_STRING("changed", radio::storeResultId(s.add("Beta", kUrlB).result));  // works again

  radio::StationStore none(nullptr, "/voxone");
  none.load();
  TEST_ASSERT_EQUAL_STRING("storage_unavailable", radio::storeLoadId(none.loadStatus()));
  TEST_ASSERT_EQUAL_STRING("storage_unavailable", radio::storeResultId(none.add("A", kUrlA).result));
  test::MemoryFs broken;
  broken.failRead = true;
  radio::StationStore rf(&broken, "/voxone");
  rf.load();
  TEST_ASSERT_EQUAL_STRING("read_failed", radio::storeLoadId(rf.loadStatus()));
}

void test_store_corrupt_file_is_kept_as_evidence() {
  test::MemoryFs fs;
  {
    radio::StationStore s(&fs, "/voxone");
    s.load();
    s.add("Alfa", kUrlA);
  }
  std::string bad = fs.files["/voxone/stations.bin"];
  bad[bad.size() - 3] ^= 0x01;
  fs.files["/voxone/stations.bin"] = bad;
  radio::StationStore s(&fs, "/voxone");
  const int writesBefore = fs.writes;
  s.load();
  TEST_ASSERT_EQUAL_STRING("rejected", radio::storeLoadId(s.loadStatus()));
  TEST_ASSERT_EQUAL_STRING("crc_mismatch", radio::stationDecodeId(s.decodeError()));
  TEST_ASSERT_TRUE(s.list().empty());
  TEST_ASSERT_EQUAL(writesBefore, fs.writes);  // load wrote nothing
  TEST_ASSERT_TRUE(fs.files["/voxone/stations.bin"] == bad);
  // The first change moves the bad file aside, then writes the new list.
  TEST_ASSERT_EQUAL_STRING("changed", radio::storeResultId(s.add("Beta", kUrlB).result));
  TEST_ASSERT_TRUE(fs.files["/voxone/stations.rejected"] == bad);
  TEST_ASSERT_EQUAL_STRING("ok", radio::storeLoadId(s.loadStatus()));
  // Oversized file: rejected without reading it into memory.
  fs.files["/voxone/stations.bin"] = std::string(radio::kMaxFileSize + 1, 'x');
  s.load();
  TEST_ASSERT_EQUAL_STRING("too_large", radio::stationDecodeId(s.decodeError()));
  // Factory reset removes file, temp and evidence.
  fs.files["/voxone/stations.tmp"] = "t";
  TEST_ASSERT_TRUE(s.factoryReset());
  for (const char* f : {"/voxone/stations.bin", "/voxone/stations.tmp", "/voxone/stations.rejected"}) {
    TEST_ASSERT_EQUAL_MESSAGE(0, fs.files.count(f), f);
  }
  TEST_ASSERT_TRUE(s.list().empty());
  TEST_ASSERT_EQUAL_STRING("empty", radio::storeLoadId(s.loadStatus()));
}

// ---------------------------------------------------------------- radio_player

void test_play_is_accepted_then_confirmed_by_the_audio_state() {
  PlayerRig r;
  const radio::PlayOutcome o = r.player.play(r.B);
  TEST_ASSERT_EQUAL_STRING("accepted", radio::playStatusId(o.status));
  TEST_ASSERT_EQUAL_UINT32(1, o.ticket);
  TEST_ASSERT_EQUAL_UINT32(r.B, o.stationId);
  // Accepted is not playing: nothing reached the engine yet.
  TEST_ASSERT_EQUAL_STRING("idle", audio::stateId(r.a.snap().state));
  TEST_ASSERT_EQUAL(0, r.a.be.connects.load());
  TEST_ASSERT_EQUAL_UINT32(r.B, r.player.activeStation());  // pending request counts as active
  r.a.ctl.step(10, false);
  TEST_ASSERT_EQUAL_STRING("connecting", audio::stateId(r.a.snap().state));
  TEST_ASSERT_TRUE(r.a.snap().requestsApplied >= o.ticket);
  r.a.step();
  const audio::Snapshot s = r.a.snap();
  TEST_ASSERT_EQUAL_STRING("playing", audio::stateId(s.state));
  TEST_ASSERT_EQUAL_UINT32(r.B, s.sourceTag);
  TEST_ASSERT_EQUAL_STRING(kUrlB, r.a.be.lastUrl.c_str());
  // The public JSON names the station but never its URL.
  const std::string j = api::audioJson(s, "Beta");
  TEST_ASSERT_TRUE(j.find("\"radio\":{\"stationId\":2,\"stationName\":\"Beta\",\"temporary\":false}") != std::string::npos);
  TEST_ASSERT_TRUE(j.find("b.example") == std::string::npos);
}

void test_play_edges() {
  PlayerRig r;
  TEST_ASSERT_EQUAL_STRING("station_not_found", radio::playStatusId(r.player.play(99).status));
  TEST_ASSERT_EQUAL_STRING("accepted", radio::playStatusId(r.player.play(r.A).status));
  TEST_ASSERT_EQUAL_STRING("unchanged", radio::playStatusId(r.player.play(r.A).status));  // still pending
  r.a.step();
  TEST_ASSERT_EQUAL_STRING("unchanged", radio::playStatusId(r.player.play(r.A).status));  // playing
  TEST_ASSERT_EQUAL_UINT32(1, r.a.snap().session);
  // After a permanent error the same station starts a new session.
  r.a.be.st.running = false;
  r.a.be.st.httpStatus = 404;
  r.a.step();
  TEST_ASSERT_EQUAL_STRING("error", audio::stateId(r.a.snap().state));
  TEST_ASSERT_EQUAL_STRING("accepted", radio::playStatusId(r.player.play(r.A).status));
  r.a.step();
  TEST_ASSERT_EQUAL_UINT32(2, r.a.snap().session);
  // stop: playing -> accepted; idle -> unchanged (nothing queued).
  TEST_ASSERT_EQUAL_STRING("accepted", radio::playStatusId(r.player.stop().status));
  r.a.step();
  TEST_ASSERT_EQUAL_STRING("idle", audio::stateId(r.a.snap().state));
  TEST_ASSERT_EQUAL_UINT32(0, r.a.snap().sourceTag);
  TEST_ASSERT_EQUAL_UINT32(0, r.player.activeStation());
  const uint32_t accepted = r.a.snap().requestsAccepted;
  TEST_ASSERT_EQUAL_STRING("unchanged", radio::playStatusId(r.player.stop().status));
  r.a.step();
  TEST_ASSERT_EQUAL_UINT32(accepted, r.a.snap().requestsAccepted);
  // PLAY without a station resumes the station played last (a new LIVE session).
  const radio::PlayOutcome res = r.player.resume();
  TEST_ASSERT_EQUAL_STRING("accepted", radio::playStatusId(res.status));
  TEST_ASSERT_EQUAL_UINT32(r.A, res.stationId);
  r.a.step();
  TEST_ASSERT_EQUAL_UINT32(3, r.a.snap().session);
}

// M4a: next/previous are selection moves (no wrap, no audio request); the detailed rules live in
// test/test_selection. Here: they never reach the Controller, whatever the station list.
void test_next_previous_do_not_play() {
  PlayerRig r;
  for (int i = 0; i < 5; ++i) {
    r.player.move(core::Source::Radio, 1, 0, 10000);
    r.player.move(core::Source::Radio, -1, 0, 10000);
  }
  r.a.step();
  TEST_ASSERT_EQUAL_UINT32(0, r.a.snap().requestsAccepted);
  TEST_ASSERT_EQUAL(0, r.a.be.connects.load());
  TEST_ASSERT_EQUAL_UINT32(0, r.player.activeStation());
  TEST_ASSERT_EQUAL_UINT32(r.A, r.player.selection(core::Source::Radio, 0, 10000).stationId);
  PlayerRig one;
  one.store.remove(one.A);
  one.store.remove(one.B);
  one.store.remove(one.C);
  TEST_ASSERT_EQUAL_STRING("no_stations",
                           radio::selectStatusId(one.player.move(core::Source::Radio, 1, 0, 10000).status));
}

void test_burst_opens_one_stream() {
  PlayerRig r;
  // Three play requests before the owner task runs: tickets 1..3, one connect (the last).
  const radio::PlayOutcome n1 = r.player.play(r.A);
  const radio::PlayOutcome n2 = r.player.play(r.B);
  const radio::PlayOutcome n3 = r.player.play(r.C);
  TEST_ASSERT_EQUAL_UINT32(r.A, n1.stationId);
  TEST_ASSERT_EQUAL_UINT32(r.B, n2.stationId);  // the cursor follows the requests, not the engine
  TEST_ASSERT_EQUAL_UINT32(r.C, n3.stationId);
  TEST_ASSERT_EQUAL_UINT32(3, n3.ticket);
  r.a.step();
  TEST_ASSERT_EQUAL(1, r.a.be.connects.load());
  TEST_ASSERT_EQUAL_STRING(kUrlC, r.a.be.lastUrl.c_str());
  TEST_ASSERT_EQUAL_UINT32(2, r.a.ctl.superseded());
  TEST_ASSERT_EQUAL_UINT32(1, r.a.snap().session);
  TEST_ASSERT_EQUAL_UINT32(r.C, r.a.snap().sourceTag);
  // Queue full: busy, nothing changes (the cursor stays at the last accepted station).
  for (int i = 0; i < 4; ++i) r.a.ctl.requestStop();
  const radio::PlayOutcome busy = r.player.play(r.A);
  TEST_ASSERT_EQUAL_STRING("busy", radio::playStatusId(busy.status));
  TEST_ASSERT_EQUAL_UINT32(r.C, r.player.cursor());
  TEST_ASSERT_EQUAL_STRING("busy", radio::playStatusId(r.player.stop().status));
  TEST_ASSERT_EQUAL_STRING("unchanged", radio::playStatusId(r.player.resume().status));  // C is live
}

void test_delete_and_update_of_the_active_station() {
  PlayerRig r;
  r.player.play(r.B);
  TEST_ASSERT_EQUAL_UINT32(r.B, r.player.activeStation());  // pending
  r.a.step();
  TEST_ASSERT_EQUAL_UINT32(r.B, r.player.activeStation());  // playing
  // A new URL of the playing station does not restart the stream; the next play uses it.
  const std::string url = "http://b2.example/new.mp3";
  TEST_ASSERT_EQUAL_STRING("changed", radio::storeResultId(r.store.update(r.B, nullptr, &url, nullptr).result));
  r.a.step();
  TEST_ASSERT_EQUAL(1, r.a.be.connects.load());
  TEST_ASSERT_EQUAL_STRING("playing", audio::stateId(r.a.snap().state));
  r.player.stop();
  r.a.step();
  r.player.play(r.B);
  r.a.step();
  TEST_ASSERT_EQUAL_STRING(url.c_str(), r.a.be.lastUrl.c_str());
  // Deleting the station played last while idle: nothing to resume, the selection starts at the
  // first entry.
  r.player.stop();
  r.a.step();
  TEST_ASSERT_EQUAL_UINT32(0, r.player.activeStation());
  r.store.remove(r.B);
  TEST_ASSERT_EQUAL_STRING("no_media", radio::playStatusId(r.player.resume().status));
  TEST_ASSERT_EQUAL_UINT32(r.A, r.player.browse(core::Source::Radio, 0, 10000).selection.stationId);
  // A stream started elsewhere (bench console, tag 0) is not a radio station, but stop stops it.
  PlayerRig c;
  c.a.ctl.requestPlay("http://console.example/x.mp3");
  c.a.step();
  TEST_ASSERT_EQUAL_UINT32(0, c.player.activeStation());
  TEST_ASSERT_EQUAL_STRING("accepted", radio::playStatusId(c.player.stop().status));
  c.a.step();
  TEST_ASSERT_EQUAL_STRING("idle", audio::stateId(c.a.snap().state));
  // No audio service: every action reports audio_unavailable.
  test::MemoryFs fs;
  radio::StationStore st(&fs, "/voxone");
  radio::RadioPlayer none(st, nullptr);
  TEST_ASSERT_FALSE(none.available());
  TEST_ASSERT_EQUAL_STRING("audio_unavailable", radio::playStatusId(none.play(1).status));
  TEST_ASSERT_EQUAL_STRING("audio_unavailable", radio::playStatusId(none.resume().status));
  TEST_ASSERT_EQUAL_UINT32(0, none.activeStation());
}

void test_threads_one_stream_and_consistent_state() {
  PlayerRig r;
  std::atomic<bool> done{false};
  std::atomic<uint32_t> bad{0};
  std::thread owner([&] {
    while (!done.load()) {
      r.a.step();
      const audio::Snapshot s = r.a.snap();
      if (s.sourceTag != 0 && s.sourceTag != r.A && s.sourceTag != r.B && s.sourceTag != r.C) ++bad;
      if (s.requestsApplied > s.requestsAccepted) ++bad;
      std::this_thread::yield();
    }
    r.a.step();
  });
  std::vector<std::thread> clients;
  for (int c = 0; c < 4; ++c) {
    clients.emplace_back([&, c] {
      for (int i = 0; i < 300; ++i) {
        radio::PlayOutcome o;
        const uint32_t now = static_cast<uint32_t>(i);
        switch ((i + c) % 6) {
          case 0:
            o = r.player.play(i % 2 ? r.A : r.C);
            break;
          case 1: {
            // The view returned with the result is taken under the same lock; a separate
            // selection() read could already see another client's move.
            const radio::SelectOutcome m = r.player.move(core::Source::Radio, 1, now, 10000);
            if (m.status != radio::SelectStatus::Moved && m.selection.stationId != r.C) {
              ++bad;  // an edge is only possible on the last station
            }
            break;
          }
          case 2:
            r.player.move(core::Source::Radio, -1, now, 10000);
            break;
          case 3:
            o = r.player.stop();
            break;
          case 4:
            o = r.player.confirm(core::Source::Radio, now, 10000);
            break;
          default:
            o = r.player.resume();
            break;
        }
        if (o.status == radio::PlayStatus::NotFound || o.status == radio::PlayStatus::NoStations ||
            o.status == radio::PlayStatus::Unsupported) {
          ++bad;
        }
        const uint32_t active = r.player.activeStation();
        if (active != 0 && active != r.A && active != r.B && active != r.C) ++bad;
      }
    });
  }
  for (auto& t : clients) t.join();
  done = true;
  owner.join();
  TEST_ASSERT_EQUAL_UINT32(0, bad.load());
  TEST_ASSERT_EQUAL(0, r.a.be.overlaps.load());  // never two open streams
  const audio::Snapshot s = r.a.snap();
  TEST_ASSERT_EQUAL_UINT32(s.requestsAccepted, s.requestsApplied);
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
                   &levels};
  api::Router router{src};
  std::string sid, csrf, sid2, csrf2;

  ApiRig() {
    settings.load();
    auth.begin();
    stations.load();
    user.load();
    levels.begin(now, false);  // no ticket: the request counters below start at 0
    auth.issueSetupCode(now);
    TEST_ASSERT_TRUE(auth.setup(auth.setupCodeDisplay(now), "a long test passphrase", 7, now).status ==
                     auth::AuthStatus::Ok);
    sid = auth.login("a long test passphrase", 7, now).sessionId;
    csrf = auth.view(sid, now).csrf;
    sid2 = auth.login("a long test passphrase", 8, now).sessionId;
    csrf2 = auth.view(sid2, now).csrf;
  }

  struct Who {
    const char* cookie;  // nullptr = none
    const char* csrf;    // nullptr = none
  };

  api::Response call(const char* method, const std::string& path, const std::string& body = std::string(),
                     const std::string* cookieSid = nullptr, const std::string* csrfTok = nullptr,
                     const char* type = "application/json", const char* origin = nullptr) {
    net::HttpRequest q;
    q.method = method;
    q.path = path;
    q.headers.emplace_back("host", "192.0.2.1");
    if (type != nullptr && !body.empty()) q.headers.emplace_back("content-type", type);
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
};

std::string code(const api::Response& r) {
  const size_t at = r.body.find("\"code\":\"");
  if (at == std::string::npos) return {};
  return r.body.substr(at + 8, r.body.find('"', at + 8) - at - 8);
}

}  // namespace

void test_api_auth_matrix_for_every_new_route() {
  ApiRig r;
  TEST_ASSERT_EQUAL(201, r.admin("POST", "/api/v2/stations", "{\"name\":\"Alfa\",\"url\":\"http://a.example/\"}").status);
  const auto files = r.fs.files;
  struct Case {
    const char* method;
    const char* path;
    const char* body;
  };
  const Case writes[] = {
      {"POST", "/api/v2/stations", "{\"name\":\"X\",\"url\":\"http://x.example/\"}"},
      {"PATCH", "/api/v2/stations/1", "{\"name\":\"Y\"}"},
      {"DELETE", "/api/v2/stations/1", ""},
      {"POST", "/api/v2/playback", "{\"action\":\"play\",\"stationId\":1}"},
      {"POST", "/api/v2/playback", "{\"action\":\"volume\",\"volume\":50}"},
      {"POST", "/api/v2/playback", "{\"action\":\"next\"}"},
      {"POST", "/api/v2/playback", "{\"action\":\"confirm\"}"},
      {"POST", "/api/v2/playback", "{\"action\":\"mute\",\"muted\":true}"},
      {"POST", "/api/v2/playback", "{\"action\":\"play\"}"},
      {"PATCH", "/api/v2/settings", "{\"maxVolume\":10}"},
  };
  const std::string wrong = std::string(r.csrf.size(), 'a');
  for (const Case& c : writes) {
    TEST_ASSERT_EQUAL_MESSAGE(401, r.call(c.method, c.path, c.body).status, c.path);  // no cookie
    api::Response noCsrf = r.call(c.method, c.path, c.body, &r.sid, nullptr);
    TEST_ASSERT_EQUAL_MESSAGE(403, noCsrf.status, c.path);
    TEST_ASSERT_EQUAL_STRING("csrf_invalid", code(noCsrf).c_str());
    TEST_ASSERT_EQUAL_MESSAGE(403, r.call(c.method, c.path, c.body, &r.sid, &wrong).status, c.path);
    // Another session's CSRF token does not fit this session.
    TEST_ASSERT_EQUAL_MESSAGE(403, r.call(c.method, c.path, c.body, &r.sid, &r.csrf2).status, c.path);
    TEST_ASSERT_EQUAL_MESSAGE(403, r.call(c.method, c.path, c.body, &r.sid2, &r.csrf).status, c.path);
    const std::string bogus = std::string(64, 'f');
    TEST_ASSERT_EQUAL_MESSAGE(401, r.call(c.method, c.path, c.body, &bogus, &r.csrf).status, c.path);
    api::Response cross = r.call(c.method, c.path, c.body, &r.sid, &r.csrf, "application/json", "http://evil.example");
    TEST_ASSERT_EQUAL_MESSAGE(403, cross.status, c.path);
    TEST_ASSERT_EQUAL_STRING("origin_mismatch", code(cross).c_str());
  }
  TEST_ASSERT_TRUE(r.fs.files == files);  // none of them changed anything
  TEST_ASSERT_EQUAL(0, r.a.snap().requestsAccepted);
  TEST_ASSERT_EQUAL_UINT32(0, r.a.ctl.applied());
  r.a.step();
  TEST_ASSERT_EQUAL_UINT32(0, r.a.snap().requestsApplied);

  // Methods.
  struct M {
    const char* method;
    const char* path;
    const char* allow;
  };
  for (const M& m : {M{"PUT", "/api/v2/stations", "GET, POST"}, M{"DELETE", "/api/v2/stations", "GET, POST"},
                     M{"GET", "/api/v2/stations/1", "PATCH, DELETE"}, M{"PUT", "/api/v2/stations/1", "PATCH, DELETE"},
                     M{"POST", "/api/v2/stations/1", "PATCH, DELETE"}, M{"GET", "/api/v2/playback", "POST"},
                     M{"PUT", "/api/v2/playback", "POST"}, M{"POST", "/api/v2/audio", "GET"},
                     M{"POST", "/api/v2/settings", "GET, PATCH"}}) {
    const api::Response e = r.call(m.method, m.path);
    TEST_ASSERT_EQUAL_MESSAGE(405, e.status, m.path);
    bool allow = false;
    for (const auto& h : e.headers) allow = allow || (h.first == "Allow" && h.second == m.allow);
    TEST_ASSERT_TRUE_MESSAGE(allow, m.path);
  }
  // Malformed ids are unknown resources (before auth).
  for (const char* p : {"/api/v2/stations/", "/api/v2/stations/0", "/api/v2/stations/01", "/api/v2/stations/x",
                        "/api/v2/stations/4294967296", "/api/v2/stations/1/2", "/api/v2/stations/-1"}) {
    TEST_ASSERT_EQUAL_MESSAGE(404, r.call("PATCH", p, "{\"name\":\"A\"}").status, p);
  }
  // Reading the list needs the session (URLs are private) but no CSRF token.
  TEST_ASSERT_EQUAL(401, r.call("GET", "/api/v2/stations").status);
  api::Response list = r.call("GET", "/api/v2/stations", "", &r.sid, nullptr);
  TEST_ASSERT_EQUAL(200, list.status);
  TEST_ASSERT_TRUE(list.body.find("http://a.example/") != std::string::npos);
  // Bodies are bounded and typed before they are read.
  const std::string huge(api::kStationBodyMax + 1, ' ');
  TEST_ASSERT_EQUAL(413, r.admin("POST", "/api/v2/stations", huge).status);
  TEST_ASSERT_EQUAL(413, r.admin("POST", "/api/v2/playback", std::string(api::kPlaybackBodyMax + 1, ' ')).status);
  TEST_ASSERT_EQUAL(413, r.admin("DELETE", "/api/v2/stations/1", "{}").status);  // DELETE has no body
  TEST_ASSERT_EQUAL(415, r.call("POST", "/api/v2/playback", "{\"action\":\"stop\"}", &r.sid, &r.csrf, "text/plain").status);
  // Expired session.
  r.now += 15u * 60u * 1000u;
  TEST_ASSERT_EQUAL(401, r.admin("POST", "/api/v2/playback", "{\"action\":\"stop\"}").status);
}

void test_api_station_crud_validation_and_privacy() {
  ApiRig r;
  auto post = [&](const std::string& body) { return r.admin("POST", "/api/v2/stations", body); };
  const api::Response created =
      post(std::string("{\"name\":\"Prywatna\",\"url\":\"") + kTokenUrl + "\"}");
  TEST_ASSERT_EQUAL(201, created.status);
  TEST_ASSERT_TRUE(created.body.find("\"result\":\"created\",\"id\":1") != std::string::npos);
  TEST_ASSERT_TRUE(created.body.find(kTokenUrl) != std::string::npos);  // the administrator sees it
  const auto files = r.fs.files;
  const int writes = r.fs.writes;
  struct Bad {
    const char* body;
    int status;
    const char* code;
  };
  for (const Bad& b : {Bad{"{\"name\":\"X\"}", 400, "invalid_request"},
                       Bad{"{\"name\":\"X\",\"url\":\"http://x.example/\",\"extra\":\"1\"}", 400, "invalid_request"},
                       Bad{"{\"name\":1,\"url\":\"http://x.example/\"}", 400, "invalid_request"},
                       Bad{"{\"name\":\"X\",\"url\":null}", 400, "invalid_request"},
                       Bad{"[1]", 400, "invalid_json"},
                       Bad{"{\"name\":\"X\",\"url\":\"http://x.example/\"", 400, "invalid_json"},
                       Bad{"{\"name\":\"\",\"url\":\"http://x.example/\"}", 400, "invalid_name"},
                       Bad{"{\"name\":\" X\",\"url\":\"http://x.example/\"}", 400, "invalid_name"},
                       Bad{"{\"name\":\"X\",\"url\":\"ftp://x.example/\"}", 400, "invalid_url"},
                       Bad{"{\"name\":\"X\",\"url\":\"http://u:p@x.example/\"}", 400, "url_credentials"},
                       Bad{"{\"name\":\"X\",\"url\":\"https://radio.example:8443/live/stream.mp3?token=s3cr3tTOKEN\"}",
                           409, "duplicate_url"}}) {
    const api::Response e = post(b.body);
    TEST_ASSERT_EQUAL_MESSAGE(b.status, e.status, b.body);
    TEST_ASSERT_EQUAL_STRING_MESSAGE(b.code, code(e).c_str(), b.body);
  }
  auto patch = [&](const char* path, const std::string& body) { return r.admin("PATCH", path, body); };
  for (const Bad& b : {Bad{"{}", 400, "invalid_request"}, Bad{"{\"position\":\"1\"}", 400, "invalid_request"},
                       Bad{"{\"id\":5}", 400, "invalid_request"}, Bad{"{\"position\":1.5}", 400, "invalid_json"},
                       Bad{"{\"position\":3}", 400, "invalid_position"}, Bad{"{\"url\":\"x\"}", 400, "invalid_url"}}) {
    const api::Response e = patch("/api/v2/stations/1", b.body);
    TEST_ASSERT_EQUAL_MESSAGE(b.status, e.status, b.body);
    TEST_ASSERT_EQUAL_STRING_MESSAGE(b.code, code(e).c_str(), b.body);
  }
  TEST_ASSERT_EQUAL(404, patch("/api/v2/stations/9", "{\"name\":\"N\"}").status);
  TEST_ASSERT_EQUAL(404, r.admin("DELETE", "/api/v2/stations/9").status);
  TEST_ASSERT_EQUAL(200, patch("/api/v2/stations/1", "{\"name\":\"Prywatna\"}").status);  // unchanged
  TEST_ASSERT_TRUE(r.fs.files == files);
  TEST_ASSERT_EQUAL(writes, r.fs.writes);

  // Full flow: second station, reorder, play, delete refused while active, stop, delete.
  TEST_ASSERT_EQUAL(201, post("{\"name\":\"Druga\",\"url\":\"http://two.example/s.ogg\"}").status);
  const api::Response moved = patch("/api/v2/stations/2", "{\"position\":0}");
  TEST_ASSERT_EQUAL(200, moved.status);
  TEST_ASSERT_TRUE(moved.body.find("\"result\":\"changed\"") != std::string::npos);
  TEST_ASSERT_TRUE(moved.body.find("\"stations\":[{\"id\":2") != std::string::npos);
  const api::Response play = r.admin("POST", "/api/v2/playback", "{\"action\":\"play\",\"stationId\":1}");
  TEST_ASSERT_EQUAL(202, play.status);
  TEST_ASSERT_TRUE(play.body.find("\"result\":\"accepted\",\"action\":\"play\",\"ticket\":1") != std::string::npos);
  TEST_ASSERT_TRUE(play.body.find("\"station\":{\"id\":1,\"name\":\"Prywatna\"}") != std::string::npos);
  TEST_ASSERT_TRUE(play.body.find("token") == std::string::npos);
  const api::Response del = r.admin("DELETE", "/api/v2/stations/1");
  TEST_ASSERT_EQUAL(409, del.status);
  TEST_ASSERT_EQUAL_STRING("station_in_use", code(del).c_str());
  r.a.step();
  // Public status: station id + name, never the URL or its token.
  const api::Response pub = r.call("GET", "/api/v2/audio");
  TEST_ASSERT_EQUAL(200, pub.status);
  TEST_ASSERT_TRUE(pub.body.find("\"state\":\"playing\"") != std::string::npos);
  TEST_ASSERT_TRUE(pub.body.find("\"radio\":{\"stationId\":1,\"stationName\":\"Prywatna\",\"temporary\":false}") != std::string::npos);
  TEST_ASSERT_TRUE(pub.body.find("\"requests\":{\"accepted\":1,\"applied\":1}") != std::string::npos);
  for (const char* secret : {"radio.example", "token", "s3cr3t", "two.example"}) {
    TEST_ASSERT_TRUE_MESSAGE(pub.body.find(secret) == std::string::npos, secret);
  }
  // A new URL for the playing station applies on the next play.
  const api::Response newUrl = patch("/api/v2/stations/1", "{\"url\":\"http://one.example/new.mp3\"}");
  TEST_ASSERT_TRUE(newUrl.body.find("\"appliesOnNextPlay\":true") != std::string::npos);
  TEST_ASSERT_EQUAL(200, r.admin("POST", "/api/v2/playback", "{\"action\":\"play\",\"stationId\":1}").status);
  TEST_ASSERT_EQUAL(202, r.admin("POST", "/api/v2/playback", "{\"action\":\"stop\"}").status);
  r.a.step();
  TEST_ASSERT_EQUAL(200, r.admin("DELETE", "/api/v2/stations/1").status);
  // Logs: ids and results only.
  std::string log;
  for (const auto& l : r.events) log += l + "\n";
  TEST_ASSERT_TRUE(log.find("RADIO station action=add id=1 result=changed count=1") != std::string::npos);
  TEST_ASSERT_TRUE(log.find("RADIO playback action=play station=1 result=accepted ticket=1") != std::string::npos);
  for (const char* secret : {"http", "example", "token", "Prywatna", "Druga"}) {
    TEST_ASSERT_TRUE_MESSAGE(log.find(secret) == std::string::npos, secret);
  }
}

void test_api_playback_actions_and_errors() {
  ApiRig r;
  auto pb = [&](const std::string& body) { return r.admin("POST", "/api/v2/playback", body); };
  TEST_ASSERT_EQUAL(409, pb("{\"action\":\"next\"}").status);  // empty list
  TEST_ASSERT_EQUAL_STRING("no_stations", code(pb("{\"action\":\"previous\"}")).c_str());
  TEST_ASSERT_EQUAL(200, pb("{\"action\":\"stop\"}").status);  // nothing to stop: unchanged
  r.admin("POST", "/api/v2/stations", "{\"name\":\"A\",\"url\":\"http://a.example/\"}");
  struct Bad {
    const char* body;
    int status;
    const char* code;
  };
  for (const Bad& b : {Bad{"{}", 400, "invalid_request"}, Bad{"{\"action\":1}", 400, "invalid_request"},
                       Bad{"{\"action\":\"raw\"}", 400, "invalid_action"},
                       Bad{"{\"action\":\"play\"}", 409, "no_media"},
                       Bad{"{\"action\":\"play\",\"stationId\":\"1\"}", 400, "invalid_request"},
                       Bad{"{\"action\":\"play\",\"url\":\"http://evil.example/\"}", 400, "invalid_request"},
                       Bad{"{\"action\":\"play\",\"stationId\":1,\"url\":\"http://e/\"}", 400, "invalid_request"},
                       Bad{"{\"action\":\"play\",\"stationId\":2}", 404, "station_not_found"},
                       Bad{"{\"action\":\"play\",\"stationId\":-1}", 404, "station_not_found"},
                       Bad{"{\"action\":\"play\",\"stationId\":99999999999}", 404, "station_not_found"},
                       Bad{"{\"action\":\"volume\"}", 400, "invalid_request"},
                       Bad{"{\"action\":\"volume\",\"volume\":101}", 400, "invalid_volume"},
                       Bad{"{\"action\":\"volume\",\"volume\":-1}", 400, "invalid_volume"},
                       Bad{"{\"action\":\"volume\",\"volume\":true}", 400, "invalid_request"},
                       Bad{"{\"action\":\"next\",\"stationId\":1}", 400, "invalid_request"}}) {
    const api::Response e = pb(b.body);
    TEST_ASSERT_EQUAL_MESSAGE(b.status, e.status, b.body);
    TEST_ASSERT_EQUAL_STRING_MESSAGE(b.code, code(e).c_str(), b.body);
  }
  TEST_ASSERT_EQUAL(0, r.a.snap().requestsAccepted);
  r.a.step();
  TEST_ASSERT_EQUAL_UINT32(0, r.a.ctl.applied());
  TEST_ASSERT_EQUAL(202, pb("{\"action\":\"volume\",\"volume\":0}").status);
  TEST_ASSERT_EQUAL(200, pb("{\"action\":\"next\"}").status);  // M4a: a selection move, no ticket
  // Busy queue -> 429 with Retry-After, nothing else changes.
  for (int i = 0; i < 4; ++i) r.a.ctl.requestStop();
  const api::Response busy = pb("{\"action\":\"play\",\"stationId\":1}");
  TEST_ASSERT_EQUAL(429, busy.status);
  bool retry = false;
  for (const auto& h : busy.headers) retry = retry || (h.first == "Retry-After" && h.second == "1");
  TEST_ASSERT_TRUE(retry);
  // No audio service: list editable, playback 503.
  ApiRig n;
  n.src.radio = nullptr;
  TEST_ASSERT_EQUAL(201, n.admin("POST", "/api/v2/stations", "{\"name\":\"A\",\"url\":\"http://a.example/\"}").status);
  const api::Response off = n.admin("POST", "/api/v2/playback", "{\"action\":\"next\"}");
  TEST_ASSERT_EQUAL(503, off.status);
  TEST_ASSERT_EQUAL_STRING("audio_unavailable", code(off).c_str());
  TEST_ASSERT_EQUAL(200, n.admin("DELETE", "/api/v2/stations/1").status);
  // No station store in the image: the routes do not exist.
  n.src.stations = nullptr;
  TEST_ASSERT_EQUAL(404, n.call("GET", "/api/v2/stations").status);
  TEST_ASSERT_EQUAL(404, n.admin("POST", "/api/v2/playback", "{\"action\":\"stop\"}").status);
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_name_rules);
  RUN_TEST(test_url_rules);
  RUN_TEST(test_list_ids_crud_and_order);
  RUN_TEST(test_list_limit);
  RUN_TEST(test_codec_roundtrip_and_errors);
  RUN_TEST(test_store_load_never_writes_and_saves_atomically);
  RUN_TEST(test_store_faults_leave_file_and_list);
  RUN_TEST(test_store_corrupt_file_is_kept_as_evidence);
  RUN_TEST(test_play_is_accepted_then_confirmed_by_the_audio_state);
  RUN_TEST(test_play_edges);
  RUN_TEST(test_next_previous_do_not_play);
  RUN_TEST(test_burst_opens_one_stream);
  RUN_TEST(test_delete_and_update_of_the_active_station);
  RUN_TEST(test_threads_one_stream_and_consistent_state);
  RUN_TEST(test_api_auth_matrix_for_every_new_route);
  RUN_TEST(test_api_station_crud_validation_and_privacy);
  RUN_TEST(test_api_playback_actions_and_errors);
  return UNITY_END();
}
