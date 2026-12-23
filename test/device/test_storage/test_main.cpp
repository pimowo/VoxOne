// On-target test (L0, voxone-bench): LittleFS data partition, FileSystem adapter and
// SettingsStore on the real flash. Works only in /voxone-test (removed at start and end); the
// application's /voxone/hardware.cfg is only read.
// Build: pio test -e voxone-bench --without-uploading --without-testing; flash app0 via the
// bridge; the result line "DEVTEST result=..." repeats every 5 s on the USB console.
#include <Arduino.h>
#include <LittleFS.h>
#include <unity.h>

#include <string>

#include "app/mechanisms.h"
#include "board/board.h"
#include "config/config_file.h"
#include "config/settings_store.h"
#include "storage/data_partition.h"
#include "storage/littlefs_file_system.h"

using namespace voxone;
using namespace voxone::config;

namespace {

constexpr const char* kDir = "/voxone-test";
storage::LittleFsFileSystem gFs;
storage::MountResult gMount;
int gFailures = -1;

const BuildContext& ctx() {
  static const BoardDescriptor& b = board();
  static const BuildContext c{catalog(), builtMechanisms(), {b.fitted, b.fittedCount}};
  return c;
}

void wipe() {
  for (const char* f : {"/voxone-test/hardware.cfg", "/voxone-test/hardware.cfg.tmp",
                        "/voxone-test/hardware.cfg.rejected", "/voxone-test/a", "/voxone-test/b"}) {
    gFs.remove(f);
  }
  LittleFS.rmdir(kDir);
}

}  // namespace

void setUp() {}
void tearDown() {}

void test_partition_mounted() {
  TEST_ASSERT_TRUE_MESSAGE(gMount.ok(), storage::mountStatusId(gMount.status));
  TEST_ASSERT_EQUAL_UINT32(0x3D0000, gMount.partitionBytes);
  TEST_ASSERT_TRUE(gMount.totalBytes > 3u * 1024u * 1024u);
}

void test_write_read_rename_replace() {
  TEST_ASSERT_TRUE(gFs.makeDir(kDir));
  TEST_ASSERT_TRUE(gFs.write("/voxone-test/a", "old-content"));
  TEST_ASSERT_TRUE(gFs.write("/voxone-test/b", "new"));
  TEST_ASSERT_TRUE(gFs.rename("/voxone-test/b", "/voxone-test/a"));  // replaces existing file
  std::string out;
  TEST_ASSERT_TRUE(gFs.read("/voxone-test/a", out, 64) == storage::ReadResult::Ok);
  TEST_ASSERT_EQUAL_STRING("new", out.c_str());
  TEST_ASSERT_FALSE(gFs.exists("/voxone-test/b"));
  TEST_ASSERT_TRUE(gFs.read("/voxone-test/a", out, 2) == storage::ReadResult::TooLarge);
  TEST_ASSERT_TRUE(gFs.read("/voxone-test/none", out, 64) == storage::ReadResult::Missing);
}

void test_store_create_reload_without_write() {
  SettingsStore s(ctx(), &gFs, kDir);
  s.load();
  TEST_ASSERT_EQUAL_STRING("created", loadStatusId(s.loadStatus()));
  SettingsStore again(ctx(), &gFs, kDir);
  again.load();
  TEST_ASSERT_EQUAL_STRING("ok", loadStatusId(again.loadStatus()));
  TEST_ASSERT_EQUAL(0, again.writes());
  TEST_ASSERT_TRUE(again.effective() == defaultSelection(ctx()));
}

void test_store_rejects_corrupt_file_and_keeps_it() {
  std::string bytes;
  TEST_ASSERT_TRUE(gFs.read("/voxone-test/hardware.cfg", bytes, kMaxFileSize) == storage::ReadResult::Ok);
  bytes[bytes.size() - 3] ^= 0x20;
  TEST_ASSERT_TRUE(gFs.write("/voxone-test/hardware.cfg", bytes));
  SettingsStore s(ctx(), &gFs, kDir);
  s.load();
  TEST_ASSERT_EQUAL_STRING("rejected", loadStatusId(s.loadStatus()));
  TEST_ASSERT_EQUAL_STRING("crc_mismatch", decodeErrorId(s.decodeError()));
  std::string after;
  gFs.read("/voxone-test/hardware.cfg", after, kMaxFileSize);
  TEST_ASSERT_TRUE(after == bytes);
  TEST_ASSERT_TRUE(s.effective() == defaultSelection(ctx()));
}

void test_leftover_temp_file_is_ignored() {
  SettingsStore fresh(ctx(), &gFs, kDir);
  gFs.remove("/voxone-test/hardware.cfg");
  fresh.load();  // recreate a valid file
  std::string good;
  gFs.read("/voxone-test/hardware.cfg", good, kMaxFileSize);
  TEST_ASSERT_TRUE(gFs.write("/voxone-test/hardware.cfg.tmp", good.substr(0, 10)));  // interrupted save
  SettingsStore s(ctx(), &gFs, kDir);
  s.load();
  TEST_ASSERT_EQUAL_STRING("ok", loadStatusId(s.loadStatus()));
  TEST_ASSERT_FALSE(gFs.exists("/voxone-test/hardware.cfg.tmp"));
}

void test_application_config_is_valid() {
  std::string bytes;
  const storage::ReadResult r = gFs.read("/voxone/hardware.cfg", bytes, kMaxFileSize);
  TEST_ASSERT_TRUE_MESSAGE(r == storage::ReadResult::Ok, "app config missing (boot the app first)");
  Selection s;
  TEST_ASSERT_TRUE(decodeConfig(bytes, s) == DecodeError::None);
  TEST_ASSERT_EQUAL_STRING("st7796s_480x320", s.slot(Slot::Display).c_str());
}

void setup() {
  Serial.begin(115200);
  const uint32_t t0 = millis();
  while (!Serial && millis() - t0 < 10000) delay(10);
  delay(500);
  gMount = storage::mountDataPartition();
  wipe();
  UNITY_BEGIN();
  RUN_TEST(test_partition_mounted);
  RUN_TEST(test_write_read_rename_replace);
  RUN_TEST(test_store_create_reload_without_write);
  RUN_TEST(test_store_rejects_corrupt_file_and_keeps_it);
  RUN_TEST(test_leftover_temp_file_is_ignored);
  RUN_TEST(test_application_config_is_valid);
  gFailures = UNITY_END();
  wipe();
}

void loop() {
  Serial.printf("DEVTEST result=%s failures=%d storage=%s used=%lu\n", gFailures == 0 ? "PASS" : "FAIL",
                gFailures, storage::mountStatusId(gMount.status), static_cast<unsigned long>(LittleFS.usedBytes()));
  delay(5000);
}
