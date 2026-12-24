// VoxOne GEN2 boot image (M2b): platform facts, board check, data partition, hardware config and
// capability catalog, ST7796S orientation test pattern, read-only HTTP API v2 + "Sprzęt" page.
// M3a: AudioService (ESP32-audioI2S 4.0.1+P0-P10, PCM5102A) plays one HTTP stream on request;
// no input, menu or write path over the network. Wi-Fi only on voxone-bench, from credentials
// given on the USB console into RAM for one boot (net/bench_provisioning.h); bench audio
// control on the same console (audio/bench_audio_commands.h).
//
// PIO_UNIT_TESTING: on-target test images (test/device/*) provide their own setup()/loop().
#ifndef PIO_UNIT_TESTING

#include <Arduino.h>
#include <esp_heap_caps.h>
#include <LittleFS.h>
#include <esp_psram.h>

#include <cstdio>
#include <cstring>
#include <functional>
#include <string>

#include "api/api_v2.h"
#include "api/web_assets.h"
#include "app/mechanisms.h"
#include "audio/audio_service.h"
#include "audio/bench_audio_commands.h"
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

#if VOXONE_BENCH_AUDIO_CONTROL && !VOXONE_BENCH_PROVISIONING
#error "VOXONE_BENCH_AUDIO_CONTROL needs the bench console (VOXONE_BENCH_PROVISIONING)"
#endif

namespace {

constexpr uint32_t kConsoleWaitMs = 3000;  // give the USB host time to open the CDC port
constexpr uint32_t kFramePeriodMs = 100;
constexpr uint32_t kStatusPeriodMs = 10000;
constexpr const char* kConfigDir = "/voxone";
constexpr const char* kPanelId = "st7796s_480x320";
constexpr const char* kAudioOutId = "pcm5102a";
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

bool networkUp() { return voxone::net::wifiState() == voxone::net::WifiState::Connected; }

// One write per line, so lines from the audio control task and loop() do not interleave mid-line.
void printLine(const char* line) {
  char buf[256];
  int n = std::snprintf(buf, sizeof(buf), "%s\r\n", line);
  if (n <= 0) return;
  if (n >= static_cast<int>(sizeof(buf))) {  // truncated: keep the line ending
    n = sizeof(buf) - 1;
    buf[n - 2] = '\r';
    buf[n - 1] = '\n';
  }
  Serial.write(reinterpret_cast<const uint8_t*>(buf), static_cast<size_t>(n));
}

#if VOXONE_BENCH_AUDIO_CONTROL
// Lab-only audio control (VXAUDIO1 ...). Replies never contain the URL, only its origin.
bool benchAudioCommand(const char* line, size_t len) {
  namespace ab = voxone::audio::bench;
  namespace au = voxone::audio;
  ab::Command cmd;
  const ab::ParseError pe = ab::parseAudioLine(line, len, cmd);
  if (pe == ab::ParseError::NotAudio) return false;
  if (pe != ab::ParseError::None) {
    Serial.printf("AUDIO result=error code=%s\n", ab::parseErrorId(pe));
    return true;
  }
  au::Error e = au::Error::None;
  char origin[au::kUrlMax + 1] = {};
  switch (cmd.kind) {
    case ab::Kind::Play:
      au::urlOrigin(cmd.url, origin, sizeof(origin));
      e = au::requestPlay(cmd.url);
      std::memset(cmd.url, 0, sizeof(cmd.url));
      break;
    case ab::Kind::Stop:
      e = au::requestStop();
      break;
    case ab::Kind::Volume:
      e = au::requestVolume(cmd.volume);
      break;
    case ab::Kind::Status: {
      char status[448];
      ab::formatStatus(au::snapshot(), status, sizeof(status));
      Serial.println(status);
      return true;
    }
    case ab::Kind::None:
      break;
  }
  if (!au::started()) e = au::Error::Busy;
  if (e != au::Error::None) {
    Serial.printf("AUDIO result=error code=%s\n", au::errorId(e));
  } else if (cmd.kind == ab::Kind::Play) {
    Serial.printf("AUDIO result=ok cmd=play source=%s\n", origin);
  } else {
    Serial.printf("AUDIO result=ok cmd=%s\n", cmd.kind == ab::Kind::Stop ? "stop" : "volume");
  }
  return true;
}
#endif

#if VOXONE_BENCH_PROVISIONING
// Lab-only Wi-Fi fault injection (VXNET1 drop <ms>).
bool benchNetCommand(const char* line, size_t len) {
  namespace nb = voxone::net::bench;
  uint32_t ms = 0;
  const nb::NetParse p = nb::parseNetLine(line, len, ms);
  if (p == nb::NetParse::NotNet) return false;
  if (p != nb::NetParse::Ok) {
    Serial.printf("NET result=error code=%s\n", nb::netParseId(p));
  } else if (!voxone::net::dropWifi(ms)) {
    Serial.println("NET result=error code=not_connected");
  } else {
    Serial.printf("NET result=ok cmd=drop ms=%lu\n", static_cast<unsigned long>(ms));
  }
  return true;
}

bool benchOtherCommand(const char* line, size_t len) {
#if VOXONE_BENCH_AUDIO_CONTROL
  if (benchAudioCommand(line, len)) return true;
#endif
  return benchNetCommand(line, len);
}

// Lab-only: credentials go from the console line straight into the Wi-Fi driver (RAM only).
voxone::net::bench::Console gConsole(
    [](const voxone::net::bench::Credentials& c) {
      return voxone::net::startWifi(c.ssid, c.ssidLen, c.password, c.passwordLen);
    },
    [](const char* reply) { Serial.println(reply); }, benchOtherCommand);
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

  // Audio: the service runs only if the validated config selects PCM5102A (catalog ->
  // mechanism svc.audio_i2s); audio_none = no service. It plays only on request.
  bool audioUp = false;
  const std::string& audioOut = settings.effective().slot(voxone::config::Slot::AudioOut);
  if (check.error == voxone::BoardError::None && audioOut == kAudioOutId) {
    voxone::audio::ServiceConfig acfg;
    audioUp = voxone::audio::begin(gBoard.audioOut, acfg, networkUp, printLine);
    Serial.printf("AUDIO service=%s lib=ESP32-audioI2S-4.0.1+P0-P10 i2s=bclk%d,lrck%d,dout%d audio_task_core=%u "
                  "audio_task_stack=%d ctl_core=%u volume=%u\n",
                  audioUp ? "ready" : "failed", gBoard.audioOut.bclk, gBoard.audioOut.lrck, gBoard.audioOut.dout,
                  static_cast<unsigned>(acfg.audioTaskCore), AUDIO_TASK_STACK_SIZE,
                  static_cast<unsigned>(acfg.controlTaskCore), static_cast<unsigned>(acfg.initialVolume));
  } else {
    Serial.printf("AUDIO service=off audio_out=%s\n", audioOut.empty() ? "-" : audioOut.c_str());
  }
  gServices[static_cast<size_t>(voxone::config::Slot::AudioOut)] = audioUp ? "ready" : "absent";
  static voxone::api::Sources api{gCtx, settings, gBoard.name, gServices, systemInfo, voxone::api::findWebAsset,
                                  audioUp ? std::function<voxone::audio::Snapshot()>(voxone::audio::snapshot)
                                          : std::function<voxone::audio::Snapshot()>()};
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
  static voxone::net::WifiState lastWifi = voxone::net::WifiState::Off;
  const voxone::net::WifiState wifi = voxone::net::wifiState();
  if (wifi != lastWifi) {  // transitions with a time stamp (reconnect timing in HIL logs)
    Serial.printf("NET wifi=%s uptime_ms=%lu\n", voxone::net::wifiStateId(wifi), static_cast<unsigned long>(now));
    lastWifi = wifi;
  }
  if (!gHttpUp && wifi == voxone::net::WifiState::Connected) {
    voxone::net::startHttp(*gApi);
    gHttpUp = true;
    Serial.printf("NET http=listening ip=%s port=80\n", voxone::net::wifiIp().c_str());
  }
  if (gHttpUp) voxone::net::pollHttp();
  if (static_cast<int32_t>(now - gNextStatusMs) >= 0) {
    voxone::reportStatus(gFrame);
    if (voxone::audio::started()) {
      const voxone::audio::Snapshot a = voxone::audio::snapshot();
      Serial.printf("AUDIOSTAT state=%s error=%s cause=%s class=%s retries=%u/%u session=%lu attempts=%lu "
                    "recoveries=%lu codec=%s bitrate=%lu vu=%u,%u frames=%lu audio_task_stack_free=%lu "
                    "ctl_stack_free=%lu\n",
                    voxone::audio::stateId(a.state), voxone::audio::errorId(a.error), voxone::audio::errorId(a.cause),
                    voxone::audio::errorClassId(a.errorClass), static_cast<unsigned>(a.retries),
                    static_cast<unsigned>(a.maxRetries), static_cast<unsigned long>(a.session),
                    static_cast<unsigned long>(a.attempts), static_cast<unsigned long>(a.recoveries),
                    a.media.codec[0] ? a.media.codec : "-", static_cast<unsigned long>(a.media.bitrate),
                    static_cast<unsigned>(a.media.vuLeft), static_cast<unsigned>(a.media.vuRight),
                    static_cast<unsigned long>(a.media.pcmFrames),
                    static_cast<unsigned long>(voxone::audio::audioTaskStackFree()),
                    static_cast<unsigned long>(voxone::audio::controlTaskStackFree()));
    }
    gNextStatusMs += kStatusPeriodMs;
  }
  delay(5);
}

#endif  // PIO_UNIT_TESTING
