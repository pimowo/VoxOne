// Host test (VOX-GEN2-13, M4a): user settings and the output level.
//  - user_settings: defaults, VXUS encode/decode, CRC, version, limits, corrupt files, store
//    (load never writes, atomic save, faults, rejected file kept, factory reset);
//  - level_control over the real Controller + Engine and a fake backend: the one mapping
//    (rounding, limit), limit lowered at once, MUTE (temporary, rotation in MUTE), LINE (no
//    volume/MUTE, entering ends MUTE, return restores), controlled transition, startup
//    fixed/last, debounced last save (no write per step), standby/wake, no level above the limit
//    from any input.
#include <unity.h>

#include <cstring>
#include <string>

#include "audio/audio_control.h"
#include "audio/audio_engine.h"
#include "audio/level_control.h"
#include "config/crc32.h"
#include "config/user_settings.h"
#include "support/memory_fs.h"

using namespace voxone;
using config::DecodeError;
using config::EncoderMode;
using config::OutputMode;
using config::StartupMode;
using config::UserSettings;

void setUp() {}
void tearDown() {}

namespace {

constexpr const char* kPath = "/voxone/user.cfg";

struct FakeBackend : audio::AudioBackend {
  audio::BackendStatus st;
  int lastVolume = -1;
  int maxSeen = -1;
  int volumeCalls = 0;
  bool connect(const char*) override {
    st.running = true;
    return true;
  }
  void stop() override { st.running = false; }
  void setVolume(uint8_t p) override {
    lastVolume = p;
    if (p > maxSeen) maxSeen = p;
    ++volumeCalls;
  }
  void status(audio::BackendStatus& out) override { out = st; }
};

struct Rig {
  test::MemoryFs fs;
  config::UserSettingsStore store{&fs, "/voxone"};
  FakeBackend be;
  audio::Engine engine{be, audio::WatchdogConfig{}, [] { return true; }, [](const char*) {}};
  audio::Controller ctl{engine};
  audio::ControllerLevelPort port{ctl};
  audio::LevelControl levels{store, &port, 2000};
  uint32_t t = 1000;
  explicit Rig(bool load = true) {
    if (load) {
      store.load();
      levels.begin(t);
      step();
    }
  }
  void step(uint32_t dt = 50) {
    t += dt;
    ctl.step(t, true);
  }
  int applied() { return ctl.snapshot().volume; }
  audio::LevelStatus patch(const audio::SettingsPatch& p) { return levels.update(p, t).status; }
};

const char* st(audio::LevelStatus s) { return audio::levelStatusId(s); }

uint32_t fileCrc(const std::string& f) {
  const auto* p = reinterpret_cast<const uint8_t*>(f.data());
  return config::crc32(p + 16, f.size() - 16, config::crc32(p, 12));
}

// A file with the given payload and a correct header/CRC.
std::string withPayload(const std::string& payload, uint16_t version = 2) {
  std::string f = "VXUS";
  f.push_back(static_cast<char>(version & 0xFF));
  f.push_back(static_cast<char>(version >> 8));
  f.push_back(16);
  f.push_back(0);
  const uint32_t n = static_cast<uint32_t>(payload.size());
  for (int i = 0; i < 4; ++i) f.push_back(static_cast<char>((n >> (8 * i)) & 0xFF));
  for (int i = 0; i < 4; ++i) f.push_back(0);
  f += payload;
  const uint32_t crc = fileCrc(f);
  for (int i = 0; i < 4; ++i) f[12 + i] = static_cast<char>((crc >> (8 * i)) & 0xFF);
  return f;
}

const char* kV1Payload =
    "max_volume=75\nstartup_mode=fixed\nstartup_volume=25\nlast_volume=25\noutput_mode=local\n"
    "encoder_mode=volume\nreturn_timeout_s=10\n";
const char* kDefaultPayload =
    "max_volume=75\nstartup_mode=fixed\nstartup_volume=25\nlast_volume=25\noutput_mode=local\n"
    "encoder_mode=volume\nreturn_timeout_s=10\nbrightness=100\nscroll_speed=40\nscroll_pause_ds=15\n";

}  // namespace

// ---------------------------------------------------------------- user_settings

// M5b: a v1 file (2.0.4-2.0.6) loads with the display defaults; the next write is v2.
void test_v1_file_reads_with_display_defaults() {
  UserSettings back;
  back.brightness = 7;
  std::string v1 = kV1Payload;
  v1.replace(v1.find("max_volume=75"), 13, "max_volume=60");
  TEST_ASSERT_EQUAL_STRING("ok", config::decodeErrorId(config::decodeUserSettings(withPayload(v1, 1), back)));
  TEST_ASSERT_EQUAL(60, back.maxVolume);
  TEST_ASSERT_EQUAL(100, back.brightness);
  TEST_ASSERT_EQUAL(40, back.scrollSpeed);
  TEST_ASSERT_EQUAL(15, back.scrollPauseDs);
  const std::string out = config::encodeUserSettings(back);
  TEST_ASSERT_EQUAL(2, static_cast<uint8_t>(out[4]));
}

void test_defaults_and_ids() {
  const UserSettings d;
  TEST_ASSERT_EQUAL(75, d.maxVolume);
  TEST_ASSERT_TRUE(d.startupMode == StartupMode::Fixed);
  TEST_ASSERT_EQUAL(25, d.startupVolume);
  TEST_ASSERT_EQUAL(25, d.lastVolume);
  TEST_ASSERT_TRUE(d.outputMode == OutputMode::Local);
  TEST_ASSERT_TRUE(d.encoderMode == EncoderMode::Volume);
  TEST_ASSERT_EQUAL(10, d.returnTimeoutS);
  TEST_ASSERT_TRUE(config::validSettings(d));
  // The canonical file of the defaults (fixed key order).
  TEST_ASSERT_TRUE(config::encodeUserSettings(d) == withPayload(kDefaultPayload));
  OutputMode o;
  TEST_ASSERT_TRUE(config::parseOutputMode("line", o) && o == OutputMode::Line);
  TEST_ASSERT_FALSE(config::parseOutputMode("LINE", o));
  EncoderMode e;
  TEST_ASSERT_TRUE(config::parseEncoderMode("navigation", e) && e == EncoderMode::Navigation);
  TEST_ASSERT_FALSE(config::parseEncoderMode("stations", e));  // no third mode (UX-INP-001)
  StartupMode m;
  TEST_ASSERT_TRUE(config::parseStartupMode("last", m) && m == StartupMode::Last);
  TEST_ASSERT_FALSE(config::parseStartupMode("", m));
}

void test_codec_roundtrip_limits_and_errors() {
  UserSettings s;
  s.maxVolume = 1;
  s.startupMode = StartupMode::Last;
  s.startupVolume = 0;
  s.lastVolume = 100;
  s.outputMode = OutputMode::Line;
  s.encoderMode = EncoderMode::Navigation;
  s.returnTimeoutS = 120;
  const std::string f = config::encodeUserSettings(s);
  UserSettings back;
  TEST_ASSERT_EQUAL_STRING("ok", config::decodeErrorId(config::decodeUserSettings(f, back)));
  TEST_ASSERT_TRUE(back == s);
  // Out-of-range values are not encodable.
  using Mutation = void (*)(UserSettings&);
  const Mutation bads[] = {[](UserSettings& x) { x.maxVolume = 0; }, [](UserSettings& x) { x.maxVolume = 101; },
                           [](UserSettings& x) { x.startupVolume = 101; }, [](UserSettings& x) { x.lastVolume = 200; },
                           [](UserSettings& x) { x.returnTimeoutS = 121; }};
  for (Mutation bad : bads) {
    UserSettings x;
    bad(x);
    TEST_ASSERT_FALSE(config::validSettings(x));
    TEST_ASSERT_TRUE(config::encodeUserSettings(x).empty());
  }
  // Any key order is read; every key exactly once; values strict.
  const std::string reordered =
      "return_timeout_s=0\nencoder_mode=navigation\noutput_mode=line\nlast_volume=7\nstartup_volume=8\n"
      "startup_mode=last\nmax_volume=100\nscroll_pause_ds=0\nscroll_speed=120\nbrightness=5\n";
  TEST_ASSERT_EQUAL_STRING("ok", config::decodeErrorId(config::decodeUserSettings(withPayload(reordered), back)));
  TEST_ASSERT_EQUAL(5, back.brightness);
  TEST_ASSERT_EQUAL(120, back.scrollSpeed);
  TEST_ASSERT_EQUAL(0, back.returnTimeoutS);
  TEST_ASSERT_EQUAL(100, back.maxVolume);
  const std::string base = kDefaultPayload;
  struct Case {
    std::string file;
    const char* error;
  };
  auto replaced = [&](const char* from, const char* to) {
    std::string p = base;
    p.replace(p.find(from), std::strlen(from), to);
    return withPayload(p);
  };
  std::string good = withPayload(base);
  std::string crc = good;
  crc[20] ^= 0x01;
  std::string trailing = good + "x";
  std::string truncated = good.substr(0, good.size() - 1);
  std::string magic = good;
  magic[3] = 'W';
  std::string header = good;
  header[6] = 17;
  std::string big = withPayload(std::string(config::kUserMaxPayload + 1, 'a'));
  for (const Case& c : {Case{crc, "crc_mismatch"}, Case{trailing, "trailing_data"}, Case{truncated, "truncated"},
                        Case{magic, "bad_magic"}, Case{header, "bad_header"}, Case{"VXUS", "truncated"},
                        Case{withPayload(base, 3), "unsupported_version"}, Case{big, "too_large"},
                        Case{replaced("max_volume=75", "max_volume=0"), "bad_structure"},
                        Case{replaced("max_volume=75", "max_volume=101"), "bad_structure"},
                        Case{replaced("max_volume=75", "max_volume=075"), "bad_structure"},
                        Case{replaced("max_volume=75", "max_volume=-5"), "bad_structure"},
                        Case{replaced("max_volume=75", "max_volume="), "bad_structure"},
                        Case{replaced("startup_volume=25", "startup_volume=101"), "bad_structure"},
                        Case{replaced("return_timeout_s=10", "return_timeout_s=121"), "bad_structure"},
                        Case{replaced("output_mode=local", "output_mode=LINE"), "bad_structure"},
                        Case{replaced("encoder_mode=volume", "encoder_mode=stations"), "bad_structure"},
                        Case{replaced("startup_mode=fixed", "startup_mode=last "), "bad_structure"},
                        Case{replaced("max_volume=75\n", ""), "bad_structure"},             // missing key
                        Case{withPayload(base + "max_volume=75\n"), "bad_structure"},        // duplicate
                        Case{withPayload(base + "mute=1\n"), "bad_structure"},               // unknown / MUTE
                        Case{withPayload(base.substr(0, base.size() - 1)), "bad_structure"},  // no final \n
                        Case{withPayload("max_volume\n"), "bad_structure"},
                        Case{replaced("brightness=100", "brightness=4"), "bad_structure"},
                        Case{replaced("scroll_speed=40", "scroll_speed=121"), "bad_structure"},
                        Case{replaced("scroll_pause_ds=15", "scroll_pause_ds=101"), "bad_structure"},
                        Case{replaced("brightness=100\n", ""), "bad_structure"},          // v2: all keys
                        Case{withPayload(base, 1), "bad_structure"}}) {                   // v1: no display keys
    UserSettings out;
    out.maxVolume = 42;
    TEST_ASSERT_EQUAL_STRING_MESSAGE(c.error, config::decodeErrorId(config::decodeUserSettings(c.file, out)), c.error);
    TEST_ASSERT_EQUAL(42, out.maxVolume);  // unchanged on error
  }
}

void test_store_load_never_writes_and_saves_atomically() {
  test::MemoryFs fs;
  config::UserSettingsStore s(&fs, "/voxone");
  s.load();
  TEST_ASSERT_EQUAL_STRING("defaults", config::userLoadId(s.loadStatus()));
  TEST_ASSERT_TRUE(s.get() == UserSettings{});
  TEST_ASSERT_EQUAL(0, fs.writes);  // a missing file is not created at boot
  TEST_ASSERT_TRUE(fs.files.empty());
  TEST_ASSERT_EQUAL_STRING("unchanged", config::userSaveId(s.save(UserSettings{})));
  TEST_ASSERT_EQUAL(0, fs.writes);
  UserSettings next;
  next.maxVolume = 60;
  TEST_ASSERT_EQUAL_STRING("changed", config::userSaveId(s.save(next)));
  TEST_ASSERT_EQUAL(1, fs.writes);  // temp only, then rename
  TEST_ASSERT_EQUAL(1, fs.renames);
  TEST_ASSERT_TRUE(fs.files.count(kPath) == 1 && fs.files.count("/voxone/user.cfg.tmp") == 0);
  TEST_ASSERT_TRUE(fs.files[kPath] == config::encodeUserSettings(next));
  UserSettings bad = next;
  bad.maxVolume = 0;
  TEST_ASSERT_EQUAL_STRING("invalid", config::userSaveId(s.save(bad)));
  TEST_ASSERT_EQUAL(60, s.get().maxVolume);
  // Reload: the same values, a stale temp file is removed, nothing written.
  fs.files["/voxone/user.cfg.tmp"] = "half";
  config::UserSettingsStore again(&fs, "/voxone");
  const int w = fs.writes;
  again.load();
  TEST_ASSERT_EQUAL_STRING("ok", config::userLoadId(again.loadStatus()));
  TEST_ASSERT_TRUE(again.get() == next);
  TEST_ASSERT_EQUAL(w, fs.writes);
  TEST_ASSERT_EQUAL(0, (int)fs.files.count("/voxone/user.cfg.tmp"));
}

void test_store_faults_leave_file_and_values() {
  test::MemoryFs fs;
  config::UserSettingsStore s(&fs, "/voxone");
  s.load();
  UserSettings a;
  a.maxVolume = 50;
  s.save(a);
  const auto files = fs.files;
  UserSettings b = a;
  b.maxVolume = 40;
  fs.writePrefixOnFail = 5;  // power loss during the temp write
  TEST_ASSERT_EQUAL_STRING("storage_failed", config::userSaveId(s.save(b)));
  fs.failRename = true;
  TEST_ASSERT_EQUAL_STRING("storage_failed", config::userSaveId(s.save(b)));
  fs.corruptRead = true;  // read-back mismatch
  TEST_ASSERT_EQUAL_STRING("storage_failed", config::userSaveId(s.save(b)));
  fs.failMkdir = true;
  TEST_ASSERT_EQUAL_STRING("storage_failed", config::userSaveId(s.save(b)));
  fs.failMkdir = false;
  TEST_ASSERT_TRUE(fs.files == files);
  TEST_ASSERT_TRUE(s.get() == a);
  TEST_ASSERT_EQUAL_STRING("changed", config::userSaveId(s.save(b)));
  // No file system: defaults in RAM, changes refused.
  config::UserSettingsStore none(nullptr, "/voxone");
  none.load();
  TEST_ASSERT_EQUAL_STRING("storage_unavailable", config::userLoadId(none.loadStatus()));
  TEST_ASSERT_EQUAL_STRING("storage_unavailable", config::userSaveId(none.save(b)));
  TEST_ASSERT_TRUE(none.get() == UserSettings{});
  test::MemoryFs broken;
  broken.failRead = true;
  config::UserSettingsStore rf(&broken, "/voxone");
  rf.load();
  TEST_ASSERT_EQUAL_STRING("read_failed", config::userLoadId(rf.loadStatus()));
  TEST_ASSERT_TRUE(rf.get() == UserSettings{});
}

void test_store_corrupt_file_is_kept_as_evidence() {
  test::MemoryFs fs;
  {
    config::UserSettingsStore s(&fs, "/voxone");
    s.load();
    UserSettings a;
    a.outputMode = OutputMode::Line;
    s.save(a);
  }
  std::string bad = fs.files[kPath];
  bad[bad.size() - 3] ^= 0x01;
  fs.files[kPath] = bad;
  config::UserSettingsStore s(&fs, "/voxone");
  const int w = fs.writes;
  s.load();
  TEST_ASSERT_EQUAL_STRING("rejected", config::userLoadId(s.loadStatus()));
  TEST_ASSERT_EQUAL_STRING("crc_mismatch", config::decodeErrorId(s.decodeError()));
  TEST_ASSERT_TRUE(s.get() == UserSettings{});  // safe defaults: local output, not LINE
  TEST_ASSERT_EQUAL(w, fs.writes);
  TEST_ASSERT_TRUE(fs.files[kPath] == bad);  // untouched
  // The first explicit save keeps the evidence, then writes a valid file.
  TEST_ASSERT_EQUAL_STRING("changed", config::userSaveId(s.save(UserSettings{})));
  TEST_ASSERT_TRUE(fs.files["/voxone/user.cfg.rejected"] == bad);
  TEST_ASSERT_TRUE(fs.files[kPath] == config::encodeUserSettings(UserSettings{}));
  TEST_ASSERT_EQUAL_STRING("ok", config::userLoadId(s.loadStatus()));
  // Oversized file: rejected without reading it whole.
  test::MemoryFs fs2;
  fs2.files[kPath] = std::string(config::kUserMaxFileSize + 1, 'x');
  config::UserSettingsStore s2(&fs2, "/voxone");
  s2.load();
  TEST_ASSERT_EQUAL_STRING("too_large", config::decodeErrorId(s2.decodeError()));
  // Factory reset removes the file, its temp and the rejected copy.
  TEST_ASSERT_TRUE(s.factoryReset());
  TEST_ASSERT_EQUAL(0, (int)fs.files.count(kPath));
  TEST_ASSERT_EQUAL(0, (int)fs.files.count("/voxone/user.cfg.rejected"));
  TEST_ASSERT_TRUE(s.get() == UserSettings{});
}

// ---------------------------------------------------------------- level_control

void test_mapping_rounding_and_bounds() {
  UserSettings s;  // max 75
  TEST_ASSERT_EQUAL(0, audio::outputLevel(s, 0, false));
  TEST_ASSERT_EQUAL(1, audio::outputLevel(s, 1, false));    // 0.75 -> 1 (half up)
  TEST_ASSERT_EQUAL(19, audio::outputLevel(s, 25, false));  // 18.75 -> 19
  TEST_ASSERT_EQUAL(38, audio::outputLevel(s, 50, false));  // 37.5 -> 38
  TEST_ASSERT_EQUAL(75, audio::outputLevel(s, 100, false));  // 100 % = the limit exactly
  TEST_ASSERT_EQUAL(0, audio::outputLevel(s, 100, true));    // MUTE
  // Every max and every volume: never above the limit, monotonic in volume, 100 % = limit.
  for (int max = config::kMaxVolumeMin; max <= 100; ++max) {
    s.maxVolume = static_cast<uint8_t>(max);
    int prev = -1;
    for (int v = 0; v <= 100; ++v) {
      const int out = audio::outputLevel(s, static_cast<uint8_t>(v), false);
      TEST_ASSERT_TRUE(out <= max);
      TEST_ASSERT_TRUE(out >= prev);
      prev = out;
    }
    TEST_ASSERT_EQUAL(max, audio::outputLevel(s, 100, false));
    TEST_ASSERT_EQUAL(0, audio::outputLevel(s, 0, false));
  }
  // LINE: the fixed level, whatever the local volume or MUTE.
  s.maxVolume = 60;
  s.outputMode = OutputMode::Line;
  TEST_ASSERT_EQUAL(60, audio::outputLevel(s, 0, false));
  TEST_ASSERT_EQUAL(60, audio::outputLevel(s, 100, true));
}

void test_boot_defaults_and_fixed_start() {
  Rig r;
  const audio::LevelView v = r.levels.view();
  TEST_ASSERT_EQUAL(25, v.volume);  // start 25 % of the user scale
  TEST_ASSERT_FALSE(v.muted);
  TEST_ASSERT_EQUAL(19, v.output);
  TEST_ASSERT_EQUAL(19, r.applied());
  TEST_ASSERT_EQUAL(19, r.be.lastVolume);
  TEST_ASSERT_TRUE(v.volumeAdjustable && v.muteAvailable);
  TEST_ASSERT_TRUE(v.encoderEffective == EncoderMode::Volume);
  TEST_ASSERT_EQUAL_UINT32(10000, r.levels.returnTimeoutMs());
  TEST_ASSERT_EQUAL(0, r.fs.writes);
  // fixed: a changed current volume is not what the next boot uses, and is never written.
  TEST_ASSERT_EQUAL_STRING("changed", st(r.levels.setVolume(80, r.t).status));
  r.step(10000);
  r.levels.tick(r.t);
  r.levels.standby(r.t);
  TEST_ASSERT_EQUAL(0, r.fs.writes);
  r.levels.wake(r.t);
  TEST_ASSERT_EQUAL(25, r.levels.view().volume);
  // A configured start value.
  audio::SettingsPatch p;
  p.startupVolume = 40;
  TEST_ASSERT_EQUAL_STRING("changed", st(r.patch(p)));
  TEST_ASSERT_EQUAL(25, r.levels.view().volume);  // the start value is not the current volume
  Rig boot(false);
  boot.fs.files = r.fs.files;
  boot.store.load();
  boot.levels.begin(boot.t);
  TEST_ASSERT_EQUAL(40, boot.levels.view().volume);
}

void test_volume_limit_and_immediate_lowering() {
  Rig r;
  TEST_ASSERT_EQUAL_STRING("changed", st(r.levels.setVolume(100, r.t).status));
  r.step();
  TEST_ASSERT_EQUAL(75, r.applied());
  TEST_ASSERT_EQUAL_STRING("invalid_value", st(r.levels.setVolume(101, r.t).status));
  TEST_ASSERT_EQUAL_STRING("invalid_value", st(r.levels.setVolume(-1, r.t).status));
  TEST_ASSERT_EQUAL_STRING("unchanged", st(r.levels.setVolume(100, r.t).status));
  r.step();
  TEST_ASSERT_EQUAL(75, r.applied());
  // Lowering the limit lowers the output at once (UX-LVL-004).
  audio::SettingsPatch p;
  p.maxVolume = 50;
  const audio::LevelOutcome o = r.levels.update(p, r.t);
  TEST_ASSERT_EQUAL_STRING("changed", st(o.status));
  TEST_ASSERT_TRUE(o.ticket != 0);
  r.step();
  TEST_ASSERT_EQUAL(50, r.applied());
  TEST_ASSERT_TRUE(r.ctl.snapshot().requestsApplied >= o.ticket);
  TEST_ASSERT_EQUAL(100, r.levels.view().volume);  // the user value is kept
  // Raising it again: the output follows the same mapping.
  p.maxVolume = 90;
  r.patch(p);
  r.step();
  TEST_ASSERT_EQUAL(90, r.applied());
  // Invalid values change nothing (file, values, output).
  const auto files = r.fs.files;
  for (int64_t bad : {int64_t{0}, int64_t{101}, int64_t{-1}, int64_t{1000000}}) {
    audio::SettingsPatch q;
    q.maxVolume = bad;
    const audio::LevelOutcome e = r.levels.update(q, r.t);
    TEST_ASSERT_EQUAL_STRING("invalid_value", st(e.status));
    TEST_ASSERT_EQUAL_STRING("maxVolume", e.field);
  }
  audio::SettingsPatch both;  // one valid, one invalid field: nothing applied
  both.maxVolume = 20;
  both.returnTimeoutS = 121;
  TEST_ASSERT_EQUAL_STRING("invalid_value", st(r.patch(both)));
  r.step();
  TEST_ASSERT_TRUE(r.fs.files == files);
  TEST_ASSERT_EQUAL(90, r.applied());
  TEST_ASSERT_EQUAL(90, r.be.maxSeen);  // never above any limit set so far
}

void test_mute_is_temporary_and_keeps_the_volume() {
  Rig r;
  r.levels.setVolume(40, r.t);
  TEST_ASSERT_EQUAL_STRING("changed", st(r.levels.setMute(true, r.t).status));
  r.step();
  TEST_ASSERT_EQUAL(0, r.applied());
  TEST_ASSERT_EQUAL_STRING("unchanged", st(r.levels.setMute(true, r.t).status));
  // Rotation in MUTE changes the remembered value, MUTE stays (UX-VOL-002).
  TEST_ASSERT_EQUAL_STRING("changed", st(r.levels.setVolume(45, r.t).status));
  r.step();
  TEST_ASSERT_EQUAL(0, r.applied());
  TEST_ASSERT_TRUE(r.levels.view().muted);
  TEST_ASSERT_EQUAL(45, r.levels.view().volume);
  TEST_ASSERT_EQUAL_STRING("changed", st(r.levels.setMute(false, r.t).status));
  r.step();
  TEST_ASSERT_EQUAL(34, r.applied());  // 45 % of 75 = 33.75 -> 34
  // MUTE is never stored: a restart (new boot from the same files) starts unmuted.
  r.levels.setMute(true, r.t);
  r.step(5000);
  r.levels.tick(r.t);
  Rig boot(false);
  boot.fs.files = r.fs.files;
  boot.store.load();
  boot.levels.begin(boot.t);
  TEST_ASSERT_FALSE(boot.levels.view().muted);
  // Standby + wake: MUTE off.
  r.levels.standby(r.t);
  r.levels.wake(r.t);
  r.step();
  TEST_ASSERT_FALSE(r.levels.view().muted);
  TEST_ASSERT_TRUE(r.applied() > 0);
  for (const auto& f : r.fs.files) TEST_ASSERT_TRUE(f.second.find("mute") == std::string::npos);
}

void test_line_mode_blocks_volume_and_mute() {
  Rig r;
  r.levels.setVolume(40, r.t);
  r.levels.setMute(true, r.t);
  r.step();
  TEST_ASSERT_EQUAL(0, r.applied());
  // Entering LINE ends MUTE with a controlled transition: 0 first, then the fixed level.
  audio::SettingsPatch p;
  p.outputMode = OutputMode::Line;
  const audio::LevelOutcome o = r.levels.update(p, r.t);
  TEST_ASSERT_EQUAL_STRING("changed", st(o.status));
  TEST_ASSERT_TRUE(o.ticket != 0);
  r.step(10);
  TEST_ASSERT_EQUAL(0, r.applied());
  TEST_ASSERT_TRUE(r.ctl.snapshot().levelTransition);
  TEST_ASSERT_EQUAL(75, r.ctl.snapshot().levelTarget);
  r.step(audio::Controller::kLevelTransitionMs);
  TEST_ASSERT_EQUAL(75, r.applied());
  TEST_ASSERT_FALSE(r.ctl.snapshot().levelTransition);
  const audio::LevelView v = r.levels.view();
  TEST_ASSERT_FALSE(v.muted);
  TEST_ASSERT_FALSE(v.volumeAdjustable);
  TEST_ASSERT_FALSE(v.muteAvailable);
  TEST_ASSERT_TRUE(v.encoderEffective == EncoderMode::Navigation);
  TEST_ASSERT_TRUE(v.settings.encoderMode == EncoderMode::Volume);  // the stored choice stays
  TEST_ASSERT_EQUAL(40, v.volume);                                  // kept for the return
  // Volume and MUTE are refused and change nothing.
  const uint32_t accepted = r.ctl.snapshot().requestsAccepted;
  TEST_ASSERT_EQUAL_STRING("unsupported_in_output_mode", st(r.levels.setVolume(10, r.t).status));
  TEST_ASSERT_EQUAL_STRING("unsupported_in_output_mode", st(r.levels.setVolume(500, r.t).status));
  TEST_ASSERT_EQUAL_STRING("unsupported_in_output_mode", st(r.levels.setMute(true, r.t).status));
  TEST_ASSERT_EQUAL_STRING("unsupported_in_output_mode", st(r.levels.setMute(false, r.t).status));
  r.step();
  TEST_ASSERT_EQUAL_UINT32(accepted, r.ctl.snapshot().requestsAccepted);
  TEST_ASSERT_EQUAL(75, r.applied());
  TEST_ASSERT_EQUAL(40, r.levels.view().volume);
  // The one setting: "Poziom LINE" changes the fixed level and the local ceiling.
  audio::SettingsPatch lvl;
  lvl.maxVolume = 60;
  r.patch(lvl);
  r.step();
  TEST_ASSERT_EQUAL(60, r.applied());
  // Back to local: the remembered volume without MUTE, through the transition.
  audio::SettingsPatch back;
  back.outputMode = OutputMode::Local;
  r.patch(back);
  r.step(10);
  TEST_ASSERT_EQUAL(0, r.applied());
  r.step(audio::Controller::kLevelTransitionMs);
  TEST_ASSERT_EQUAL(24, r.applied());  // 40 % of 60
  TEST_ASSERT_FALSE(r.levels.view().muted);
  TEST_ASSERT_EQUAL(75, r.be.maxSeen);  // never above the highest limit in force
  // LINE survives a restart; MUTE does not exist there.
  r.patch(p);
  Rig boot(false);
  boot.fs.files = r.fs.files;
  boot.store.load();
  boot.levels.begin(boot.t);
  TEST_ASSERT_EQUAL(60, boot.levels.view().output);
  TEST_ASSERT_TRUE(boot.levels.view().settings.outputMode == OutputMode::Line);
}

void test_last_volume_debounce_and_standby() {
  Rig r;
  audio::SettingsPatch p;
  p.startupMode = StartupMode::Last;
  r.levels.setVolume(33, r.t);
  TEST_ASSERT_EQUAL_STRING("changed", st(r.patch(p)));
  TEST_ASSERT_EQUAL(33, r.store.get().lastVolume);  // switching to last stores the current volume
  const int w0 = r.fs.writes;
  // A burst of steps: no write per step.
  for (int v = 34; v <= 60; ++v) {
    r.levels.setVolume(v, r.t);
    r.t += 100;
    r.levels.tick(r.t);
  }
  TEST_ASSERT_EQUAL(w0, r.fs.writes);
  TEST_ASSERT_TRUE(r.levels.view().lastSavePending);
  r.t += 1899;
  r.levels.tick(r.t);
  TEST_ASSERT_EQUAL(w0, r.fs.writes);
  r.t += 1;
  r.levels.tick(r.t);  // 2 s after the last change: one write
  TEST_ASSERT_EQUAL(w0 + 1, r.fs.writes);
  TEST_ASSERT_EQUAL(60, r.store.get().lastVolume);
  TEST_ASSERT_EQUAL_UINT32(1, r.levels.view().lastSaves);
  r.t += 10000;
  r.levels.tick(r.t);
  TEST_ASSERT_EQUAL(w0 + 1, r.fs.writes);
  // MUTE does not overwrite last; a change in MUTE does (it is the remembered volume).
  r.levels.setMute(true, r.t);
  r.t += 5000;
  r.levels.tick(r.t);
  TEST_ASSERT_EQUAL(w0 + 1, r.fs.writes);
  r.levels.setVolume(40, r.t);
  r.levels.standby(r.t);  // standby writes at once
  TEST_ASSERT_EQUAL(w0 + 2, r.fs.writes);
  TEST_ASSERT_EQUAL(40, r.store.get().lastVolume);
  r.levels.wake(r.t);
  r.step();
  TEST_ASSERT_EQUAL(40, r.levels.view().volume);  // UX-LVL-003: 40 %, without MUTE
  TEST_ASSERT_FALSE(r.levels.view().muted);
  TEST_ASSERT_EQUAL(30, r.applied());
  // Restart: last volume from the file, no MUTE.
  Rig boot(false);
  boot.fs.files = r.fs.files;
  boot.store.load();
  boot.levels.begin(boot.t);
  TEST_ASSERT_EQUAL(40, boot.levels.view().volume);
  // A failed write is counted, retried only with the next change.
  r.levels.setVolume(41, r.t);
  r.fs.failRename = true;
  r.t += 3000;
  r.levels.tick(r.t);
  TEST_ASSERT_EQUAL_UINT32(1, r.levels.view().lastSaveFailures);
  const int w1 = r.fs.writes;
  r.t += 3000;
  r.levels.tick(r.t);
  TEST_ASSERT_EQUAL(w1, r.fs.writes);
  // A rejected settings file is never replaced automatically.
  Rig rej(false);
  rej.fs.files[kPath] = "VXUSbroken";
  rej.store.load();
  rej.levels.begin(rej.t);
  TEST_ASSERT_EQUAL_STRING("rejected", config::userLoadId(rej.store.loadStatus()));
  rej.levels.setVolume(70, rej.t);
  rej.levels.standby(rej.t);
  TEST_ASSERT_EQUAL(0, rej.fs.writes);
  TEST_ASSERT_TRUE(rej.fs.files[kPath] == "VXUSbroken");
}

void test_settings_storage_errors_change_nothing() {
  Rig r;
  const auto files = r.fs.files;
  audio::SettingsPatch p;
  p.maxVolume = 30;
  r.fs.failRename = true;
  TEST_ASSERT_EQUAL_STRING("storage_failed", st(r.patch(p)));
  r.step();
  TEST_ASSERT_EQUAL(19, r.applied());
  TEST_ASSERT_EQUAL(75, r.levels.view().settings.maxVolume);
  TEST_ASSERT_TRUE(r.fs.files == files);
  audio::SettingsPatch same;
  same.encoderMode = EncoderMode::Volume;
  TEST_ASSERT_EQUAL_STRING("unchanged", st(r.patch(same)));
  TEST_ASSERT_EQUAL(0, r.fs.writes - 1);  // only the failed attempt wrote a temp file
  // No storage: runtime volume/MUTE still work, settings refused.
  test::MemoryFs dummy;
  config::UserSettingsStore none(nullptr, "/voxone");
  none.load();
  FakeBackend be;
  audio::Engine e(be, audio::WatchdogConfig{}, [] { return true; }, [](const char*) {});
  audio::Controller c(e);
  audio::ControllerLevelPort port(c);
  audio::LevelControl lc(none, &port);
  lc.begin(0);
  TEST_ASSERT_EQUAL_STRING("changed", st(lc.setVolume(50, 0).status));
  TEST_ASSERT_EQUAL_STRING("storage_unavailable", st(lc.update(p, 0).status));
  // No audio service (port nullptr): the state is kept, nothing applied.
  config::UserSettingsStore s2(&dummy, "/voxone");
  s2.load();
  audio::LevelControl off(s2, nullptr);
  off.begin(0);
  const audio::LevelOutcome o = off.setVolume(60, 0);
  TEST_ASSERT_EQUAL_STRING("changed", st(o.status));
  TEST_ASSERT_EQUAL_UINT32(0, o.ticket);
}

void test_level_register_never_busy_and_coalesces() {
  Rig r;
  // The play/stop queue is full: levels still go through (never Busy), as one engine change.
  for (int i = 0; i < 4; ++i) TEST_ASSERT_EQUAL(0, (int)r.ctl.requestStop());
  TEST_ASSERT_EQUAL(static_cast<int>(audio::Error::Busy), static_cast<int>(r.ctl.requestStop()));
  const int calls = r.be.volumeCalls;
  uint32_t last = 0;
  for (int v = 1; v <= 10; ++v) {
    const audio::LevelOutcome o = r.levels.setVolume(v * 10, r.t);
    TEST_ASSERT_EQUAL_STRING("changed", st(o.status));
    TEST_ASSERT_TRUE(o.ticket > last);
    last = o.ticket;
  }
  r.step();
  TEST_ASSERT_EQUAL(calls + 1, r.be.volumeCalls);
  TEST_ASSERT_EQUAL(75, r.applied());
  TEST_ASSERT_EQUAL_UINT32(9, r.ctl.levelsCoalesced());
  const audio::Snapshot s = r.ctl.snapshot();
  TEST_ASSERT_EQUAL_UINT32(s.requestsAccepted, s.requestsApplied);
  TEST_ASSERT_TRUE(s.requestsApplied >= last);
  TEST_ASSERT_EQUAL(static_cast<int>(audio::Error::BadVolume), static_cast<int>(r.ctl.requestLevel(101)));
  TEST_ASSERT_EQUAL(static_cast<int>(audio::Error::BadVolume), static_cast<int>(r.ctl.requestLevel(-1)));
}

// M5b: settings revision - a writer that saw an older revision gets a conflict, nothing changes;
// the automatic last-volume write is not a user change (no false conflict while turning).
void test_settings_revision_conflict() {
  Rig r;
  const uint32_t r0 = r.levels.revision();
  audio::SettingsPatch b;
  b.brightness = 60;
  b.expectedRevision = r0;
  TEST_ASSERT_EQUAL_STRING("changed", st(r.patch(b)));
  TEST_ASSERT_EQUAL_UINT32(r0 + 1, r.levels.revision());
  TEST_ASSERT_EQUAL(60, r.levels.settings().brightness);
  const auto files = r.fs.files;
  audio::SettingsPatch stale;  // the menu draft started at r0
  stale.brightness = 30;
  stale.expectedRevision = r0;
  TEST_ASSERT_EQUAL_STRING("conflict", st(r.patch(stale)));
  TEST_ASSERT_EQUAL(60, r.levels.settings().brightness);
  TEST_ASSERT_TRUE(r.fs.files == files);
  audio::SettingsPatch bad;
  bad.brightness = 4;
  TEST_ASSERT_EQUAL_STRING("invalid_value", st(r.patch(bad)));
  bad.brightness = std::nullopt;
  bad.scrollSpeed = 9;
  TEST_ASSERT_EQUAL_STRING("invalid_value", st(r.patch(bad)));
  bad.scrollSpeed = std::nullopt;
  bad.scrollPauseDs = 101;
  TEST_ASSERT_EQUAL_STRING("invalid_value", st(r.patch(bad)));
  // last-volume writes (startup mode last) leave the revision alone
  audio::SettingsPatch last;
  last.startupMode = config::StartupMode::Last;
  r.patch(last);
  const uint32_t r1 = r.levels.revision();
  r.levels.setVolume(40, r.t);
  r.t += 3000;
  r.levels.tick(r.t);
  TEST_ASSERT_EQUAL(40, r.levels.settings().lastVolume);
  TEST_ASSERT_EQUAL_UINT32(r1, r.levels.revision());
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_defaults_and_ids);
  RUN_TEST(test_v1_file_reads_with_display_defaults);
  RUN_TEST(test_settings_revision_conflict);
  RUN_TEST(test_codec_roundtrip_limits_and_errors);
  RUN_TEST(test_store_load_never_writes_and_saves_atomically);
  RUN_TEST(test_store_faults_leave_file_and_values);
  RUN_TEST(test_store_corrupt_file_is_kept_as_evidence);
  RUN_TEST(test_mapping_rounding_and_bounds);
  RUN_TEST(test_boot_defaults_and_fixed_start);
  RUN_TEST(test_volume_limit_and_immediate_lowering);
  RUN_TEST(test_mute_is_temporary_and_keeps_the_volume);
  RUN_TEST(test_line_mode_blocks_volume_and_mute);
  RUN_TEST(test_last_volume_debounce_and_standby);
  RUN_TEST(test_settings_storage_errors_change_nothing);
  RUN_TEST(test_level_register_never_busy_and_coalesces);
  return UNITY_END();
}
