// Host test: SettingsStore load/fallback/validation and atomic save on a fault-injecting FS.
#include <unity.h>

#include <string>

#include "app/mechanisms.h"
#include "board/board.h"
#include "config/config_file.h"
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
  TEST_ASSERT_TRUE(decodeConfig(fs.files[kFile], back) == DecodeError::None);
  TEST_ASSERT_TRUE(back == defaultSelection(ctx()));
  TEST_ASSERT_EQUAL_STRING("st7796s_480x320", s.effective().slot(Slot::Display).c_str());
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
  std::string v2 = encodeConfig(defaultSelection(ctx()));
  v2[4] = 2;
  fs.files[kFile] = v2;
  SettingsStore s(ctx(), &fs, kDir);
  s.load();
  TEST_ASSERT_EQUAL_STRING("unsupported_version", decodeErrorId(s.decodeError()));
  TEST_ASSERT_TRUE(fs.files[kFile] == v2);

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
  TEST_ASSERT_TRUE(none.select(Slot::Display, "st7796s_480x320") == SetResult::Unchanged);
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
  stored.slot(Slot::AudioOut) = "pcm5102a";
  stored.slot(Slot::Input) = "ec11";
  stored.options = {"sd_card"};
  fs.files[kFile] = encodeConfig(stored);
  SettingsStore s(ctx(), &fs, kDir);
  s.load();
  TEST_ASSERT_EQUAL_STRING("ok", loadStatusId(s.loadStatus()));
  TEST_ASSERT_EQUAL_STRING("audio_none", s.effective().slot(Slot::AudioOut).c_str());
  TEST_ASSERT_EQUAL_STRING("input_none", s.effective().slot(Slot::Input).c_str());
  TEST_ASSERT_TRUE(s.effective().options.empty());
  TEST_ASSERT_EQUAL(3, s.issues().size());
  TEST_ASSERT_EQUAL(0, fs.writes);
}

void test_bench_rejects_planned_choices_without_writing() {
  MemoryFs fs;
  SettingsStore s(ctx(), &fs, kDir);
  s.load();
  const int w = fs.writes;
  TEST_ASSERT_TRUE(s.select(Slot::AudioOut, "pcm5102a") == SetResult::Planned);
  TEST_ASSERT_TRUE(s.select(Slot::Display, "ssd1322_256x64") == SetResult::Planned);
  TEST_ASSERT_TRUE(s.select(Slot::Display, "st7789_240x320") == SetResult::UnknownId);
  TEST_ASSERT_TRUE(s.select(Slot::Power, "soft_standby") == SetResult::Planned);
  TEST_ASSERT_TRUE(s.setOption("ir_receiver", true) == SetResult::Planned);
  TEST_ASSERT_TRUE(s.select(Slot::Display, "st7796s_480x320") == SetResult::Unchanged);
  TEST_ASSERT_EQUAL(w, fs.writes);
  TEST_ASSERT_TRUE(s.stored() == defaultSelection(ctx()));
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
    TEST_ASSERT_EQUAL_STRING("panel_a", s.stored().slot(Slot::Display).c_str());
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
  TEST_ASSERT_EQUAL_STRING("panel_a", reboot.stored().slot(Slot::Display).c_str());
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
  RUN_TEST(test_bench_rejects_planned_choices_without_writing);
  RUN_TEST(test_change_is_saved_and_needs_restart);
  RUN_TEST(test_save_is_atomic_under_faults);
  RUN_TEST(test_save_after_rejection_preserves_evidence);
  return UNITY_END();
}
