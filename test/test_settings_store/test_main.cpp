// Host test: SettingsStore load/fallback/validation and atomic save on a fault-injecting FS.
#include <unity.h>

#include <string>

#include "app/mechanisms.h"
#include "board/board.h"
#include "config/config_file.h"
#include "config/crc32.h"
#include "config/settings_store.h"
#include "support/memory_fs.h"

using namespace voxone::config;
using voxone::test::MemoryFs;

namespace {

const BuildContext& ctx() {
  static const voxone::BoardDescriptor& b = voxone::board();
  static const BuildContext c{catalog(), voxone::builtMechanisms(), {b.fitted, b.fittedCount}};
  return c;
}

// A second catalog where an option and a display are selectable, to exercise real changes.
constexpr CatalogItem kItems[] = {
    {"panel_a", "A", Category::Display, Maturity::Supported, {"m1"}, false, nullptr, true},
    {"panel_b", "B", Category::Display, Maturity::Supported, {"m1"}, false, nullptr, false},
    {"panel_p", "P", Category::Display, Maturity::Planned, {"m2"}, false, nullptr, false},
    {"opt_ok", "O", Category::Option, Maturity::Supported, {"m1"}, false, nullptr, false},
};
constexpr Catalog kCat = {kItems, 4};
constexpr const char* kMech[] = {"m1"};
const BuildContext kCtx{kCat, {kMech, 1}, {nullptr, 0}};

const char* kDir = "/voxone";
const std::string kFile = "/voxone/hardware.cfg";

// The same selection in format v1 (M2b..M3a): version 1, CRC recomputed.
std::string asV1(const Selection& s) {
  std::string f = encodeConfig(s);
  f[4] = 1;
  f[5] = 0;
  const auto* p = reinterpret_cast<const uint8_t*>(f.data());
  const uint32_t crc = crc32(p + kHeaderSize, f.size() - kHeaderSize, crc32(p, 12));
  for (int i = 0; i < 4; ++i) f[12 + i] = static_cast<char>((crc >> (8 * i)) & 0xFF);
  return f;
}

// What M2b..M3a wrote on the bench: the then-defaults as ids (PCM5102A was planned).
Selection benchV1() {
  Selection s;
  s.slot(Slot::Display) = "st7796s_480x320";
  s.slot(Slot::AudioOut) = "audio_none";
  s.slot(Slot::Input) = "input_none";
  return s;
}

std::string fileWithDisplay(const char* id) {
  Selection s;
  s.slot(Slot::Display) = id;
  return encodeConfig(s);
}

}  // namespace

void setUp() {}
void tearDown() {}

void test_missing_file_creates_defaults_once() {
  MemoryFs fs;
  SettingsStore s(ctx(), &fs, kDir);
  s.load();
  TEST_ASSERT_EQUAL_STRING("created", loadStatusId(s.loadStatus()));
  TEST_ASSERT_EQUAL(1, s.writes());
  TEST_ASSERT_TRUE(fs.files.count(kFile) == 1);
  TEST_ASSERT_TRUE(fs.files.count("/voxone/hardware.cfg.tmp") == 0);
  Selection back;
  uint16_t version = 0;
  TEST_ASSERT_TRUE(decodeConfig(fs.files[kFile], back, &version) == DecodeError::None);
  TEST_ASSERT_EQUAL(2, version);
  TEST_ASSERT_TRUE(back == Selection{});  // all auto
  TEST_ASSERT_TRUE(s.stored() == Selection{});
  TEST_ASSERT_TRUE(s.effective() == defaultSelection(ctx()));
  TEST_ASSERT_EQUAL_STRING("st7796s_480x320", s.effective().slot(Slot::Display).c_str());
  TEST_ASSERT_EQUAL_STRING("pcm5102a", s.effective().slot(Slot::AudioOut).c_str());
  TEST_ASSERT_FALSE(s.restartRequired());

  // Next boot: valid file, nothing written.
  const int writesBefore = fs.writes;
  SettingsStore again(ctx(), &fs, kDir);
  again.load();
  TEST_ASSERT_EQUAL_STRING("ok", loadStatusId(again.loadStatus()));
  TEST_ASSERT_EQUAL(0, again.writes());
  TEST_ASSERT_EQUAL(writesBefore, fs.writes);
}

void test_corrupt_file_falls_back_and_is_kept() {
  MemoryFs fs;
  std::string bad = encodeConfig(defaultSelection(ctx()));
  bad[bad.size() - 2] = 'X';
  fs.files[kFile] = bad;
  SettingsStore s(ctx(), &fs, kDir);
  s.load();
  TEST_ASSERT_EQUAL_STRING("rejected", loadStatusId(s.loadStatus()));
  TEST_ASSERT_EQUAL_STRING("crc_mismatch", decodeErrorId(s.decodeError()));
  TEST_ASSERT_TRUE(s.effective() == defaultSelection(ctx()));
  TEST_ASSERT_EQUAL(0, fs.writes);
  TEST_ASSERT_TRUE(fs.files[kFile] == bad);  // evidence untouched
}

void test_future_version_and_oversize_are_rejected_untouched() {
  MemoryFs fs;
  std::string v3 = encodeConfig(defaultSelection(ctx()));
  v3[4] = 3;
  fs.files[kFile] = v3;
  SettingsStore s(ctx(), &fs, kDir);
  s.load();
  TEST_ASSERT_EQUAL_STRING("unsupported_version", decodeErrorId(s.decodeError()));
  TEST_ASSERT_TRUE(fs.files[kFile] == v3);
  TEST_ASSERT_TRUE(s.effective() == defaultSelection(ctx()));

  fs.files[kFile] = std::string(kMaxFileSize + 1, 'x');
  s.load();
  TEST_ASSERT_EQUAL_STRING("rejected", loadStatusId(s.loadStatus()));
  TEST_ASSERT_EQUAL_STRING("too_large", decodeErrorId(s.decodeError()));
  TEST_ASSERT_EQUAL(0, fs.writes);
}

void test_read_error_and_no_storage() {
  MemoryFs fs;
  fs.files[kFile] = fileWithDisplay("st7796s_480x320");
  fs.failRead = true;
  SettingsStore s(ctx(), &fs, kDir);
  s.load();
  TEST_ASSERT_EQUAL_STRING("read_failed", loadStatusId(s.loadStatus()));
  TEST_ASSERT_TRUE(s.effective() == defaultSelection(ctx()));

  SettingsStore none(ctx(), nullptr, kDir);
  none.load();
  TEST_ASSERT_EQUAL_STRING("storage_unavailable", loadStatusId(none.loadStatus()));
  TEST_ASSERT_TRUE(none.effective() == defaultSelection(ctx()));
  TEST_ASSERT_TRUE(none.select(Slot::Display, "st7796s_480x320") == SetResult::StorageUnavailable);
  TEST_ASSERT_TRUE(none.setOption("sd_card", true) == SetResult::Planned);

  MemoryFs noDir;
  noDir.failMkdir = true;
  SettingsStore s2(ctx(), &noDir, kDir);
  s2.load();
  TEST_ASSERT_EQUAL_STRING("storage_unavailable", loadStatusId(s2.loadStatus()));
}

void test_create_failure_keeps_defaults_in_ram() {
  MemoryFs fs;
  fs.writePrefixOnFail = 5;
  SettingsStore s(ctx(), &fs, kDir);
  s.load();
  TEST_ASSERT_EQUAL_STRING("create_failed", loadStatusId(s.loadStatus()));
  TEST_ASSERT_TRUE(fs.files.count(kFile) == 0);
  TEST_ASSERT_TRUE(fs.files.count("/voxone/hardware.cfg.tmp") == 0);
  TEST_ASSERT_TRUE(s.effective() == defaultSelection(ctx()));
}

// Stored planned/unknown values (e.g. edited or from another build) never become effective.
void test_stored_planned_value_is_not_enabled() {
  MemoryFs fs;
  Selection stored = defaultSelection(ctx());
  stored.slot(Slot::AudioOut) = "max98357a_mono";
  stored.slot(Slot::Input) = "no_such_input";
  stored.options = {"sd_card"};
  fs.files[kFile] = encodeConfig(stored);
  SettingsStore s(ctx(), &fs, kDir);
  s.load();
  TEST_ASSERT_EQUAL_STRING("ok", loadStatusId(s.loadStatus()));
  TEST_ASSERT_EQUAL_STRING("pcm5102a", s.effective().slot(Slot::AudioOut).c_str());  // default
  TEST_ASSERT_EQUAL_STRING("ec11", s.effective().slot(Slot::Input).c_str());  // the default (M5b)
  TEST_ASSERT_TRUE(s.effective().options.empty());
  TEST_ASSERT_EQUAL(3, s.issues().size());
  TEST_ASSERT_EQUAL(0, fs.writes);
}

// Items deferred after Stable 1.0 are gone from the catalog: stored ids fall back, reported.
void test_removed_post_stable_ids_fall_back() {
  MemoryFs fs;
  Selection stored;
  stored.slot(Slot::Display) = "gc9a01a_240x240";
  stored.slot(Slot::AudioOut) = "adau1701_dspmini";
  stored.slot(Slot::Power) = "hard_power";
  stored.options = {"eth_w5500", "ir_receiver"};
  fs.files[kFile] = encodeConfig(stored);
  SettingsStore s(ctx(), &fs, kDir);
  s.load();
  TEST_ASSERT_TRUE(s.effective() == defaultSelection(ctx()));
  TEST_ASSERT_EQUAL(5, s.issues().size());
  for (const Issue& i : s.issues()) TEST_ASSERT_EQUAL_STRING("unknown_id", i.code);
  TEST_ASSERT_EQUAL(0, fs.writes);
}

// v1 -> v2: the bench file written by M2b..M3a (audio_none placeholder) becomes all-auto, is
// rewritten once, and PCM5102A is effective without any user action.
void test_v1_bench_file_is_migrated_once() {
  MemoryFs fs;
  fs.files[kFile] = asV1(benchV1());
  SettingsStore s(ctx(), &fs, kDir);
  s.load();
  TEST_ASSERT_EQUAL_STRING("migrated", loadStatusId(s.loadStatus()));
  TEST_ASSERT_EQUAL(1, s.writes());
  TEST_ASSERT_TRUE(s.stored() == Selection{});
  TEST_ASSERT_EQUAL_STRING("pcm5102a", s.effective().slot(Slot::AudioOut).c_str());
  TEST_ASSERT_EQUAL_STRING("st7796s_480x320", s.effective().slot(Slot::Display).c_str());
  TEST_ASSERT_TRUE(s.issues().empty());
  TEST_ASSERT_FALSE(s.restartRequired());
  Selection back;
  uint16_t version = 0;
  TEST_ASSERT_TRUE(decodeConfig(fs.files[kFile], back, &version) == DecodeError::None);
  TEST_ASSERT_EQUAL(2, version);
  TEST_ASSERT_TRUE(back == Selection{});
  TEST_ASSERT_TRUE(fs.files.count("/voxone/hardware.cfg.tmp") == 0);
  TEST_ASSERT_TRUE(fs.files.count("/voxone/hardware.cfg.rejected") == 0);

  const int writes = fs.writes;  // next boot: v2, nothing written
  SettingsStore again(ctx(), &fs, kDir);
  again.load();
  TEST_ASSERT_EQUAL_STRING("ok", loadStatusId(again.loadStatus()));
  TEST_ASSERT_EQUAL(writes, fs.writes);
  TEST_ASSERT_EQUAL_STRING("pcm5102a", again.effective().slot(Slot::AudioOut).c_str());
}

void test_v1_options_are_kept_and_failed_migration_keeps_file() {
  Selection v1 = benchV1();
  v1.options = {"rtc_ds3231", "sd_card"};
  TEST_ASSERT_TRUE(migrateFromV1(v1).options == v1.options);
  TEST_ASSERT_TRUE(migrateFromV1(v1).slots == Selection{}.slots);

  for (int fault = 0; fault < 3; ++fault) {
    MemoryFs fs;
    const std::string original = asV1(benchV1());
    fs.files[kFile] = original;
    if (fault == 0) fs.writePrefixOnFail = 7;
    if (fault == 1) fs.corruptRead = true;
    if (fault == 2) fs.failRename = true;
    SettingsStore s(ctx(), &fs, kDir);
    s.load();
    TEST_ASSERT_EQUAL_STRING("migrate_failed", loadStatusId(s.loadStatus()));
    TEST_ASSERT_TRUE(fs.files[kFile] == original);  // v1 kept, migrated again next boot
    TEST_ASSERT_TRUE(fs.files.count("/voxone/hardware.cfg.tmp") == 0);
    TEST_ASSERT_EQUAL_STRING("pcm5102a", s.effective().slot(Slot::AudioOut).c_str());
  }
}

// v2 keeps a deliberate choice: audio_none chosen on purpose stays none although the default
// is PCM5102A; auto follows the default.
void test_v2_explicit_none_is_a_choice() {
  MemoryFs fs;
  SettingsStore s(ctx(), &fs, kDir);
  s.load();
  TEST_ASSERT_TRUE(s.select(Slot::AudioOut, "audio_none") == SetResult::Changed);
  TEST_ASSERT_TRUE(s.restartRequired());
  SettingsStore reboot(ctx(), &fs, kDir);
  reboot.load();
  TEST_ASSERT_EQUAL_STRING("ok", loadStatusId(reboot.loadStatus()));
  TEST_ASSERT_EQUAL_STRING("audio_none", reboot.stored().slot(Slot::AudioOut).c_str());
  TEST_ASSERT_EQUAL_STRING("audio_none", reboot.effective().slot(Slot::AudioOut).c_str());
  TEST_ASSERT_TRUE(reboot.select(Slot::AudioOut, "audio_none") == SetResult::Unchanged);
  TEST_ASSERT_TRUE(reboot.select(Slot::AudioOut, "pcm5102a") == SetResult::Changed);
  SettingsStore back(ctx(), &fs, kDir);
  back.load();
  TEST_ASSERT_EQUAL_STRING("pcm5102a", back.effective().slot(Slot::AudioOut).c_str());
}

void test_bench_rejects_planned_choices_without_writing() {
  MemoryFs fs;
  SettingsStore s(ctx(), &fs, kDir);
  s.load();
  const int w = fs.writes;
  TEST_ASSERT_TRUE(s.select(Slot::AudioOut, "max98357a_mono") == SetResult::Planned);
  TEST_ASSERT_TRUE(s.select(Slot::Display, "ssd1322_256x64") == SetResult::Planned);
  TEST_ASSERT_TRUE(s.select(Slot::Display, "st7789_240x320") == SetResult::UnknownId);
  TEST_ASSERT_TRUE(s.select(Slot::Display, "gc9a01a_240x240") == SetResult::UnknownId);  // post-Stable
  TEST_ASSERT_TRUE(s.select(Slot::Power, "mute_only") == SetResult::Planned);
  TEST_ASSERT_TRUE(s.setOption("sd_card", true) == SetResult::Planned);
  TEST_ASSERT_TRUE(s.setOption("ir_receiver", true) == SetResult::UnknownId);  // post-Stable
  TEST_ASSERT_EQUAL(w, fs.writes);
  TEST_ASSERT_TRUE(s.stored() == Selection{});
}

void test_change_is_saved_and_needs_restart() {
  MemoryFs fs;
  SettingsStore s(kCtx, &fs, kDir);
  s.load();
  TEST_ASSERT_EQUAL_STRING("panel_a", s.effective().slot(Slot::Display).c_str());
  TEST_ASSERT_TRUE(s.select(Slot::Display, "panel_b") == SetResult::Changed);
  TEST_ASSERT_EQUAL_STRING("panel_b", s.stored().slot(Slot::Display).c_str());
  TEST_ASSERT_EQUAL_STRING("panel_a", s.effective().slot(Slot::Display).c_str());  // not applied live
  TEST_ASSERT_TRUE(s.restartRequired());
  TEST_ASSERT_TRUE(s.select(Slot::Display, "panel_b") == SetResult::Unchanged);
  TEST_ASSERT_EQUAL(2, s.writes());
  TEST_ASSERT_TRUE(s.select(Slot::Display, "panel_p") == SetResult::Planned);
  TEST_ASSERT_EQUAL_STRING("panel_b", s.stored().slot(Slot::Display).c_str());  // unchanged
  TEST_ASSERT_TRUE(s.select(Slot::Display, "panel_a") == SetResult::Changed);
  TEST_ASSERT_FALSE(s.restartRequired());  // back to what runs now
  TEST_ASSERT_TRUE(s.setOption("opt_ok", true) == SetResult::Changed);
  TEST_ASSERT_TRUE(s.restartRequired());

  SettingsStore reboot(kCtx, &fs, kDir);
  reboot.load();
  TEST_ASSERT_EQUAL_STRING("ok", loadStatusId(reboot.loadStatus()));
  TEST_ASSERT_TRUE(reboot.effective().optionEnabled("opt_ok"));
  TEST_ASSERT_FALSE(reboot.restartRequired());
}

// Power loss / I/O failure at every step of a save: after "reboot" the file is either the old or
// the new complete config, never a partial one, and the failed request is reported.
void test_save_is_atomic_under_faults() {
  for (int fault = 0; fault < 4; ++fault) {
    MemoryFs fs;
    SettingsStore s(kCtx, &fs, kDir);
    s.load();
    const std::string before = fs.files[kFile];
    switch (fault) {
      case 0: fs.writePrefixOnFail = 0; break;   // nothing written
      case 1: fs.writePrefixOnFail = 10; break;  // power loss mid-write
      case 2: fs.corruptRead = true; break;      // read-back mismatch
      case 3: fs.failRename = true; break;       // commit step fails
    }
    TEST_ASSERT_TRUE(s.select(Slot::Display, "panel_b") == SetResult::StorageFailed);
    TEST_ASSERT_EQUAL_STRING("", s.stored().slot(Slot::Display).c_str());  // still auto
    TEST_ASSERT_TRUE(fs.files[kFile] == before);
    TEST_ASSERT_TRUE(fs.files.count("/voxone/hardware.cfg.tmp") == 0);
  }
  // Interrupted after the temp file was complete but before the rename (crash, no cleanup).
  MemoryFs fs;
  SettingsStore s(kCtx, &fs, kDir);
  s.load();
  const std::string before = fs.files[kFile];
  fs.files["/voxone/hardware.cfg.tmp"] = fileWithDisplay("panel_b");
  SettingsStore reboot(kCtx, &fs, kDir);
  reboot.load();
  TEST_ASSERT_EQUAL_STRING("", reboot.stored().slot(Slot::Display).c_str());
  TEST_ASSERT_EQUAL_STRING("panel_a", reboot.effective().slot(Slot::Display).c_str());
  TEST_ASSERT_TRUE(fs.files[kFile] == before);
  TEST_ASSERT_TRUE(fs.files.count("/voxone/hardware.cfg.tmp") == 0);
}

// Saving over a rejected file keeps that file once as hardware.cfg.rejected.
void test_save_after_rejection_preserves_evidence() {
  MemoryFs fs;
  fs.files[kFile] = "garbage";
  SettingsStore s(kCtx, &fs, kDir);
  s.load();
  TEST_ASSERT_EQUAL_STRING("bad_magic", decodeErrorId(s.decodeError()));
  TEST_ASSERT_TRUE(s.select(Slot::Display, "panel_b") == SetResult::Changed);
  TEST_ASSERT_TRUE(fs.files["/voxone/hardware.cfg.rejected"] == "garbage");
  TEST_ASSERT_EQUAL_STRING("ok", loadStatusId(s.loadStatus()));
  Selection back;
  TEST_ASSERT_TRUE(decodeConfig(fs.files[kFile], back) == DecodeError::None);
  TEST_ASSERT_EQUAL_STRING("panel_b", back.slot(Slot::Display).c_str());
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_missing_file_creates_defaults_once);
  RUN_TEST(test_corrupt_file_falls_back_and_is_kept);
  RUN_TEST(test_future_version_and_oversize_are_rejected_untouched);
  RUN_TEST(test_read_error_and_no_storage);
  RUN_TEST(test_create_failure_keeps_defaults_in_ram);
  RUN_TEST(test_stored_planned_value_is_not_enabled);
  RUN_TEST(test_removed_post_stable_ids_fall_back);
  RUN_TEST(test_v1_bench_file_is_migrated_once);
  RUN_TEST(test_v1_options_are_kept_and_failed_migration_keeps_file);
  RUN_TEST(test_v2_explicit_none_is_a_choice);
  RUN_TEST(test_bench_rejects_planned_choices_without_writing);
  RUN_TEST(test_change_is_saved_and_needs_restart);
  RUN_TEST(test_save_is_atomic_under_faults);
  RUN_TEST(test_save_after_rejection_preserves_evidence);
  return UNITY_END();
}
