// VoxOne GEN2 boot image (M2b): platform facts, board check, data partition, hardware config and
// capability catalog, ST7796S orientation test pattern, read-only HTTP API v2 + "Sprzęt" page.
// No audio, input, menu or write path over the network. Wi-Fi only on voxone-bench, from
// credentials given on the USB console into RAM for one boot (net/bench_provisioning.h).
//
// PIO_UNIT_TESTING: on-target test images (test/device/*) provide their own setup()/loop().
#ifndef PIO_UNIT_TESTING

#include <Arduino.h>
#include <esp_heap_caps.h>
#include <LittleFS.h>
#include <esp_psram.h>

#include "api/api_v2.h"
#include "api/web_assets.h"
#include "app/mechanisms.h"
#include "app/test_pattern.h"
#include "app/version.h"
#include "board/board.h"
#include "board/board_check.h"
#include "config/settings_store.h"
#include "drivers/st7796s.h"
#include "net/bench_provisioning.h"
#include "net/http_server.h"
#include "net/wifi_sta.h"
#include "platform/system_report.h"
#include "storage/data_partition.h"
#include "storage/littlefs_file_system.h"

namespace {

constexpr uint32_t kConsoleWaitMs = 3000;  // give the USB host time to open the CDC port
constexpr uint32_t kFramePeriodMs = 100;
constexpr uint32_t kStatusPeriodMs = 10000;
constexpr const char* kConfigDir = "/voxone";
constexpr const char* kPanelId = "st7796s_480x320";
constexpr int kConsoleBytesPerLoop = 256;

const voxone::BoardDescriptor& gBoard = voxone::board();
const voxone::config::BuildContext gCtx{voxone::config::catalog(), voxone::builtMechanisms(),
                                        {gBoard.fitted, gBoard.fittedCount}};
voxone::St7796s gPanel(gBoard.displayBus, gBoard.panel);
voxone::TestPattern gPattern(gPanel);
voxone::storage::LittleFsFileSystem gFs;
voxone::storage::MountResult gMount{};
voxone::config::SettingsStore* gSettings = nullptr;
voxone::api::ServiceStates gServices{"absent", "absent", "absent", "absent"};
voxone::api::Sources* gApi = nullptr;
bool gPanelUp = false;
bool gHttpUp = false;
uint32_t gFrame = 0;
uint32_t gNextFrameMs = 0;
uint32_t gNextStatusMs = 0;

#if VOXONE_BENCH_PROVISIONING
// Lab-only: credentials go from the console line straight into the Wi-Fi driver (RAM only).
voxone::net::bench::Console gConsole(
    [](const voxone::net::bench::Credentials& c) {
      return voxone::net::startWifi(c.ssid, c.ssidLen, c.password, c.passwordLen);
    },
    [](const char* reply) { Serial.println(reply); });
#endif

voxone::api::SystemInfo systemInfo() {
  voxone::api::SystemInfo i;
  i.firmware = voxone::kFirmwareVersion;
  i.build = voxone::kBuildId;
  i.chip = "esp32s3";
  i.psramBytes = static_cast<uint32_t>(esp_psram_get_size());
  i.flashBytes = ESP.getFlashChipSize();
  i.uptimeS = millis() / 1000;
  i.heapFree = heap_caps_get_free_size(MALLOC_CAP_INTERNAL);
  i.heapMin = heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL);
  i.storageState = voxone::storage::mountStatusId(gMount.status);
  i.storageTotal = gMount.totalBytes;
  i.storageUsed = gMount.ok() ? static_cast<uint32_t>(LittleFS.usedBytes()) : 0;
  i.networkState = voxone::net::wifiStateId(voxone::net::wifiState());
  i.ip = voxone::net::wifiIp();
  return i;
}

void reportConfig() {
  using namespace voxone::config;
  const SettingsStore& s = *gSettings;
  Serial.printf("CONFIG load=%s reason=%s writes=%lu restart_required=%d\n", loadStatusId(s.loadStatus()),
                decodeErrorId(s.decodeError()), static_cast<unsigned long>(s.writes()),
                s.restartRequired() ? 1 : 0);
  for (Slot slot : kSlots) {
    Serial.printf("CONFIG %s stored=%s effective=%s\n", slotKey(slot), s.stored().slot(slot).c_str(),
                  s.effective().slot(slot).c_str());
  }
  Serial.printf("CONFIG options=%u issues=%u\n", static_cast<unsigned>(s.effective().options.size()),
                static_cast<unsigned>(s.issues().size()));
  for (const Issue& i : s.issues()) {
    Serial.printf("CONFIG issue key=%s value=%s code=%s\n", i.key.c_str(), i.value.c_str(), i.code);
  }
  Serial.printf("CATALOG items=%u capabilities=", static_cast<unsigned>(gCtx.catalog.count));
  for (size_t n = 0; n < gCtx.catalog.count; ++n) {
    if (availability(gCtx, gCtx.catalog.items[n], s.effective()).available()) {
      Serial.printf("%s ", gCtx.catalog.items[n].id);
    }
  }
  Serial.println();
}

}  // namespace

void setup() {
  Serial.begin(115200);
  const uint32_t t0 = millis();
  while (!Serial && millis() - t0 < kConsoleWaitMs) delay(10);

  Serial.printf("\nBOOT VoxOne fw=%s build=%s board=%s\n", voxone::kFirmwareVersion,
                voxone::kBuildId, gBoard.name);
  const voxone::SystemHealth health = voxone::reportSystem(gBoard.psramBytes);

  const voxone::BoardCheck check = voxone::checkBoard(gBoard);
  Serial.printf("BOARD check=%s signal=%s pin=%d\n", voxone::boardErrorName(check.error),
                check.signal ? check.signal : "-", check.pin);

  gMount = voxone::storage::mountDataPartition();
  Serial.printf("STORAGE fs=littlefs label=%s state=%s partition=%lu total=%lu used=%lu mount_ms=%lu "
                "format_ms=%lu\n",
                voxone::storage::kDataLabel, voxone::storage::mountStatusId(gMount.status),
                static_cast<unsigned long>(gMount.partitionBytes), static_cast<unsigned long>(gMount.totalBytes),
                static_cast<unsigned long>(gMount.usedBytes), static_cast<unsigned long>(gMount.mountMs),
                static_cast<unsigned long>(gMount.formatMs));

  static voxone::config::SettingsStore settings(gCtx, gMount.ok() ? &gFs : nullptr, kConfigDir);
  gSettings = &settings;
  settings.load();
  reportConfig();

  // The panel runs only if the validated config selects it (catalog -> mechanism).
  if (check.error == voxone::BoardError::None &&
      settings.effective().slot(voxone::config::Slot::Display) == kPanelId) {
    gPanel.begin();
    gPattern.drawStatic(voxone::kBuildId);
    gPanelUp = true;
    const voxone::gfx::Size sz = gPanel.size();
    Serial.printf("PANEL st7796s %ux%u rotation=%u spi_hz=%lu\n", sz.width, sz.height,
                  static_cast<unsigned>(gPanel.rotation()),
                  static_cast<unsigned long>(gBoard.panel.spiHz));
  }
  gServices[static_cast<size_t>(voxone::config::Slot::Display)] = gPanelUp ? "ready" : "absent";

  static voxone::api::Sources api{gCtx, settings, gBoard.name, gServices, systemInfo, voxone::api::findWebAsset};
  gApi = &api;
#if VOXONE_BENCH_PROVISIONING
  Serial.println("NET wifi=off reason=awaiting-console-provisioning");
#else
  Serial.println("NET wifi=off reason=no-provisioning");
#endif

  // loopTask is watched by the task watchdog (5 s, panic) on top of the CPU0 idle task.
  enableLoopWDT();
  voxone::reportTasks();
  const bool ready = health.ok() && gPanelUp && gMount.ok();
  Serial.printf("%s fw=%s build=%s board=%s storage=%s config=%s\n", ready ? "READY" : "DEGRADED",
                voxone::kFirmwareVersion, voxone::kBuildId, gBoard.name,
                voxone::storage::mountStatusId(gMount.status),
                voxone::config::loadStatusId(settings.loadStatus()));
  gNextFrameMs = millis();
  gNextStatusMs = millis() + kStatusPeriodMs;
}

void loop() {
  const uint32_t now = millis();
  if (gPanelUp && static_cast<int32_t>(now - gNextFrameMs) >= 0) {
    gPattern.drawFrame(gFrame++);
    gNextFrameMs += kFramePeriodMs;
  }
#if VOXONE_BENCH_PROVISIONING
  for (int n = 0; n < kConsoleBytesPerLoop && Serial.available() > 0; ++n) {
    gConsole.feed(static_cast<uint8_t>(Serial.read()));
  }
#endif
  if (!gHttpUp && voxone::net::wifiState() == voxone::net::WifiState::Connected) {
    voxone::net::startHttp(*gApi);
    gHttpUp = true;
    Serial.printf("NET http=listening ip=%s port=80\n", voxone::net::wifiIp().c_str());
  }
  if (gHttpUp) voxone::net::pollHttp();
  if (static_cast<int32_t>(now - gNextStatusMs) >= 0) {
    voxone::reportStatus(gFrame);
    gNextStatusMs += kStatusPeriodMs;
  }
  delay(5);
}

#endif  // PIO_UNIT_TESTING
