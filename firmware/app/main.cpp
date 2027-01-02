// VoxOne GEN2 boot image (M2b): platform facts, board check, data partition, hardware config and
// capability catalog, ST7796S orientation test pattern, read-only HTTP API v2 + "Sprzęt" page.
// M3a: AudioService (ESP32-audioI2S 4.0.1+P0-P14, PCM5102A) plays one HTTP stream on request;
// no input, menu or write path over the network. Wi-Fi only on voxone-bench, from credentials
// given on the USB console into RAM for one boot (net/bench_provisioning.h); bench audio
// control on the same console (audio/bench_audio_commands.h).
// M2c: local administrator (auth/): one-time setup code on the TFT and the USB console, sessions
// in RAM, PUT /api/v2/config/hardware (audio_out). HTTP runs in its own task (net/http_server) so
// the KDF never blocks loop() or audio; one mutex serialises request handling with the physical
// factory reset ("VXRESET1 factory" on the native USB console, every build).
//
// M4a (VOX-GEN2-13): user settings (/voxone/user.cfg) and level_control (limit, MUTE, LINE,
// startup volume) on the audio service; the station selection (next/previous move a highlight,
// only confirm plays) with the "Czas powrotu" timeout ticked from loop().
//
// M4b (VOX-GEN2-14): read-only WebSocket state channel GET /api/v2/ws on the HTTP port, in the
// http task (net/ws_server + api/ws_feed); own table of kWsMaxClients, never an HTTP slot.
//
// M4d (VOX-GEN2-16): station search over CA-verified HTTPS to the Radio Browser mirrors in a
// worker task created on demand (search/search_esp), SNTP for the certificate dates (started when
// the network is up), playing a result as a temporary station (radio/radio_player).
//
// M4e (VOX-GEN2-24): production Wi-Fi in every build (net/wifi_manager + net/wifi_esp): the saved
// network from /voxone/wifi.cfg, the configuration AP with a random WPA2 password (shown on the
// TFT NET_SETUP screen and the native USB console only), the portal (api/network_api) and the
// panel's network change with rollback. The driver never uses NVS (RAM storage).
//
// PIO_UNIT_TESTING: on-target test images (test/device/*) provide their own setup()/loop().
#ifndef PIO_UNIT_TESTING

#include <Arduino.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <freertos/task.h>
#include <esp_heap_caps.h>
#include <LittleFS.h>
#include <esp_psram.h>

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <functional>
#include <atomic>
#include <string>
#include <vector>

#include "api/api_v2.h"
#include "api/network_api.h"
#include "api/ws_feed.h"
#include "api/web_assets.h"
#include "app/mechanisms.h"
#include "audio/audio_service.h"
#include "audio/bench_audio_commands.h"
#include "audio/level_control.h"
#include "auth/auth_service.h"
#include "auth/crypto_esp.h"
#include "audio/audio_tls_esp.h"
#include "audio/bt_rx_esp.h"
#include "app/version.h"
#include "board/board.h"
#include "board/board_check.h"
#include "bt/bt_link_esp.h"
#include "bt/volume_sync.h"
#include "config/settings_store.h"
#include "config/user_settings.h"
#include "core/power_state.h"
#include "core/selection_session.h"
#include "core/source_manager.h"
#include "drivers/st7796s.h"
#include "ha/ha_source.h"
#include "input/input_esp.h"
#include "net/bench_provisioning.h"
#include "net/http_server.h"
#include "net/ws_server.h"
#include "net/wifi_config.h"
#include "net/wifi_esp.h"
#include "net/wifi_manager.h"
#include "platform/system_report.h"
#include "radio/radio_player.h"
#include "radio/station_store.h"
#include "net/net_diag.h"
#include "net/net_trace.h"
#include "net/tw_guard.h"
#include "search/search_esp.h"
#include "search/search_service.h"
#include "storage/data_partition.h"
#include "storage/littlefs_file_system.h"
#include "ui/canvas.h"
#include "ui/renderers.h"
#include "ui/ui_core.h"
#include "ui/ui_services.h"

#if VOXONE_BENCH_AUDIO_CONTROL && !VOXONE_BENCH_PROVISIONING
#error "VOXONE_BENCH_AUDIO_CONTROL needs the bench console (VOXONE_BENCH_PROVISIONING)"
#endif

// GEN2-26: the loopTask runs the UI, the console, HTTP/WS and the API handlers; the Arduino
// default of 8 KiB left 1364 B at the worst measured point (M4f). 12 KiB keeps a real margin; the
// per-pass helpers below are noinline so their frames do not add up inside loop().
SET_LOOP_TASK_STACK_SIZE(12 * 1024);

namespace {

constexpr uint32_t kConsoleWaitMs = 3000;  // give the USB host time to open the CDC port
constexpr uint32_t kFramePeriodMs = 33;  // UI frame (~30 FPS); a frame without changes sends nothing
constexpr uint32_t kStatusPeriodMs = 10000;
constexpr const char* kConfigDir = "/voxone";
constexpr const char* kPanelId = "st7796s_480x320";
constexpr const char* kAudioOutId = "pcm5102a";
constexpr int kConsoleBytesPerLoop = 256;
// PBKDF2-HMAC-SHA256 iterations for new credentials. Measured on L0 (00f0021): mbedTLS with the
// S3 SHA peripheral needs ~59 us per iteration (1000 = 59.4 ms), so 8000 gives ~0.48 s per
// verification: "a few hundred ms" without stalling the HTTP task for seconds. Stored per
// credential; see the AUTH kdf boot line (probe_1000_us, est_verify_ms).
constexpr uint32_t kAuthIterations = 8000;
// http task stack. 8 KiB left 3284 B free at worst (M3b-3, login/KDF + JSON on L0), below the
// 4 KiB / 25 % margin; 12 KiB per that measurement (G2-HTTP, VOX-GEN2-12).
constexpr uint32_t kHttpStack = 12288;
constexpr uint32_t kNoticeCheckMs = 1000;
constexpr const char* kResetCommand = "VXRESET1 factory";
constexpr uint32_t kHousekeepingMs = 100;  // level (last-volume debounce) and selection timeout
// WebSocket streams (M4b). lwIP budget (CONFIG_LWIP_MAX_SOCKETS 16, fixed by the precompiled
// Arduino-ESP32 libs): listener 1 + HTTP at most 8 (4 served, 2 waiting, 2 closing) + WebSocket 4
// (closing ones included) + audio stream 1-2 + DNS 1 = 16 in the worst case. More streams need a
// bigger lwIP socket pool first.
constexpr size_t kWsMaxClients = 4;

const voxone::BoardDescriptor& gBoard = voxone::board();
const voxone::config::BuildContext gCtx{voxone::config::catalog(), voxone::builtMechanisms(),
                                        {gBoard.fitted, gBoard.fittedCount}};
voxone::St7796s gPanel(gBoard.displayBus, gBoard.panel);
voxone::storage::LittleFsFileSystem gFs;
voxone::storage::MountResult gMount{};
voxone::config::SettingsStore* gSettings = nullptr;
voxone::radio::StationStore* gStations = nullptr;
voxone::config::UserSettingsStore* gUserSettings = nullptr;
voxone::audio::LevelControl* gLevels = nullptr;
voxone::radio::RadioPlayer* gPlayer = nullptr;
voxone::search::SearchService* gSearch = nullptr;
bool gClockReported = false;
bool gSntpReported = false;
uint32_t gNextHousekeepingMs = 0;
voxone::api::ServiceStates gServices{"absent", "absent", "absent", "absent"};
voxone::api::Sources* gApi = nullptr;
// M4f: the one source mechanism (device, WWW, API) and the VoxOneBT link (nullptr = not wired).
voxone::core::SourceManager* gSourceMgr = nullptr;
voxone::ha::HaSource* gHa = nullptr;  // GEN2-26: Home Assistant source (with the audio service)
voxone::bt::Control* gBt = nullptr;
voxone::bt::VolumeSync gVolumeSync;
voxone::auth::AuthService* gAuth = nullptr;
SemaphoreHandle_t gApiMutex = nullptr;  // request handling vs. factory reset and the UI frame
TaskHandle_t gHttpTask = nullptr;
voxone::net::HttpServer* gHttp = nullptr;
voxone::net::WsServer* gWs = nullptr;           // owned by the http task (stats read from loop())
voxone::api::StateFeed* gFeed = nullptr;
bool gPanelUp = false;
bool gHttpUp = false;
// M4e: Wi-Fi (the manager and the store are used under gApiMutex only).
voxone::net::WifiConfigStore* gWifiStore = nullptr;
voxone::net::WifiManager* gWifi = nullptr;
voxone::api::NetworkApi* gNetApi = nullptr;
constexpr const char* kPortalUrl = "http://192.168.4.1";
constexpr uint32_t kApReprintMs = 60000;  // NETSETUP on the console while the AP is up
uint32_t gFrame = 0;
uint32_t gNextFrameMs = 0;
uint32_t gNextStatusMs = 0;

// Lock-free (audio and search tasks): the station has an IPv4 address.
bool networkUp() { return voxone::net::esp::linkUp(); }

// Radio player -> AudioService (thread-safe facade; the stream is owned by audioCtl).
class ServicePort final : public voxone::radio::AudioPort {
 public:
  voxone::audio::Error play(const char* url, uint32_t tag, uint32_t* ticket) override {
    return voxone::audio::requestPlay(url, tag, ticket);
  }
  voxone::audio::Error stop(uint32_t* ticket) override { return voxone::audio::requestStop(ticket); }
  voxone::audio::Snapshot snapshot() override { return voxone::audio::snapshot(); }
  voxone::audio::Error playMedia(const char* url, uint32_t tag, uint32_t* ticket) override {
    return voxone::audio::requestPlay(url, tag, ticket, voxone::audio::PlayKind::Media);
  }
};

// level_control -> AudioService level register.
class ServiceLevelPort final : public voxone::audio::LevelPort {
 public:
  voxone::audio::Error level(int percent, bool transition, uint32_t* ticket) override {
    return voxone::audio::requestLevel(percent, transition, ticket);
  }
};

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

// Holds gApiMutex for one scope. loop() uses tryLock so a running KDF (~hundreds of ms in the
// HTTP task) never stalls the frame, console or watchdog.
class ApiLock {
 public:
  explicit ApiLock(TickType_t wait = portMAX_DELAY) : held_(xSemaphoreTake(gApiMutex, wait) == pdTRUE) {}
  ~ApiLock() {
    if (held_) xSemaphoreGive(gApiMutex);
  }
  bool held() const { return held_; }

 private:
  bool held_;
};

class LockedRouter final : public voxone::net::HttpHandler {
 public:
  explicit LockedRouter(const voxone::api::Sources& src) : router_(src) {}
  bool accept(const voxone::net::HttpRequest& head, voxone::api::Response& err, size_t& maxBody) override {
    ApiLock lock;
    return router_.accept(head, err, maxBody);
  }
  voxone::api::Response handle(voxone::net::HttpRequest& request) override {
    ApiLock lock;
    return router_.handle(request);
  }
  voxone::api::Response error(int status) override { return router_.error(status); }

 private:
  voxone::api::Router router_;
};

// The state feed reads the sources under the same mutex as the request handler; it is never held
// while the WebSocket table calls back (no nested lock).
class FeedApiLock final : public voxone::api::FeedLock {
 public:
  void lock() override { xSemaphoreTake(gApiMutex, portMAX_DELAY); }
  void unlock() override { xSemaphoreGive(gApiMutex); }
};

voxone::net::WsLimits wsLimits() {
  voxone::net::WsLimits l;
  l.maxClients = kWsMaxClients;
  return l;  // message 512 B, backlog 16 KiB (send below 2 KiB), ping 20 s, idle 60 s, stall 10 s
}

void httpTask(void*) {
  static LockedRouter handler(*gApi);
  // G2-HTTP: 4 served + 2 waiting (+2 closing) sockets, +1 for an immediate 503, of
  // CONFIG_LWIP_MAX_SOCKETS (16) shared with the listener, 4 WebSockets, the audio stream and the
  // search. VOX-GEN2-17 (L0): 8 HTTP + 4 WS + listener + 2 outgoing = 15 of 16, and the next
  // accept() failed with ENFILE (the client got a reset). So nothing is accepted while 3 or fewer
  // sockets are free (audio reconnect, search, one spare); see http_server.h for the timeouts.
  voxone::net::ServerLimits limits;
  limits.maxConnections = 4;
  limits.maxQueued = 2;
  limits.maxSockets = 8;
  limits.rejectSockets = 1;
  limits.socketReserve = 3;
  static voxone::net::HttpServer server(handler, [] { return static_cast<uint32_t>(millis()); }, limits);
  server.setSocketBudget(voxone::net::freeSockets);
  if (!server.begin(80, false)) {
    printLine("NET http=failed reason=listen");
    vTaskDelete(nullptr);
    return;
  }
  static FeedApiLock feedLock;
  static voxone::api::StateFeed feed(*gApi, *gWs, voxone::api::FeedConfig{}, &feedLock,
                                     [] { return static_cast<uint32_t>(micros()); });
  gWs->attach(&feed);
  server.attachWebSocket(gWs);
  gFeed = &feed;
  gHttp = &server;
  for (;;) server.poll(50);
}

// HTTPSTAT: server counters (read from loop(); the http task writes them, 32-bit values) and
// lwIP sockets/PCBs. Every 10 s with STATUS; in the bench image also on VXNET1 httpstat.
void printHttpStat() {
  if (gHttp == nullptr) return;
  const voxone::net::ServerStats& st = gHttp->stats();
  const voxone::net::LwipCounts lw = voxone::net::lwipCounts();
  const voxone::net::WindowStats win = gHttp->takeWindow();
  const voxone::net::twguard::Stats tg = voxone::net::twguard::stats();
  Serial.printf("HTTPSTAT accepted=%lu served=%lu rejected=%lu timeouts=%lu malformed=%lu stack_free=%lu "
                "accept_err=%lu accept_errno=%d select_err=%lu reused=%lu queued=%lu busy=%lu evicted=%lu "
                "idle_closed=%lu peer_closed=%lu conns=%lu serving=%lu waiting=%lu conns_max=%lu sockets=%u/%u tcp=%u est=%u fin=%u fin1=%u fin2=%u lastack=%u cw=%u syn=%u "
                "tw=%u pcb_max=%u synsent=%u bound=%u pcb_free=%u lpend=%u lbacklog=%u full_polls=%lu "
                "win_poll_ms=%lu win_handle_ms=%lu win_first_byte_ms=%lu win_first_done_ms=%lu win_queued_ms=%lu "
                "rejected_full=%lu budget_polls=%lu accept_nosock=%lu tw_reaped=%lu tw_attached=%lu twguard=%d\n",
                static_cast<unsigned long>(st.accepted), static_cast<unsigned long>(st.served),
                static_cast<unsigned long>(st.rejected), static_cast<unsigned long>(st.timeouts),
                static_cast<unsigned long>(st.malformed),
                static_cast<unsigned long>(uxTaskGetStackHighWaterMark(gHttpTask)),
                static_cast<unsigned long>(st.acceptErrors), st.lastAcceptErrno,
                static_cast<unsigned long>(st.selectErrors), static_cast<unsigned long>(st.reused),
                static_cast<unsigned long>(st.queued), static_cast<unsigned long>(st.busy),
                static_cast<unsigned long>(st.evicted), static_cast<unsigned long>(st.idleClosed),
                static_cast<unsigned long>(st.peerClosed), static_cast<unsigned long>(st.openNow),
                static_cast<unsigned long>(st.servingNow), static_cast<unsigned long>(st.queuedNow),
                static_cast<unsigned long>(st.openMax), lw.sockets, lw.maxSockets, lw.active, lw.established,
                lw.finWait, lw.finWait1, lw.finWait2, lw.lastAck, lw.closeWait, lw.synRcvd, lw.timeWait,
                lw.maxPcbs, lw.synSent, lw.bound, lw.pcbFree, lw.listenPending, lw.listenBacklog,
                static_cast<unsigned long>(st.fullPolls), static_cast<unsigned long>(win.pollMaxMs),
                static_cast<unsigned long>(win.handleMaxMs), static_cast<unsigned long>(win.firstByteMaxMs),
                static_cast<unsigned long>(win.firstDoneMaxMs), static_cast<unsigned long>(win.queuedMaxMs),
                static_cast<unsigned long>(st.rejectedFull), static_cast<unsigned long>(st.budgetPolls),
                static_cast<unsigned long>(st.acceptNoSocket), static_cast<unsigned long>(tg.reaped),
                static_cast<unsigned long>(tg.attached), tg.installed ? 1 : 0);
  if (gWs != nullptr && gFeed != nullptr) {
    const voxone::net::WsStats& w = gWs->stats();
    const voxone::api::FeedStats& f = gFeed->stats();
    // WSSTAT (M4b): WebSocket table + state feed. cpu_us/window_ms: time in the feed during the
    // last full window (one CPU core), out_bytes: frames queued since boot.
    Serial.printf("WSSTAT open=%lu open_max=%lu max=%u upgrades=%lu opened=%lu closed=%lu refused_full=%lu in=%lu "
                  "out=%lu out_bytes=%lu pings=%lu proto_err=%lu slow=%lu idle=%lu backlog_max=%lu snapshots=%lu "
                  "updates=%lu pongs=%lu keepalives=%lu session_closed=%lu policy_closed=%lu snapshot_bytes_max=%lu "
                  "refresh_us_max=%lu tick_us_max=%lu cpu_us=%lu ticks=%lu window_ms=%lu\n",
                  static_cast<unsigned long>(w.openNow), static_cast<unsigned long>(w.openMax),
                  static_cast<unsigned>(kWsMaxClients), static_cast<unsigned long>(st.upgrades),
                  static_cast<unsigned long>(w.opened), static_cast<unsigned long>(w.closed),
                  static_cast<unsigned long>(w.refusedFull), static_cast<unsigned long>(w.messagesIn),
                  static_cast<unsigned long>(w.messagesOut), static_cast<unsigned long>(w.bytesOut),
                  static_cast<unsigned long>(w.pings), static_cast<unsigned long>(w.protocolErrors),
                  static_cast<unsigned long>(w.slowClosed), static_cast<unsigned long>(w.idleClosed),
                  static_cast<unsigned long>(w.backlogMax), static_cast<unsigned long>(f.snapshots),
                  static_cast<unsigned long>(f.updates), static_cast<unsigned long>(f.pongs),
                  static_cast<unsigned long>(f.keepAlives),
                  static_cast<unsigned long>(f.sessionClosed), static_cast<unsigned long>(f.policyClosed),
                  static_cast<unsigned long>(f.snapshotBytesMax), static_cast<unsigned long>(f.refreshUsMax),
                  static_cast<unsigned long>(f.tickUsMax), static_cast<unsigned long>(f.windowUs),
                  static_cast<unsigned long>(f.windowTicks), static_cast<unsigned long>(f.windowMs));
  }
}

void authEvent(const char* event, const std::string& detail) {
  char line[160];
  std::snprintf(line, sizeof(line), "AUTH event=%s%s%s", event, detail.empty() ? "" : " ", detail.c_str());
  printLine(line);
}

bool timedKdf(const uint8_t* pw, size_t pwLen, const uint8_t* salt, size_t saltLen, uint32_t iterations, uint8_t* out,
              size_t outLen) {
  const uint32_t t0 = millis();
  const bool ok = voxone::auth::esp::pbkdf2Sha256(pw, pwLen, salt, saltLen, iterations, out, outLen);
  char line[96];
  std::snprintf(line, sizeof(line), "AUTH kdf iterations=%lu ms=%lu ok=%d", static_cast<unsigned long>(iterations),
                static_cast<unsigned long>(millis() - t0), ok ? 1 : 0);
  printLine(line);
  return ok;
}

// The one-time setup code: issued once the RF subsystem feeds the RNG (first Wi-Fi connect),
// shown on the display (UI frame, PLAYER) while valid and announced once on the USB console.
// Never in HTTP or logs.
void issueSetupCode(uint32_t now) {
  if (gAuth == nullptr) return;
  std::string code;
  uint32_t validS = 0;
  {
    ApiLock lock;
    if (!gAuth->issueSetupCode(now)) return;
    code = gAuth->setupCodeDisplay(now);
    validS = gAuth->setupCodeValidLeftMs(now) / 1000;
  }
  char line[64];
  std::snprintf(line, sizeof(line), "AUTH setup_code=%s valid_s=%lu", code.c_str(), static_cast<unsigned long>(validS));
  printLine(line);
  voxone::auth::secureWipe(line, sizeof(line));
  voxone::auth::secureWipe(code);
}

// ---- UI (VOX-GEN2-20, M5a): UI Core + COLOR480x320 presentation on the ST7796S ----
// The frame lives in PSRAM (300 KiB); a frame redraws only the regions whose content changed and
// sends only those rectangles. Runs in loopTask (core 1, the audio task has its own core), reads
// the services under the API lock with a short wait: while a request holds it (KDF), the frame is
// skipped, never the console or the watchdog. The renderer never calls a service.
struct UiStats {
  uint32_t frames = 0;        // frames with a render pass
  uint32_t lockSkips = 0;     // frames skipped because a request held the API lock
  uint32_t sent = 0;          // frames that sent at least one rectangle
  uint32_t rects = 0;         // rectangles sent
  uint64_t pixels = 0;        // pixels sent
  uint32_t renderUsMax = 0;   // input + UI Core + presentation, per frame (window)
  uint32_t flushUsMax = 0;    // SPI transfer of the dirty rectangles, per frame (window)
  voxone::ui::Screen renderMaxScreen = voxone::ui::Screen::Player;  // screen of the longest frame
  uint64_t busyUs = 0;        // render + flush time in the window
  uint64_t coreUs = 0;        // window: API lock wait + service copy + UI Core tick/view
  uint64_t drawUs = 0;        // window: presentation (canvas drawing)
  uint64_t flushUs = 0;       // window: SPI transfer
  uint64_t flushBytes = 0;    // window: bytes sent to the panel
  uint64_t waitStartUs = 0;   // panel driver wait counter at the window start (wait_pm: blocked
                              // on the wire, included in flush_pm, the CPU is free meanwhile)
  uint32_t windowFrames = 0;
  uint32_t windowStartMs = 0;
};

uint16_t* gFrameBuf = nullptr;
voxone::ui::Rgb565Canvas* gCanvas = nullptr;
voxone::ui::ColorRenderer* gRenderer = nullptr;
voxone::ui::Services gUiServices;
voxone::ui::ServicePort* gUiPort = nullptr;
voxone::ui::UiCore* gUi = nullptr;
bool gUiBooted = false;
bool gSetupVisible = false;  // a setup code is on the panel now (VXUI1 snap refused)
bool gApSecretVisible = false;  // M4e: the AP password is on the panel (NET_SETUP; snap refused)
UiStats gUiStats;

// SOFT_STANDBY (M5b): one power state for the local POWER, the UI and the API. Entering ramps
// the output to 0 and stops the audio kStandbyStopDelayMs later (the level change ramps in the
// library: no click from a cut mid-signal); waking applies the level rule, nothing plays.
constexpr uint32_t kStandbyStopDelayMs = 350;  // > Controller::kLevelTransitionMs
voxone::core::PowerState gPower;
uint32_t gStandbyStopAtMs = 0;   // 0 = no deferred stop
// Panel power follows the view model: the black STANDBY frame is flushed, then the backlight
// goes off and the controller sleeps; on wake the controller wakes, the new frame is flushed
// and only then the backlight comes back (no stale image, no half-drawn frame).
bool gWantPanelOff = false;
uint8_t gWantBacklight = 100;
int gBacklightApplied = -1;

voxone::audio::Snapshot uiSnapshot() {
  return voxone::audio::started() ? voxone::audio::snapshot() : voxone::audio::Snapshot{};
}

// Copy of the services' state; the caller holds the API lock.
voxone::ui::UiInput uiInputLocked(uint32_t now) {
  const bool up = gWifi != nullptr && gWifi->online();
  voxone::ui::UiInput in = voxone::ui::buildInput(
      gUiServices, uiSnapshot(), voxone::ui::NetInfo{up, up ? voxone::net::esp::ipText(gWifi->ip()) : ""});
  if (gAuth != nullptr) in.setupCode = gAuth->setupCodeDisplay(now);
  in.firmware = std::string(voxone::kFirmwareVersion) + " (" + voxone::kBuildId + ")";
  if (up) {
    in.ssid = gWifi->activeSsid();  // local screen only (toText redacts it)
    in.rssi = voxone::net::esp::rssi();
  }
  if (gWifi != nullptr) voxone::ui::fillNetSetup(in, gWifi->status(), gWifi->apCredentials(), kPortalUrl);
  in.heapFree = heap_caps_get_free_size(MALLOC_CAP_INTERNAL);
  in.psramFree = heap_caps_get_free_size(MALLOC_CAP_SPIRAM);
  in.uptimeS = now / 1000;
  return in;
}

// The dirty rectangles of the last frame, widened to an even x and width (32-bit copies into the
// driver's DMA buffers), are handed to the panel in slices of at most kFlushBudgetPx pixels per
// loop pass. M5c: a slice is the driver's two DMA bounce buffers, so a pass only copies and
// queues; the wire time (~1.6 ms per buffer at 40 MHz) runs during the loop's 5 ms pause. The
// console, housekeeping and the watchdog run between the slices. No new frame is drawn while a
// flush is pending, so the panel always gets one consistent frame.
constexpr uint32_t kFlushBudgetPx = 2 * voxone::St7796s::kBouncePixels;
std::vector<voxone::ui::Rect> gFlushQueue;
size_t gFlushRect = 0;  // next rectangle in gFlushQueue
int gFlushRow = 0;      // next row of that rectangle

bool uiFlushPending() { return gFlushRect < gFlushQueue.size(); }

void uiQueueFlush() {
  gFlushQueue.clear();
  gFlushRect = 0;
  gFlushRow = 0;
  const int width = gCanvas->width();
  for (const voxone::ui::Rect& r : gCanvas->dirty()) {
    if (r.w <= 0 || r.h <= 0) continue;
    const int x0 = r.x & ~1;
    const int x1 = std::min(width, (r.x + r.w + 1) & ~1);
    gFlushQueue.push_back(voxone::ui::Rect{x0, r.y, x1 - x0, r.h});
    ++gUiStats.rects;
    gUiStats.pixels += static_cast<uint64_t>(x1 - x0) * r.h;
    gUiStats.flushBytes += static_cast<uint64_t>(x1 - x0) * r.h * 2;
  }
  if (!gFlushQueue.empty()) ++gUiStats.sent;
  gCanvas->clearDirty();
}

// One slice; budgetPx == 0 sends everything that is pending (boot splash).
void uiFlushSlice(uint32_t budgetPx) {
  if (!uiFlushPending()) return;
  const uint32_t t0 = micros();
  const int width = gCanvas->width();
  uint32_t sent = 0;
  while (uiFlushPending() && (budgetPx == 0 || sent < budgetPx)) {
    const voxone::ui::Rect& r = gFlushQueue[gFlushRect];
    int rows = r.h - gFlushRow;
    if (budgetPx != 0) {
      // Whole rows that still fit; a row that does not fit waits for the next pass (another
      // blitStride now would wait for the DMA of this one - the 2.0.9 candidate did that).
      const int fit = static_cast<int>((budgetPx - sent) / static_cast<uint32_t>(r.w));
      if (fit == 0 && sent > 0) break;
      rows = std::min(rows, std::max(fit, 1));
    }
    const int y = r.y + gFlushRow;
    gPanel.blitStride(r.x, y, r.w, rows, gFrameBuf + static_cast<size_t>(y) * width + r.x, width);
    sent += static_cast<uint32_t>(r.w) * rows;
    gFlushRow += rows;
    if (gFlushRow >= r.h) {
      ++gFlushRect;
      gFlushRow = 0;
    }
  }
  const uint32_t us = micros() - t0;
  if (us > gUiStats.flushUsMax) gUiStats.flushUsMax = us;
  gUiStats.busyUs += us;
  gUiStats.flushUs += us;
}

void uiFlush() {
  uiQueueFlush();
  uiFlushSlice(0);
}

void uiRender(const voxone::ui::ViewModel& vm) {
  gRenderer->render(vm);
  // A secret on the panel (setup code, AP password): VXUI1 snap is refused.
  gSetupVisible = !vm.setupCode.empty();
  gApSecretVisible = !vm.apPassword.empty();
}

// Boot splash (UX-PWR-005): drawn as soon as the panel runs, stays while setup() continues
// (storage, audio, auth); loop() switches to PLAYER on its first frame - no artificial wait.
bool uiBegin() {
  gFrameBuf = static_cast<uint16_t*>(heap_caps_malloc(480 * 320 * sizeof(uint16_t), MALLOC_CAP_SPIRAM));
  if (gFrameBuf == nullptr) return false;
  static voxone::ui::Rgb565Canvas canvas(480, 320, gFrameBuf);
  static voxone::ui::ColorRenderer renderer(canvas);
  gCanvas = &canvas;
  gRenderer = &renderer;
  gUiServices.clock = [] { return static_cast<uint32_t>(millis()); };
  static voxone::ui::ServicePort port(gUiServices, uiSnapshot);
  static voxone::ui::UiCore core(port);
  gUiPort = &port;
  gUi = &core;
  const uint32_t now = millis();
  core.begin(now);
  voxone::ui::UiInput in;
  in.firmware = std::string(voxone::kFirmwareVersion) + " (" + voxone::kBuildId + ")";
  uiRender(core.view(in, now));
  uiFlush();
  return true;
}

__attribute__((noinline)) void uiFrame(uint32_t now) {
  if (gUi == nullptr) return;
  const uint32_t t0 = micros();
  voxone::ui::ViewModel vm;
  {
    ApiLock lock(pdMS_TO_TICKS(5));
    if (!lock.held()) {
      ++gUiStats.lockSkips;
      return;
    }
    voxone::ui::UiInput in = uiInputLocked(now);
    if (!gUiBooted) {
      gUi->bootDone(now);
      gUiBooted = true;
    }
    gUi->tick(in, now);
    vm = gUi->view(in, now);
    voxone::auth::secureWipe(in.setupCode);
    voxone::auth::secureWipe(in.apPassword);
  }
  const uint32_t t1 = micros();
  gUiStats.coreUs += t1 - t0;
  gWantPanelOff = vm.panelOff;
  gWantBacklight = vm.brightness;
  if (!vm.panelOff && gPanel.asleep()) {
    gPanel.sleep(false);  // GRAM kept black; the full PLAYER frame follows before the backlight
    printLine("PANEL power=on");
  }
  uiRender(vm);
  gUiStats.drawUs += micros() - t1;
  voxone::auth::secureWipe(vm.setupCode);
  voxone::auth::secureWipe(vm.apPassword);
  const uint32_t us = micros() - t0;
  if (us > gUiStats.renderUsMax) {
    gUiStats.renderUsMax = us;
    gUiStats.renderMaxScreen = vm.screen;
  }
  gUiStats.busyUs += us;
  ++gUiStats.frames;
  ++gUiStats.windowFrames;
  uiQueueFlush();
  uiFlushSlice(kFlushBudgetPx);
}

// ---- Local input (M5b) -> UI Core / headless POWER ----
voxone::ui::Action toAction(voxone::input::Event e) {
  using E = voxone::input::Event;
  using A = voxone::ui::Action;
  switch (e) {
    case E::Left: return A::RotateLeft;
    case E::Right: return A::RotateRight;
    case E::KeyClick: return A::Click;
    case E::KeyDouble: return A::DoubleClick;
    case E::KeyLong: return A::Long;
    case E::PowerClick: return A::PowerClick;
    case E::PowerDouble: return A::PowerDouble;
    case E::PowerLong: return A::PowerLong;
  }
  return A::Click;
}

// Each loop pass: the UI tells the input layer where a double acts and whether only POWER
// counts; queued events are handled under the API lock (the same path as VXUI1). While a request
// holds the lock (KDF), the events wait in the bounded queue.
__attribute__((noinline)) void inputPoll(uint32_t now) {
  voxone::input::InputEngine* eng = voxone::input::esp::engine();
  if (eng == nullptr) return;
  if (gUi != nullptr) {
    eng->setDoubleActions(gUi->keyDoubleHasAction(), gUi->powerDoubleHasAction());
    eng->setPowerOnly(gUi->powerOnly());
  } else {
    eng->setDoubleActions(false, false);  // display NONE: POWER alone, no window (UX-INP-007)
    eng->setPowerOnly(true);
  }
  ApiLock lock(pdMS_TO_TICKS(5));
  if (!lock.held()) return;
  voxone::input::TimedEvent ev;
  int handled = 0;
  while (handled < 8 && eng->queue().pop(ev)) {
    ++handled;
    const voxone::ui::Action a = toAction(ev.event);
    char out[160];
    if (gUi != nullptr) {
      voxone::ui::UiInput in = uiInputLocked(now);
      const voxone::ui::Screen before = gUi->screen();
      const uint32_t ignored = gUi->ignored();
      gUi->handle(a, in, now);
      voxone::auth::secureWipe(in.setupCode);
    voxone::auth::secureWipe(in.apPassword);
      if (gUi->screen() == voxone::ui::Screen::Goodbye && before != voxone::ui::Screen::Goodbye) {
        eng->armWakeGuard();  // the press that entered standby must not wake it (UX-PWR-003)
      }
      std::snprintf(out, sizeof(out), "INPUT event=%s age_ms=%lu screen=%s>%s handled=%d service=%s",
                    voxone::input::eventId(ev.event), static_cast<unsigned long>(now - ev.ms),
                    voxone::ui::screenId(before), voxone::ui::screenId(gUi->screen()),
                    gUi->ignored() == ignored ? 1 : 0,
                    gUi->ignored() == ignored && !gUiPort->last().empty() ? gUiPort->last().c_str() : "-");
      gNextFrameMs = now;  // the answer to a gesture is drawn in this pass
    } else {
      const bool line = gLevels != nullptr && !gLevels->view().muteAvailable;
      const voxone::ui::HeadlessPower h = voxone::ui::headlessPower(a, gPower.standby(), line);
      const char* what = "none";
      if (h == voxone::ui::HeadlessPower::ToggleMute && gLevels != nullptr) {
        what = voxone::audio::levelStatusId(gLevels->setMute(!gLevels->view().muted, now).status);
      } else if (h == voxone::ui::HeadlessPower::Standby) {
        gPower.enter(voxone::core::PowerCause::Button, now);
        eng->armWakeGuard();
        what = "standby";
      } else if (h == voxone::ui::HeadlessPower::Wake) {
        gPower.wake(voxone::core::PowerCause::Button, now);
        what = "wake";
      }
      std::snprintf(out, sizeof(out), "INPUT event=%s headless=%s", voxone::input::eventId(ev.event), what);
    }
    printLine(out);
  }
}

#if VOXONE_BENCH_PROVISIONING
// G2-INPUT-L0 bench watch result: summary line, then the recorded edges in lines of 16.
void printInputWatch() {
  static voxone::input::esp::Watch w;
  if (!voxone::input::esp::watchTakeResult(w)) return;
  Serial.printf("INPUT watch_done ms=%lu samples=%lu start=%u end=%u tr_a=%lu tr_b=%lu tr_key=%lu tr_power=%lu "
                "run_min_a=%lu run_min_b=%lu run_min_key=%lu run_min_power=%lu ab00=%lu ab01=%lu ab10=%lu ab11=%lu "
                "events=%lu invalid=%lu edges=%u\n",
                static_cast<unsigned long>(w.durationMs), static_cast<unsigned long>(w.samples), w.startLevels,
                w.endLevels, static_cast<unsigned long>(w.transitions[0]), static_cast<unsigned long>(w.transitions[1]),
                static_cast<unsigned long>(w.transitions[2]), static_cast<unsigned long>(w.transitions[3]),
                static_cast<unsigned long>(w.shortestRunMs[0]), static_cast<unsigned long>(w.shortestRunMs[1]),
                static_cast<unsigned long>(w.shortestRunMs[2]), static_cast<unsigned long>(w.shortestRunMs[3]),
                static_cast<unsigned long>(w.stateMs[0]), static_cast<unsigned long>(w.stateMs[1]),
                static_cast<unsigned long>(w.stateMs[2]), static_cast<unsigned long>(w.stateMs[3]),
                static_cast<unsigned long>(w.eventsAfter - w.eventsBefore),
                static_cast<unsigned long>(w.invalidAfter - w.invalidBefore), static_cast<unsigned>(w.edgeCount));
  static const char kLine[] = "ABKP";
  for (size_t i = 0; i < w.edgeCount; i += 16) {
    std::string out = "INPUT edges";
    char item[24];
    for (size_t j = i; j < w.edgeCount && j < i + 16; ++j) {
      std::snprintf(item, sizeof(item), " %lu:%c%u", static_cast<unsigned long>(w.edges[j].ms), kLine[w.edges[j].line],
                    static_cast<unsigned>(w.edges[j].level));
      out += item;
    }
    printLine(out.c_str());
  }
}
#endif

void printInputStat() {
  voxone::input::InputEngine* eng = voxone::input::esp::engine();
  if (eng == nullptr) {
    printLine("INPUTSTAT input=off");
    return;
  }
  const voxone::input::EngineStats st = eng->stats();
  Serial.printf("INPUTSTAT kind=%s active=%s events=%lu invalid=%lu masked=%lu dropped=%lu injected=%lu power=%s\n",
                voxone::input::kindId(voxone::input::esp::requestedKind()),
                voxone::input::kindId(voxone::input::esp::activeKind()), static_cast<unsigned long>(st.events),
                static_cast<unsigned long>(st.invalid), static_cast<unsigned long>(st.masked),
                static_cast<unsigned long>(eng->queue().dropped()),
                static_cast<unsigned long>(voxone::input::esp::injected()), voxone::core::powerModeId(gPower.mode()));
}

// Deferred audio stop of the standby entry (after the level ramp to 0), under the API lock.
void standbyHousekeeping(uint32_t now) {
  if (gStandbyStopAtMs == 0 || static_cast<int32_t>(now - gStandbyStopAtMs) < 0) return;
  ApiLock lock(pdMS_TO_TICKS(20));
  if (!lock.held()) return;
  gStandbyStopAtMs = 0;
  if (!gPower.standby() || gPlayer == nullptr) return;
  if (gHa != nullptr && gSourceMgr != nullptr && gSourceMgr->active() == voxone::core::Source::HomeAssistant) {
    const voxone::ha::Outcome h = gHa->stop();  // the HA media ends (HA sees idle), no resume later
    char out[96];
    std::snprintf(out, sizeof(out), "POWER audio=stop source=home_assistant result=%s", voxone::ha::statusId(h.status));
    printLine(out);
    return;
  }
  const voxone::radio::PlayOutcome r = gPlayer->stop();
  char out[96];
  std::snprintf(out, sizeof(out), "POWER audio=stop result=%s", voxone::radio::playStatusId(r.status));
  printLine(out);
}

// After a complete flush: the backlight and the controller sleep follow the last frame.
void uiPanelPower() {
  if (uiFlushPending()) return;
  if (gWantPanelOff) {
    if (!gPanel.asleep()) {
      gPanel.setBacklight(0);
      gBacklightApplied = 0;
      gPanel.sleep(true);
      printLine("PANEL power=off backlight=0");
    }
    return;
  }
  if (gBacklightApplied != gWantBacklight) {
    gPanel.setBacklight(gWantBacklight);
    gBacklightApplied = gWantBacklight;
    char out[40];
    std::snprintf(out, sizeof(out), "PANEL backlight=%u", static_cast<unsigned>(gWantBacklight));
    printLine(out);
  }
}

// UISTAT: frames, frame rate, cost (render/flush maxima, CPU share of one core), regions,
// heap and loopTask stack. Every 10 s with STATUS; in the bench image also on VXUI1 stats.
__attribute__((noinline)) void printUiStat(uint32_t now) {
  if (gUi == nullptr) {
    printLine("UISTAT ui=off");
    return;
  }
  const uint32_t win = now - gUiStats.windowStartMs;
  const voxone::ui::RenderStats& rs = gRenderer->stats();
  Serial.printf("UISTAT screen=%s frames=%lu fps_x10=%lu cpu_permille=%lu render_us_max=%lu flush_us_max=%lu "
                "sent=%lu rects=%lu pixels=%llu regions=%lu full=%lu lock_skips=%lu ignored=%lu fb=psram:%u "
                "loop_stack_free=%lu heap_free=%lu heap_min=%lu psram_free=%lu window_ms=%lu core_pm=%lu draw_pm=%lu "
                "flush_pm=%lu flush_kb=%lu wait_pm=%lu render_max_screen=%s\n",
                voxone::ui::screenId(gUi->screen()), static_cast<unsigned long>(gUiStats.frames),
                static_cast<unsigned long>(win ? gUiStats.windowFrames * 10000ull / win : 0),
                static_cast<unsigned long>(win ? gUiStats.busyUs / win : 0),
                static_cast<unsigned long>(gUiStats.renderUsMax), static_cast<unsigned long>(gUiStats.flushUsMax),
                static_cast<unsigned long>(gUiStats.sent), static_cast<unsigned long>(gUiStats.rects),
                static_cast<unsigned long long>(gUiStats.pixels), static_cast<unsigned long>(rs.regionsDrawn),
                static_cast<unsigned long>(rs.fullRedraws), static_cast<unsigned long>(gUiStats.lockSkips),
                static_cast<unsigned long>(gUi->ignored()), static_cast<unsigned>(480 * 320 * 2),
                static_cast<unsigned long>(uxTaskGetStackHighWaterMark(nullptr)),
                static_cast<unsigned long>(heap_caps_get_free_size(MALLOC_CAP_INTERNAL)),
                static_cast<unsigned long>(heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL)),
                static_cast<unsigned long>(heap_caps_get_free_size(MALLOC_CAP_SPIRAM)), static_cast<unsigned long>(win),
                static_cast<unsigned long>(win ? gUiStats.coreUs / win : 0),
                static_cast<unsigned long>(win ? gUiStats.drawUs / win : 0),
                static_cast<unsigned long>(win ? gUiStats.flushUs / win : 0),
                static_cast<unsigned long>(gUiStats.flushBytes / 1024),
                static_cast<unsigned long>(win ? (gPanel.waitUs() - gUiStats.waitStartUs) / win : 0),
                voxone::ui::screenId(gUiStats.renderMaxScreen));
  gUiStats.waitStartUs = gPanel.waitUs();
  gUiStats.coreUs = gUiStats.drawUs = gUiStats.flushUs = gUiStats.flushBytes = 0;
  gUiStats.renderUsMax = 0;
  gUiStats.flushUsMax = 0;
  gUiStats.busyUs = 0;
  gUiStats.windowFrames = 0;
  gUiStats.windowStartMs = now;
}

// Physical factory reset (native USB console): drops all sessions and the in-memory state of
// the account, hardware config, station list and saved Wi-Fi network, then erases the whole GEN2 LittleFS data
// partition (every sector, freed blocks included) and restarts; the boot creates a new LittleFS
// on the erased partition. Never NVS, otadata or the app slots. The API lock is held until the restart, so no request sees the half-reset state.
// Present in every build; there is no network path to it.
bool factoryResetCommand(const char* line, size_t len) {
  while (len > 0 && (line[len - 1] == '\r' || line[len - 1] == ' ')) --len;
  if (len != std::strlen(kResetCommand) || std::memcmp(line, kResetCommand, len) != 0) return false;
  ApiLock lock(pdMS_TO_TICKS(3000));
  if (!lock.held()) {
    printLine("RESET result=error code=busy");
    return true;
  }
  // Files first (also clears the stores' memory and every session), then the whole partition:
  // with an unmountable partition (mount_failed) the file steps fail but the wipe still runs.
  const bool config = gSettings != nullptr && gSettings->factoryReset();
  const bool stations = gStations != nullptr && gStations->factoryReset();
  const bool user = gUserSettings != nullptr && gUserSettings->factoryReset();
  const bool account = gAuth != nullptr && gAuth->factoryReset(millis(), false);
  const bool wifi = gWifiStore != nullptr && gWifiStore->factoryReset();
  if (gWifi != nullptr) gWifi->factoryReset();
  const voxone::storage::WipeResult w = voxone::storage::wipeDataPartition();
  const char* data = !w.found ? "no_partition" : !w.erased ? "erase_failed" : !w.blank ? "not_blank" : "erased";
  char out[200];
  std::snprintf(out, sizeof(out),
                "RESET result=%s account=%s config=%s stations=%s settings=%s wifi=%s data=%s erase_ms=%lu "
                "verify_ms=%lu restarting=1",
                w.ok() ? "ok" : "error", account ? "removed" : "failed", config ? "removed" : "failed",
                stations ? "removed" : "failed", user ? "removed" : "failed", wifi ? "removed" : "failed", data,
                static_cast<unsigned long>(w.eraseMs),
                static_cast<unsigned long>(w.verifyMs));
  printLine(out);
  Serial.flush();
  delay(200);
  ESP.restart();
  return true;
}

#if !VOXONE_BENCH_PROVISIONING
// Builds without the bench console still read the reset line (and nothing else) from USB.
char gResetLine[24];
size_t gResetLen = 0;
bool gResetOverflow = false;

void feedResetLine(uint8_t b) {
  if (b == '\n') {
    if (!gResetOverflow) factoryResetCommand(gResetLine, gResetLen);
    gResetLen = 0;
    gResetOverflow = false;
  } else if (gResetLen < sizeof(gResetLine)) {
    gResetLine[gResetLen++] = static_cast<char>(b);
  } else {
    gResetOverflow = true;
  }
}
#endif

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
    case ab::Kind::Volume: {
      // User scale through level_control: the limit and LINE hold for the console too.
      if (gLevels == nullptr) {
        e = au::Error::Busy;
        break;
      }
      voxone::audio::LevelOutcome r;
      {
        ApiLock lock(pdMS_TO_TICKS(3000));
        if (!lock.held()) {
          e = au::Error::Busy;
          break;
        }
        r = gLevels->setVolume(cmd.volume, millis());
      }
      if (r.status == voxone::audio::LevelStatus::UnsupportedInOutputMode) {
        Serial.println("AUDIO result=error code=unsupported_in_output_mode");
        return true;
      }
      e = r.status == voxone::audio::LevelStatus::InvalidValue ? au::Error::BadVolume : au::Error::None;
      break;
    }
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
bool benchDrop(uint32_t ms) {
  ApiLock lock(pdMS_TO_TICKS(3000));
  return lock.held() && gWifi != nullptr && gWifi->benchDrop(ms, millis());
}

bool benchNetCommand(const char* line, size_t len) {
  namespace nb = voxone::net::bench;
  uint32_t ms = 0;
  const nb::NetParse p = nb::parseNetLine(line, len, ms);
  if (p == nb::NetParse::NotNet) return false;
  if (p != nb::NetParse::Ok) {
    Serial.printf("NET result=error code=%s\n", nb::netParseId(p));
  } else if (!benchDrop(ms)) {
    Serial.println("NET result=error code=not_connected");
  } else {
    Serial.printf("NET result=ok cmd=drop ms=%lu\n", static_cast<unsigned long>(ms));
  }
  return true;
}

// Lab-only fault for the M3b-2 HIL (VXFAULT1 stations-corrupt): flips one byte of the CRC field
// of stations.bin in place, so the next boot finds a damaged list (RADIO stations load=rejected
// reason=crc_mismatch). The HIL keeps the list in its own memory and restores it through the API.
// Only the physical USB console of the bench image reaches it; it touches nothing else.
// VXFAULT1 wifi-badpsk (M4e HIL): rewrites wifi.cfg (valid format and CRC) with one character of
// the saved password changed, so the next boot meets a wrong saved password (bounded retry, then
// the emergency AP). The running connection and the RAM copy are untouched. Nothing is printed
// but the result code.
const char* benchWifiBadPsk() {
  ApiLock lock(pdMS_TO_TICKS(3000));
  if (!lock.held()) return "busy";
  if (gWifiStore == nullptr || !gMount.ok()) return "storage_unavailable";
  if (!gWifiStore->has()) return "missing";
  voxone::net::WifiCredentials c = gWifiStore->get();
  if (c.password.empty()) return "open_network";
  char& ch = c.password.back();
  if (c.password.size() == voxone::net::kPskHexLength) {
    ch = ch == '0' ? '1' : '0';
  } else {
    ch = ch == 'x' ? 'y' : 'x';
  }
  std::string bytes = voxone::net::encodeWifiConfig(c);
  const bool ok = !bytes.empty() && gFs.write(gWifiStore->path(), bytes);
  voxone::auth::secureWipe(bytes);
  return ok ? nullptr : "write_failed";
}

bool benchFaultCommand(const char* line, size_t len) {
  static constexpr char kCmd[] = "VXFAULT1 stations-corrupt";
  static constexpr char kWifiCmd[] = "VXFAULT1 wifi-badpsk";
  while (len > 0 && (line[len - 1] == '\r' || line[len - 1] == ' ')) --len;
  if (len < 9 || std::memcmp(line, "VXFAULT1 ", 9) != 0) return false;
  if (len == sizeof(kWifiCmd) - 1 && std::memcmp(line, kWifiCmd, len) == 0) {
    const char* e = benchWifiBadPsk();
    if (e == nullptr) {
      Serial.println("FAULT result=ok cmd=wifi-badpsk applies_after_restart=1");
    } else {
      Serial.printf("FAULT result=error code=%s\n", e);
    }
    return true;
  }
  const char* code = nullptr;
  if (len != sizeof(kCmd) - 1 || std::memcmp(line, kCmd, len) != 0) {
    code = "bad_format";
  } else {
    ApiLock lock(pdMS_TO_TICKS(3000));
    if (!lock.held()) {
      code = "busy";
    } else if (gStations == nullptr || !gMount.ok()) {
      code = "storage_unavailable";
    } else {
      std::string bytes;
      const voxone::storage::ReadResult rr = gFs.read(gStations->path(), bytes, voxone::radio::kMaxFileSize);
      if (rr == voxone::storage::ReadResult::Missing) {
        code = "missing";
      } else if (rr != voxone::storage::ReadResult::Ok || bytes.size() < voxone::radio::kStationsHeaderSize) {
        code = "read_failed";
      } else {
        bytes[12] = static_cast<char>(bytes[12] ^ 0x5A);
        if (!gFs.write(gStations->path(), bytes)) code = "write_failed";
      }
    }
  }
  if (code == nullptr) {
    Serial.println("FAULT result=ok cmd=stations-corrupt applies_after_restart=1");
  } else {
    Serial.printf("FAULT result=error code=%s\n", code);
  }
  return true;
}

// Lab-only (G2-HTTP HIL): HTTPSTAT on demand, for 1 s samples during load tests. Read-only.
bool benchHttpStatCommand(const char* line, size_t len) {
  static constexpr char kCmd[] = "VXNET1 httpstat";
  while (len > 0 && (line[len - 1] == '\r' || line[len - 1] == ' ')) --len;
  if (len != sizeof(kCmd) - 1 || std::memcmp(line, kCmd, len) != 0) return false;
  if (gHttp == nullptr) {
    Serial.println("NET result=error code=http_not_running");
  } else {
    printHttpStat();
  }
  return true;
}

// Lab-only input injection (VXIN1, M5b): synthetic pin levels (contact bounce included) through
// the same InputEngine, queue and UI path as the pins - proves the logic and the event path on the
// device, not the wiring. Tokens, space separated (one script, at most Script::kMax steps):
//   rotl N | rotr N (3 ms per state, bounce) | fastl N | fastr N (1 ms per state, no bounce)
//   click | double | long | pclick | pdouble | plong | hold MS | a|b|k|p MS (raw press of a line,
//   Buttons3 A/B with auto-repeat)
//   VXIN1 stat | VXIN1 pins (raw levels of A/B/KEY/POWER, read only)
//   VXIN1 probe (pull-down/pull-up/plain reads) | VXIN1 watch MS (raw edges, G2-INPUT-L0)
bool benchInputCommand(const char* line, size_t len) {
  while (len > 0 && (line[len - 1] == '\r' || line[len - 1] == ' ')) --len;
  if (len < 6 || std::memcmp(line, "VXIN1 ", 6) != 0) return false;
  const std::string arg(line + 6, len - 6);
  voxone::input::InputEngine* eng = voxone::input::esp::engine();
  if (eng == nullptr) {
    printLine("INPUT result=error code=input_off");
    return true;
  }
  if (arg == "stat") {
    printInputStat();
    return true;
  }
  if (arg == "probe") {  // G2-INPUT-L0: pull-down / pull-up / plain reads of every line
    namespace ie = voxone::input::esp;
    const ie::PinMatrix m = ie::pullMatrix();
    Serial.printf("INPUT probe samples=%u a=%u/%u/%u b=%u/%u/%u key=%u/%u/%u power=%u/%u/%u (highs pd/pu/plain)\n",
                  ie::kPullSamples, m.a.down, m.a.up, m.a.plain, m.b.down, m.b.up, m.b.plain, m.key.down, m.key.up,
                  m.key.plain, m.power.down, m.power.up, m.power.plain);
    return true;
  }
  if (arg.rfind("watch ", 0) == 0) {  // G2-INPUT-L0: raw edges of the pins for N ms
    char* end = nullptr;
    const long ms = std::strtol(arg.c_str() + 6, &end, 10);
    if (end == arg.c_str() + 6 || *end != '\0' || ms < 100 || ms > 120000) {
      printLine("INPUT result=error code=bad_watch");
    } else if (!voxone::input::esp::watchStart(static_cast<uint32_t>(ms))) {
      printLine("INPUT result=error code=busy");
    } else {
      Serial.printf("INPUT watch result=ok ms=%ld\n", ms);
    }
    return true;
  }
  if (arg == "pins") {
    const voxone::LocalInputPins& p = gBoard.input;
    const voxone::input::esp::ProbeResult& pr = voxone::input::esp::probe();
    Serial.printf("INPUT pins a=%d b=%d key=%d power=%d probe_a=%s probe_b=%s probe_key=%s power_released=%d\n",
                  digitalRead(p.a), digitalRead(p.b), digitalRead(p.key), digitalRead(p.power),
                  voxone::input::lineProbeId(pr.a), voxone::input::lineProbeId(pr.b),
                  voxone::input::lineProbeId(pr.key), pr.power ? 1 : 0);
    return true;
  }
  voxone::input::Script sc(eng->config());
  size_t pos = 0;
  bool ok = true;
  uint32_t total = 0;
  while (ok && pos < arg.size()) {
    const size_t sp = arg.find(' ', pos);
    const std::string tok = arg.substr(pos, sp == std::string::npos ? std::string::npos : sp - pos);
    pos = sp == std::string::npos ? arg.size() : sp + 1;
    if (tok.empty()) continue;
    auto number = [&](int lo, int hi, int& out) {
      const size_t sp2 = arg.find(' ', pos);
      const std::string n = arg.substr(pos, sp2 == std::string::npos ? std::string::npos : sp2 - pos);
      pos = sp2 == std::string::npos ? arg.size() : sp2 + 1;
      char* end = nullptr;
      const long v = std::strtol(n.c_str(), &end, 10);
      if (n.empty() || *end != '\0' || v < lo || v > hi) return false;
      out = static_cast<int>(v);
      return true;
    };
    int n = 0;
    if (tok == "rotl" || tok == "rotr") {
      ok = number(1, 20, n) && sc.detents(n, tok == "rotl" ? -1 : 1, 3, true);
      sc.hold(5);
    } else if (tok == "fastl" || tok == "fastr") {
      ok = number(1, 60, n) && sc.detents(n, tok == "fastl" ? -1 : 1, 1, false);
      sc.hold(5);
    } else if (tok == "click") {
      ok = sc.press('k', 80);
      sc.hold(400);
    } else if (tok == "double") {
      ok = sc.press('k', 60);
      sc.hold(120);
      ok = ok && sc.press('k', 60);
      sc.hold(400);
    } else if (tok == "long") {
      ok = sc.press('k', 700);
      sc.hold(300);
    } else if (tok == "pclick") {
      ok = sc.press('p', 120);
      sc.hold(500);
    } else if (tok == "pdouble") {
      ok = sc.press('p', 90);
      sc.hold(150);
      ok = ok && sc.press('p', 90);
      sc.hold(500);
    } else if (tok == "plong") {
      ok = sc.press('p', 3300);
      sc.hold(500);
    } else if (tok == "hold") {
      ok = number(1, 60000, n);
      if (ok) sc.hold(static_cast<uint16_t>(n));
    } else if (tok == "a" || tok == "b" || tok == "k" || tok == "p") {  // raw press of one line
      ok = number(1, 10000, n) && sc.press(tok[0], static_cast<uint16_t>(n));
      sc.hold(400);
    } else {
      ok = false;
    }
  }
  if (!ok || sc.size() == 0 || sc.size() >= voxone::input::Script::kMax) {
    printLine("INPUT result=error code=bad_script");
    return true;
  }
  for (size_t i = 0; i < sc.size(); ++i) total += sc.at(i).ms;
  if (!voxone::input::esp::inject(sc)) {
    printLine("INPUT result=error code=busy");
    return true;
  }
  char out[96];
  std::snprintf(out, sizeof(out), "INPUT inject result=ok steps=%u ms=%lu", static_cast<unsigned>(sc.size()),
                static_cast<unsigned long>(total));
  printLine(out);
  return true;
}

// Lab-only UI action injection (VXUI1, M5a): the logical actions of UX_CONTRACT §3 before the
// physical encoder exists, plus a view dump and a frame read-out. The view dump redacts the
// setup code; the frame read-out is refused while a setup code is on the panel (UX-SEC-001).
//   VXUI1 <rotl|rotr|click|double|long|pclick|pdouble|plong>   VXUI1 state|stats|snap
// Bench-only render / flush timing (VXUI1 bench, M5c): fixed scenes on a scratch PSRAM frame with
// its own renderer (the live screen is not touched), then the live frame re-sent to the panel
// (identical pixels, invisible): a full frame and a title-sized strip. Times in microseconds;
// `call` = time in blitStride, `wire` = until the panel driver is idle again.
void uiBench() {
  using namespace voxone::ui;
  uint16_t* buf = static_cast<uint16_t*>(heap_caps_malloc(480 * 320 * sizeof(uint16_t), MALLOC_CAP_SPIRAM));
  if (buf == nullptr) {
    printLine("UI result=error code=no_memory");
    return;
  }
  {
    Rgb565Canvas c(480, 320, buf);
    ColorRenderer r(c);
    ViewModel vm;
    vm.screen = Screen::Player;
    vm.station = "Radio Przykładowe FM";
    vm.artist = "Zespół Przykładowy";
    vm.title = "Bardzo długi tytuł utworu, który przewija się w strefie środkowej";
    vm.scrollPxPerS = 40;
    vm.scrollPauseMs = 1500;
    vm.state = "Gra";
    vm.format = "MP3 128 kb/s";
    vm.volume = 25;
    vm.sourceShort = "RADIO";
    auto full = [&](const ViewModel& v, int n) {
      uint32_t sum = 0, mx = 0;
      for (int i = 0; i < n; ++i) {
        r.invalidate();
        const uint32_t t = micros();
        r.render(v);
        const uint32_t d = micros() - t;
        sum += d;
        mx = std::max(mx, d);
        c.clearDirty();
      }
      return std::make_pair(sum / n, mx);
    };
    const auto player = full(vm, 4);
    // 3 s of scrolling at the frame rate, from the end of the start pause
    uint32_t steps = 0, stepSum = 0, stepMax = 0;
    uint64_t px = 0;
    for (uint32_t ms = 1500; ms < 4500; ms += 33) {
      vm.nowMs = ms;
      const uint32_t t = micros();
      r.render(vm);
      const uint32_t d = micros() - t;
      if (!c.dirty().empty()) {
        ++steps;
        stepSum += d;
        stepMax = std::max(stepMax, d);
        for (const Rect& d2 : c.dirty()) px += static_cast<uint64_t>(d2.w) * d2.h;
      }
      c.clearDirty();
    }
    ViewModel l;
    l.screen = Screen::Stations;
    l.header = "STACJA";
    l.center = "Bardzo Długa Nazwa Stacji Radiowej";
    l.footerLeft = "2/12";
    l.footerRight = "GRA";
    l.hasPrev = l.hasNext = true;
    l.scrollPxPerS = 40;
    l.scrollPauseMs = 1500;
    const auto list = full(l, 4);
    ViewModel l2 = l;
    l2.center = "Krótka";
    uint32_t moveMax = 0, moveSum = 0;
    for (int i = 0; i < 6; ++i) {
      const uint32_t t = micros();
      r.render(i % 2 ? l : l2);
      const uint32_t d = micros() - t;
      moveSum += d;
      moveMax = std::max(moveMax, d);
      c.clearDirty();
    }
    ViewModel v;
    v.screen = Screen::Volume;
    v.header = "GŁOŚNOŚĆ";
    v.center = "25";
    v.centerNumber = true;
    v.slider = 25;
    const auto volume = full(v, 4);
    uint32_t t = micros();
    c.resetClip();
    c.fill(Rect{0, 0, 480, 320}, Rgb{11, 17, 24});
    const uint32_t fillUs = micros() - t;
    t = micros();
    c.text(assets::kB40, 44, 176, l.center, Rgb{244, 248, 252});
    const uint32_t textUs = micros() - t;
    Serial.printf("UI bench render player_full=%lu/%lu scroll_steps=%lu step_avg=%lu step_max=%lu scroll_px=%llu "
                  "list_full=%lu/%lu list_move=%lu/%lu volume_full=%lu/%lu fill_full=%lu text_b40=%lu\n",
                  static_cast<unsigned long>(player.first), static_cast<unsigned long>(player.second),
                  static_cast<unsigned long>(steps), static_cast<unsigned long>(steps ? stepSum / steps : 0),
                  static_cast<unsigned long>(stepMax), static_cast<unsigned long long>(px),
                  static_cast<unsigned long>(list.first), static_cast<unsigned long>(list.second),
                  static_cast<unsigned long>(moveSum / 6), static_cast<unsigned long>(moveMax),
                  static_cast<unsigned long>(volume.first), static_cast<unsigned long>(volume.second),
                  static_cast<unsigned long>(fillUs), static_cast<unsigned long>(textUs));
  }
  heap_caps_free(buf);
  if (uiFlushPending()) {
    printLine("UI bench flush skipped=flush_pending");
    return;
  }
  auto send = [](int x, int y, int w, int h, uint32_t& call, uint32_t& wire) {
    const uint32_t t0 = micros();
    gPanel.blitStride(x, y, w, h, gFrameBuf + static_cast<size_t>(y) * 480 + x, 480);
    call = micros() - t0;
    gPanel.waitIdle();
    wire = micros() - t0;
  };
  uint32_t fCall, fWire, sCall, sWire;
  send(0, 0, 480, 320, fCall, fWire);
  send(16, 136, 448, 32, sCall, sWire);
  Serial.printf("UI bench flush full_call=%lu full_wire=%lu strip_call=%lu strip_wire=%lu spi_hz=%lu\n",
                static_cast<unsigned long>(fCall), static_cast<unsigned long>(fWire),
                static_cast<unsigned long>(sCall), static_cast<unsigned long>(sWire),
                static_cast<unsigned long>(gBoard.panel.spiHz));
}

bool benchUiCommand(const char* line, size_t len) {
  while (len > 0 && (line[len - 1] == '\r' || line[len - 1] == ' ')) --len;
  if (len < 6 || std::memcmp(line, "VXUI1 ", 6) != 0) return false;
  const std::string arg(line + 6, len - 6);
  if (gUi == nullptr) {
    printLine("UI result=error code=ui_off");
    return true;
  }
  const uint32_t now = millis();
  if (arg == "stats") {
    printUiStat(now);
    return true;
  }
  if (arg == "bench") {
    uiBench();
    return true;
  }
  if (arg == "snap") {
    if (gSetupVisible) {
      printLine("UI result=error code=setup_code_visible");
      return true;
    }
    if (gApSecretVisible) {
      printLine("UI result=error code=ap_password_visible");
      return true;
    }
    // RGB565 little-endian rows, base64 in lines of 3072 bytes (scripts/ui_frames.py).
    static const char kB64[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    const size_t total = static_cast<size_t>(gCanvas->width()) * gCanvas->height() * 2;
    const uint8_t* bytes = reinterpret_cast<const uint8_t*>(gFrameBuf);
    Serial.printf("UI snap begin w=%d h=%d bpp=16 bytes=%u fnv=%016llx screen=%s\n", gCanvas->width(),
                  gCanvas->height(), static_cast<unsigned>(total), static_cast<unsigned long long>(gCanvas->hash()),
                  voxone::ui::screenId(gUi->screen()));
    static char out[4096 + 16];
    for (size_t off = 0; off < total; off += 3072) {
      const size_t n = std::min<size_t>(3072, total - off);
      size_t o = 0;
      std::memcpy(out, "UI snap ", 8);
      o = 8;
      for (size_t i = 0; i < n; i += 3) {
        const uint32_t v = (bytes[off + i] << 16) | (i + 1 < n ? bytes[off + i + 1] << 8 : 0) | (i + 2 < n ? bytes[off + i + 2] : 0);
        out[o++] = kB64[(v >> 18) & 63];
        out[o++] = kB64[(v >> 12) & 63];
        out[o++] = i + 1 < n ? kB64[(v >> 6) & 63] : '=';
        out[o++] = i + 2 < n ? kB64[v & 63] : '=';
      }
      out[o++] = '\r';
      out[o++] = '\n';
      Serial.write(reinterpret_cast<const uint8_t*>(out), o);
      feedLoopWDT();
    }
    printLine("UI snap end");
    return true;
  }
  ApiLock lock(pdMS_TO_TICKS(3000));
  if (!lock.held()) {
    printLine("UI result=error code=busy");
    return true;
  }
  voxone::ui::UiInput in = uiInputLocked(now);
  if (arg == "state") {
    const std::string text = gUi->view(in, now).toText();  // setup code redacted
    voxone::auth::secureWipe(in.setupCode);
    voxone::auth::secureWipe(in.apPassword);
    size_t start = 0;
    while (start < text.size()) {
      const size_t end = text.find('\n', start);
      const std::string l = "UI view " + text.substr(start, end - start);
      printLine(l.c_str());
      if (end == std::string::npos) break;
      start = end + 1;
    }
    return true;
  }
  voxone::ui::Action a;
  if (!voxone::ui::parseAction(arg.c_str(), a)) {
    voxone::auth::secureWipe(in.setupCode);
    voxone::auth::secureWipe(in.apPassword);
    printLine("UI result=error code=bad_action");
    return true;
  }
  const uint32_t ignored = gUi->ignored();
  gUi->handle(a, in, now);
  voxone::auth::secureWipe(in.setupCode);
    voxone::auth::secureWipe(in.apPassword);
  char out[160];
  std::snprintf(out, sizeof(out), "UI result=ok action=%s screen=%s handled=%d service=%s", voxone::ui::actionId(a),
                voxone::ui::screenId(gUi->screen()), gUi->ignored() == ignored ? 1 : 0,
                gUi->ignored() == ignored && !gUiPort->last().empty() ? gUiPort->last().c_str() : "-");
  printLine(out);
  return true;
}

#if VOXONE_BENCH_AUDIO_CONTROL
// M4f level measurement (bench image only): `VXBT1 level` -> `BTLEVEL in=L,R out=L,R` = peak
// sample magnitude (16-bit units) before and after the library's volume stage since the last
// read; `VXBT1 stat` -> a BTSTAT line now. One attenuation stage = `in` does not follow the
// volume (the module sends unity PCM), `out` follows the MAIN curve.
}  // namespace
namespace voxone::audio {
extern std::atomic<uint32_t> gBenchPeak[4];
}
void printBtStat();  // after setup(), next to the other status lines
namespace {
bool benchBtCommand(const char* line, size_t len) {
  const std::string l(line, len);
  if (l == "VXBT1 level") {
    uint32_t p[4];
    for (int i = 0; i < 4; ++i) p[i] = voxone::audio::gBenchPeak[i].exchange(0);
    Serial.printf("BTLEVEL in=%lu,%lu out=%lu,%lu\n", static_cast<unsigned long>(p[0]), static_cast<unsigned long>(p[1]),
                  static_cast<unsigned long>(p[2]), static_cast<unsigned long>(p[3]));
    return true;
  }
  if (l == "VXBT1 stat") {
    if (gBt != nullptr) {
      printBtStat();
    } else {
      Serial.printf("BTSTAT state=off\n");
    }
    return true;
  }
  return false;
}
#endif

bool benchOtherCommand(const char* line, size_t len) {
  if (factoryResetCommand(line, len)) return true;
  if (benchHttpStatCommand(line, len)) return true;
  if (voxone::net::trace::benchCommand(line, len)) return true;
  if (voxone::search::esp::benchCommand(line, len)) return true;
  if (benchFaultCommand(line, len)) return true;
  if (benchUiCommand(line, len)) return true;
  if (benchInputCommand(line, len)) return true;
#if VOXONE_BENCH_AUDIO_CONTROL
  if (benchAudioCommand(line, len)) return true;
  if (benchBtCommand(line, len)) return true;
#endif
  return benchNetCommand(line, len);
}

// Lab-only: credentials go from the console line to the Wi-Fi manager (RAM only, never saved).
bool benchWifi(const voxone::net::bench::Credentials& c) {
  voxone::net::WifiCredentials w(std::string(reinterpret_cast<const char*>(c.ssid), c.ssidLen),
                                 std::string(reinterpret_cast<const char*>(c.password), c.passwordLen));
  ApiLock lock(pdMS_TO_TICKS(3000));
  return lock.held() && gWifi != nullptr && gWifi->benchConnect(w, millis());
}

voxone::net::bench::Console gConsole(
    benchWifi,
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
  // Called under the API lock (router, state feed).
  if (gWifi != nullptr) {
    i.networkState = voxone::net::netStateId(gWifi->status().state);
    i.ip = gWifi->online() ? voxone::net::esp::ipText(gWifi->ip()) : "";
    i.rssi = gWifi->online() ? voxone::net::esp::rssi() : 0;
  } else {
    i.networkState = "off";
  }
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
    gPanelUp = true;
    const uint32_t ui0 = millis();
    const bool uiUp = uiBegin();
    const voxone::gfx::Size sz = gPanel.size();
    Serial.printf("PANEL st7796s %ux%u rotation=%u spi_hz=%lu ui=%s splash_ms=%lu\n", sz.width, sz.height,
                  static_cast<unsigned>(gPanel.rotation()),
                  static_cast<unsigned long>(gBoard.panel.spiHz), uiUp ? "color480x320" : "no_psram",
                  static_cast<unsigned long>(millis() - ui0));
  }
  gServices[static_cast<size_t>(voxone::config::Slot::Display)] = gPanelUp ? "ready" : "absent";

  // User settings (M4a): read only (a missing file = defaults, nothing written); the output
  // level follows the startup rule, MUTE off, nothing plays.
  static voxone::config::UserSettingsStore userSettings(gMount.ok() ? &gFs : nullptr, kConfigDir);
  gUserSettings = &userSettings;
  userSettings.load();
  static ServiceLevelPort levelPort;
  // The port is safe before the audio service runs (requestLevel answers busy without it).
  static voxone::audio::LevelControl levels(userSettings, &levelPort);
  gLevels = &levels;
  levels.begin(millis(), false);  // the mapped startup level becomes the engine's initial level
  {
    const voxone::audio::LevelView lv = levels.view();
    Serial.printf("SETTINGS load=%s reason=%s max_volume=%u startup=%s startup_volume=%u last_volume=%u output_mode=%s "
                  "encoder=%s return_timeout_s=%u volume=%u output_level=%u\n",
                  voxone::config::userLoadId(userSettings.loadStatus()),
                  voxone::config::decodeErrorId(userSettings.decodeError()), static_cast<unsigned>(lv.settings.maxVolume),
                  voxone::config::startupModeId(lv.settings.startupMode), static_cast<unsigned>(lv.settings.startupVolume),
                  static_cast<unsigned>(lv.settings.lastVolume), voxone::config::outputModeId(lv.settings.outputMode),
                  voxone::config::encoderModeId(lv.settings.encoderMode), static_cast<unsigned>(lv.settings.returnTimeoutS),
                  static_cast<unsigned>(lv.volume), static_cast<unsigned>(lv.output));
  }
  // Audio: the service runs only if the validated config selects PCM5102A (catalog ->
  // mechanism svc.audio_i2s); audio_none = no service. It plays only on request.
  bool audioUp = false;
  const std::string& audioOut = settings.effective().slot(voxone::config::Slot::AudioOut);
  if (check.error == voxone::BoardError::None && audioOut == kAudioOutId) {
    voxone::audio::ServiceConfig acfg;
    acfg.initialVolume = levels.view().output;
    voxone::audio::tls::setLog(printLine);
    audioUp = voxone::audio::begin(gBoard.audioOut, acfg, networkUp, printLine);
    Serial.printf("AUDIO service=%s lib=ESP32-audioI2S-4.0.1+P0-P14 tls=ca_bundle,host,dates,clock "
                  "i2s=bclk%d,lrck%d,dout%d audio_task_core=%u "
                  "audio_task_stack=%d ctl_core=%u volume=%u\n",
                  audioUp ? "ready" : "failed", gBoard.audioOut.bclk, gBoard.audioOut.lrck, gBoard.audioOut.dout,
                  static_cast<unsigned>(acfg.audioTaskCore), AUDIO_TASK_STACK_SIZE,
                  static_cast<unsigned>(acfg.controlTaskCore), static_cast<unsigned>(acfg.initialVolume));
  } else {
    Serial.printf("AUDIO service=off audio_out=%s\n", audioOut.empty() ? "-" : audioOut.c_str());
  }
  gServices[static_cast<size_t>(voxone::config::Slot::AudioOut)] = audioUp ? "ready" : "absent";
  // Local administrator (M2c). The KDF must match the host reference, else no write API at all.
  gApiMutex = xSemaphoreCreateMutex();
  const bool kdfOk = voxone::auth::esp::selfTest();
  uint32_t probeUs = 0;
  if (kdfOk) {
    uint8_t probe[32];
    const uint32_t t0 = micros();
    voxone::auth::esp::pbkdf2Sha256(reinterpret_cast<const uint8_t*>("probe"), 5,
                                    reinterpret_cast<const uint8_t*>("probe-salt"), 10, 1000, probe, sizeof(probe));
    probeUs = micros() - t0;
  }
  if (kdfOk) {
    voxone::auth::AuthConfig acfg;
    acfg.iterations = kAuthIterations;
    acfg.clock = [] { return static_cast<uint32_t>(millis()); };
    static voxone::auth::AuthService auth(gMount.ok() ? &gFs : nullptr, kConfigDir, timedKdf,
                                          voxone::auth::esp::randomFill, acfg, authEvent);
    gAuth = &auth;
    auth.begin();
  }
  Serial.printf("AUTH kdf=pbkdf2-sha256 selftest=%s iterations=%lu probe_1000_us=%lu est_verify_ms=%lu account=%s "
                "sessions_max=%u idle_s=%lu max_age_s=%lu\n",
                kdfOk ? "ok" : "fail", static_cast<unsigned long>(kAuthIterations), static_cast<unsigned long>(probeUs),
                static_cast<unsigned long>(static_cast<uint64_t>(probeUs) * kAuthIterations / 1000 / 1000),
                gAuth ? voxone::auth::accountStateId(gAuth->account()) : "disabled",
                static_cast<unsigned>(voxone::auth::SessionConfig{}.capacity),
                static_cast<unsigned long>(voxone::auth::SessionConfig{}.idleMs / 1000),
                static_cast<unsigned long>(voxone::auth::SessionConfig{}.maxAgeMs / 1000));
  // Radio (M3b-2): the saved station list (no write at boot) and the player on the audio service.
  static voxone::radio::StationStore stations(gMount.ok() ? &gFs : nullptr, kConfigDir);
  gStations = &stations;
  stations.load();
  static ServicePort servicePort;
  static voxone::radio::RadioPlayer player(stations, audioUp ? &servicePort : nullptr);
  gPlayer = &player;
  gUiServices.player = audioUp ? &player : nullptr;  // no audio service: STACJA unavailable
  gUiServices.stations = &stations;
  gUiServices.levels = &levels;
  gUiServices.power = &gPower;
  // Home Assistant (GEN2-26): a plain source on the same audio owner as the radio.
  static voxone::ha::HaSource haSource(audioUp ? &servicePort : nullptr);
  if (audioUp) gHa = &haSource;
  gUiServices.ha = gHa;
  // VoxOneBT (M4f): only with the audio service (the library owns the DAC and the one gain) and
  // a module connector on the board; whether a module answers is the link's probe.
  {
    const voxone::BtModulePins& bp = gBoard.btModule;
    const bool wired = bp.uartRx != voxone::kNoPin && bp.uartTx != voxone::kNoPin && bp.i2sBclk != voxone::kNoPin &&
                       bp.i2sWs != voxone::kNoPin && bp.i2sDin != voxone::kNoPin;
    bool rxUp = false;
    bool linkUp = false;
    if (check.error == voxone::BoardError::None && audioUp && wired) {
      rxUp = voxone::audio::btrx::begin({bp.i2sBclk, bp.i2sWs, bp.i2sDin});
      linkUp = rxUp && voxone::bt::esp::begin({bp.uartRx, bp.uartTx});
    }
    if (linkUp) gBt = &voxone::bt::esp::control();
    Serial.printf("BT service=%s rx=%s rx_err=%d uart=rx%d,tx%d baud=%lu i2s_rx=bclk%d,ws%d,din%d dma=%lux%lu "
                  "ring_frames=%lu link_stack=%lu\n",
                  linkUp ? "ready" : (wired && audioUp ? "failed" : "off"), rxUp ? "ready" : "off",
                  voxone::audio::btrx::lastError(), bp.uartRx, bp.uartTx,
                  static_cast<unsigned long>(voxone::bt::esp::kBaud), bp.i2sBclk, bp.i2sWs, bp.i2sDin,
                  static_cast<unsigned long>(voxone::audio::btrx::kDmaDesc),
                  static_cast<unsigned long>(voxone::audio::btrx::kDmaFrames),
                  static_cast<unsigned long>(voxone::audio::btrx::kRingFrames),
                  static_cast<unsigned long>(voxone::bt::esp::kTaskStack));
  }
  Serial.printf("HA service=%s tls=verified url_max=%lu\n", gHa != nullptr ? "ready" : "off",
                static_cast<unsigned long>(voxone::audio::kMediaUrlMax));
  {
    voxone::core::SourcePorts ports;
    ports.radioActive = [] {
      if (!voxone::audio::started()) return false;
      const voxone::audio::State st = voxone::audio::snapshot().state;
      return st == voxone::audio::State::Playing || st == voxone::audio::State::Connecting ||
             st == voxone::audio::State::Retrying || st == voxone::audio::State::WaitingNetwork;
    };
    ports.radioStop = [] {
      if (gPlayer != nullptr) gPlayer->stop();
    };
    ports.radioResume = [] {
      if (gPlayer != nullptr) gPlayer->resume();
    };
    ports.route = [](const voxone::core::Route& r) {
      voxone::audio::btrx::request(r);
      Serial.printf("BT route=%s rate=%lu gen=%lu\n", r.on ? "on" : "off", static_cast<unsigned long>(r.sampleRate),
                    static_cast<unsigned long>(r.generation));
    };
    ports.routeApplied = [](uint32_t gen) { return voxone::audio::btrx::applied(gen); };
    ports.homeAssistant = gHa != nullptr;
    ports.haStop = [] {
      if (gHa != nullptr) gHa->leave();
    };
    static voxone::core::SourceManager sourceMgr(std::move(ports));
    gSourceMgr = &sourceMgr;
  }
  gUiServices.sources = gSourceMgr;
  gUiServices.bt = gBt;
  gPower.setHooks({[](uint32_t now) {
                     if (gLevels != nullptr) gLevels->standby(now);  // last volume saved, MUTE off
                     // VoxOneBT active: the phone pauses (AVRCP); the output ramps to 0 below.
                     if (gBt != nullptr && gSourceMgr != nullptr &&
                         gSourceMgr->active() == voxone::core::Source::Bluetooth) {
                       gBt->pause();
                     }
                     if (voxone::audio::started()) voxone::audio::requestLevel(0, false);  // ramp to silence
                     gStandbyStopAtMs = (now + kStandbyStopDelayMs) | 1u;
                     Serial.printf("POWER state=standby cause=%s\n", voxone::core::powerCauseId(gPower.lastCause()));
                   },
                   [](uint32_t now) {
                     gStandbyStopAtMs = 0;
                     if (gLevels != nullptr) gLevels->wake(now);  // start / last rule, MUTE off, no autoplay
                     Serial.printf("POWER state=on\n");
                   }});
  {
    // Local input (M5b): the hardware config chooses EC11 / Buttons3 / none; POWER always.
    const std::string& inputId = settings.effective().slot(voxone::config::Slot::Input);
    const voxone::input::Kind kind = inputId == "ec11"       ? voxone::input::Kind::Ec11
                                     : inputId == "buttons3" ? voxone::input::Kind::Buttons3
                                                             : voxone::input::Kind::None;
    const bool inputUp = check.error == voxone::BoardError::None && voxone::input::esp::start(gBoard.input, kind);
    const voxone::input::esp::ProbeResult& pr = voxone::input::esp::probe();
    Serial.printf("INPUT service=%s kind=%s active=%s probe_a=%s probe_b=%s probe_key=%s power_released=%d "
                  "reverse=%d pins=a%d,b%d,key%d,power%d sample_ms=1\n",
                  inputUp ? "ready" : "failed", voxone::input::kindId(kind),
                  voxone::input::kindId(voxone::input::esp::activeKind()), voxone::input::lineProbeId(pr.a),
                  voxone::input::lineProbeId(pr.b), voxone::input::lineProbeId(pr.key), pr.power ? 1 : 0,
                  gBoard.input.encoderReverse ? 1 : 0, gBoard.input.a, gBoard.input.b, gBoard.input.key, gBoard.input.power);
    gServices[static_cast<size_t>(voxone::config::Slot::Input)] =
        inputUp && voxone::input::esp::activeKind() != voxone::input::Kind::None ? "ready" : "absent";
    gServices[static_cast<size_t>(voxone::config::Slot::Power)] =
        settings.effective().slot(voxone::config::Slot::Power) == "soft_standby" ? "ready" : "absent";
  }
  Serial.printf("RADIO stations load=%s reason=%s count=%u max=%u playback=%s\n",
                voxone::radio::storeLoadId(stations.loadStatus()),
                voxone::radio::stationDecodeId(stations.decodeError()), static_cast<unsigned>(stations.list().size()),
                static_cast<unsigned>(voxone::radio::kMaxStations), audioUp ? "ready" : "off");
  static voxone::net::WsServer ws(wsLimits(), [] { return static_cast<uint32_t>(millis()); });
  gWs = &ws;
  // Station search (M4d): results in RAM only, one search at a time in its own task.
  static voxone::search::SearchService search(voxone::search::ServiceConfig{}, voxone::search::esp::wakeWorker);
  gSearch = &search;
  voxone::search::esp::begin(search, std::string("VoxOne/") + voxone::kFirmwareVersion, printLine);
  Serial.printf("SEARCH service=ready mirrors=%u roots=isrg_x1,isrg_x2 stack=%lu clock_wait_ms=%lu tls_heap_min=%lu\n",
                static_cast<unsigned>(voxone::search::kMirrorCount),
                static_cast<unsigned long>(voxone::search::esp::kStackBytes),
                static_cast<unsigned long>(voxone::search::esp::kClockWaitMs),
                static_cast<unsigned long>(voxone::search::esp::kTlsHeapMin));
  // Wi-Fi (M4e): the saved network (read only at boot) and the manager; begin() below.
  static voxone::net::WifiConfigStore wifiStore(gMount.ok() ? &gFs : nullptr, kConfigDir);
  gWifiStore = &wifiStore;
  wifiStore.load();
  static voxone::net::WifiManager wifi(voxone::net::esp::port(), wifiStore, voxone::net::WifiTiming{},
                                       [](const std::string& line) { printLine(line.c_str()); });
  gWifi = &wifi;
  static voxone::api::NetworkApi netApi(wifi, voxone::auth::esp::randomFill, voxone::net::WifiManager::kApAddress,
                                        "192.168.4.1");
  netApi.rssi = [] { return voxone::net::esp::rssi(); };
  netApi.event = [](const std::string& line) { printLine(line.c_str()); };
  gNetApi = &netApi;
  Serial.printf("NETCFG load=%s reason=%s saved=%d storage=ram_driver nvs=off\n",
                voxone::net::wifiLoadId(wifiStore.loadStatus()), voxone::config::decodeErrorId(wifiStore.decodeError()),
                wifiStore.has() ? 1 : 0);
  static voxone::api::Sources api{gCtx,
                                  settings,
                                  gBoard.name,
                                  gServices,
                                  systemInfo,
                                  voxone::api::findWebAsset,
                                  audioUp ? std::function<voxone::audio::Snapshot()>(voxone::audio::snapshot)
                                          : std::function<voxone::audio::Snapshot()>(),
                                  gAuth,
                                  [] { return static_cast<uint32_t>(millis()); },
                                  [](const std::string& line) { printLine(line.c_str()); },
                                  &stations,
                                  &player,
                                  &levels,
                                  [] { return gSourceMgr != nullptr ? gSourceMgr->active() : voxone::core::Source::Radio; },
                                  gAuth != nullptr ? &ws : nullptr,  // the stream needs a session
                                  &search,
                                  &gPower,
                                  &netApi,
                                  voxone::api::findPortalAsset,
                                  gSourceMgr,
                                  gBt,
                                  gHa};
  gApi = &api;
  {
    ApiLock lock;
    wifi.begin(millis());
  }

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
  gNextHousekeepingMs = millis();
}

// M4e: driver events and timers of the Wi-Fi manager (under the API lock; skipped for this pass
// while a request holds it), state transitions on the console, the AP credentials on the native
// USB console (NETSETUP: the only place besides the panel; HIL packages redact the line).
bool gWifiApUp = false;
bool gSetupIssued = false;
uint32_t gApPrintSession = 0;
uint32_t gApPrintMs = 0;

bool wifiHousekeeping(uint32_t now) {
  static bool lastOnline = false;
  if (gWifi == nullptr) return false;
  ApiLock lock(pdMS_TO_TICKS(5));
  if (!lock.held()) return lastOnline;
  now = millis();
  voxone::net::esp::drainEvents(*gWifi, now);
  gWifi->tick(now);
  const voxone::net::NetStatus st = gWifi->status();
  static voxone::net::NetState lastState = voxone::net::NetState::Unconfigured;
  static bool first = true;
  if (first || st.state != lastState) {  // transitions with a time stamp (reconnect timing in HIL logs)
    Serial.printf("NET wifi=%s error=%s ap=%d saved=%d uptime_ms=%lu\n", voxone::net::netStateId(st.state),
                  voxone::net::netErrorId(st.error), st.apUp ? 1 : 0, st.saved ? 1 : 0, static_cast<unsigned long>(now));
    if (st.state == voxone::net::NetState::Online) {
      Serial.printf("NET ip=%s\n", voxone::net::esp::ipText(st.ip).c_str());
    }
    lastState = st.state;
    first = false;
  }
  gWifiApUp = st.apUp;
  if (st.apUp && (gWifi->apSessions() != gApPrintSession || now - gApPrintMs >= kApReprintMs)) {
    gApPrintSession = gWifi->apSessions();
    gApPrintMs = now;
    const voxone::net::ApCredentials& ap = gWifi->apCredentials();
    char line[128];
    std::snprintf(line, sizeof(line), "NETSETUP ap_ssid=%s ap_password=%s portal=%s/ channel=%u", ap.ssid.c_str(),
                  ap.password.c_str(), kPortalUrl, static_cast<unsigned>(st.apChannel));
    printLine(line);
    voxone::auth::secureWipe(line, sizeof(line));
  }
  lastOnline = gWifi->online();
  return lastOnline;
}

// NETSTAT (M4e): every 10 s with STATUS. No SSID, no password, no address of a client.
void printNetStat(uint32_t now) {
  if (gWifi == nullptr) return;
  voxone::net::NetStatus st;
  voxone::net::ScanView sc;
  {
    ApiLock lock(pdMS_TO_TICKS(20));
    if (!lock.held()) return;
    st = gWifi->status();
    sc = gWifi->scan(now);
  }
  const voxone::net::esp::DnsStats d = voxone::net::esp::dnsStats();
  Serial.printf("NETSTAT state=%s error=%s ap=%d ap_reason=%s ap_clients=%u ap_sessions=%lu channel=%u saved=%d "
                "bench=%d attempt=%u change=%s/%s/%s change_seq=%lu scans=%lu scan_count=%u dns_queries=%lu "
                "dns_answered=%lu dns_task=%d rssi=%d\n",
                voxone::net::netStateId(st.state), voxone::net::netErrorId(st.error), st.apUp ? 1 : 0,
                voxone::net::apReasonId(st.apReason), static_cast<unsigned>(st.apClients),
                static_cast<unsigned long>(gWifi->apSessions()), static_cast<unsigned>(st.apChannel), st.saved ? 1 : 0,
                st.bench ? 1 : 0, static_cast<unsigned>(st.attempt), voxone::net::changeKindId(st.change.kind),
                voxone::net::changeStateId(st.change.state), voxone::net::netErrorId(st.change.error),
                static_cast<unsigned long>(st.change.seq), static_cast<unsigned long>(sc.seq),
                static_cast<unsigned>(sc.entries != nullptr ? sc.entries->size() : 0),
                static_cast<unsigned long>(d.queries), static_cast<unsigned long>(d.answered), d.running ? 1 : 0,
                voxone::net::esp::rssi());
}

// BTSTAT (M4f): every 10 s with STATUS. Module state and counters only: no MAC, no names.
void printBtStat() {
  const voxone::bt::LinkView v = gBt->view();
  const voxone::bt::StreamView s = gBt->stream();
  const voxone::bt::LinkCounters& c = v.counters;
  const char* active = "radio";
  {
    ApiLock lock(pdMS_TO_TICKS(20));
    if (lock.held() && gSourceMgr != nullptr) active = voxone::core::sourceId(gSourceMgr->active());
  }
  Serial.printf("BTSTAT state=%s compatible=%d pcm_unity=%d proto=%u fw=%s source=%s connected=%d playing=%d rate=%lu "
                "vol_session=%d route=%d applied=%d route_rate=%lu frames=%llu starts=%lu gaps=%lu drops=%lu repeats=%lu "
                "ovf_frames=%lu rx_ovf=%lu read_err=%lu lines=%lu bad=%lu overlong=%lu partial=%lu unknown=%lu err=%lu "
                "status_timeouts=%lu identifies=%lu reboots=%lu lost=%lu sent=%lu out_drops=%lu peer_vol=%lu "
                "stale_vol=%lu link_stack_free=%lu\n",
                voxone::bt::moduleStateId(v.state), v.compatible ? 1 : 0, v.pcmUnity ? 1 : 0,
                static_cast<unsigned>(v.proto), v.firmware.empty() ? "-" : v.firmware.c_str(), active,
                v.connected ? 1 : 0, v.playing ? 1 : 0, static_cast<unsigned long>(v.sampleRate), v.volumeSession ? 1 : 0,
                s.route ? 1 : 0, s.applied ? 1 : 0, static_cast<unsigned long>(s.sampleRate),
                static_cast<unsigned long long>(s.frames), static_cast<unsigned long>(s.starts),
                static_cast<unsigned long>(s.gaps), static_cast<unsigned long>(s.drops),
                static_cast<unsigned long>(s.repeats), static_cast<unsigned long>(s.overflowFrames),
                static_cast<unsigned long>(s.rxOverflows), static_cast<unsigned long>(s.readErrors),
                static_cast<unsigned long>(c.lines), static_cast<unsigned long>(c.badLines),
                static_cast<unsigned long>(c.overlong), static_cast<unsigned long>(c.partialDrops),
                static_cast<unsigned long>(c.unknown), static_cast<unsigned long>(c.errors),
                static_cast<unsigned long>(c.statusTimeouts), static_cast<unsigned long>(c.identifies),
                static_cast<unsigned long>(c.reboots), static_cast<unsigned long>(c.lost),
                static_cast<unsigned long>(c.sent), static_cast<unsigned long>(c.outDrops),
                static_cast<unsigned long>(c.peerVolumes), static_cast<unsigned long>(c.staleVolumes),
                static_cast<unsigned long>(voxone::bt::esp::taskStackFree()));
}

// Debounced last-volume write and the selection timeout, under the API lock (the stores are
// owned by the request handler); skipped for this round while a request (e.g. a KDF) holds it.
void housekeeping(uint32_t now) {
  if (gLevels == nullptr || static_cast<int32_t>(now - gNextHousekeepingMs) < 0) return;
  gNextHousekeepingMs = now + kHousekeepingMs;
  ApiLock lock(pdMS_TO_TICKS(20));
  if (!lock.held()) return;
  now = millis();  // the round's time predates the UI frame, console commands and HTTP requests
  gLevels->tick(now);
  if (gSearch != nullptr) gSearch->tick(now);  // drops expired results
  const voxone::core::Source active = gSourceMgr != nullptr ? gSourceMgr->active() : voxone::core::Source::Radio;
  if (gSourceMgr != nullptr) {
    const voxone::core::BtFacts f =
        gBt != nullptr ? voxone::bt::facts(gBt->view(), gBt->usable(), true) : voxone::core::BtFacts{};
    gSourceMgr->tick(f, now);
  }
  if (gBt != nullptr) {
    // Phone volume <-> MAIN volume (one attenuation: level control; the module sends unity PCM).
    const voxone::audio::LevelView lv = gLevels->view();
    const voxone::bt::VolumeSync::Result r = gVolumeSync.tick(*gBt, active == voxone::core::Source::Bluetooth,
                                                              !lv.volumeAdjustable, lv.volume, now);
    if (r.apply) gLevels->setVolume(r.percent, now);
  }
  voxone::core::CloseReason why = voxone::core::CloseReason::None;
  if (gPlayer != nullptr && gPlayer->tick(active, now, gLevels->returnTimeoutMs(), &why)) {
    char line[64];
    std::snprintf(line, sizeof(line), "RADIO selection closed reason=%s", voxone::core::closeReasonId(why));
    printLine(line);
  }
}

void loop() {
  const uint32_t now = millis();
  inputPoll(now);
  standbyHousekeeping(now);
  if (gPanelUp && uiFlushPending()) {
    uiFlushSlice(kFlushBudgetPx);  // the rest of the last frame first; the next one waits for it
  } else if (gPanelUp && static_cast<int32_t>(now - gNextFrameMs) >= 0) {
    uiFrame(now);
    ++gFrame;
    gNextFrameMs += kFramePeriodMs;
    if (static_cast<int32_t>(now - gNextFrameMs) > 0) gNextFrameMs = now + kFramePeriodMs;  // no catch-up burst
  }
  if (gPanelUp && gUi != nullptr) uiPanelPower();
  for (int n = 0; n < kConsoleBytesPerLoop && Serial.available() > 0; ++n) {
#if VOXONE_BENCH_PROVISIONING
    gConsole.feed(static_cast<uint8_t>(Serial.read()));
#else
    feedResetLine(static_cast<uint8_t>(Serial.read()));
#endif
  }
  const bool online = wifiHousekeeping(now);
  if (online) voxone::search::esp::startClock();  // once
  if (!gClockReported && voxone::search::esp::clockValid()) {
    gClockReported = true;
    Serial.printf("TIME valid=1 source=%s uptime_ms=%lu\n", voxone::search::esp::sntpSyncs() > 0 ? "sntp" : "rtc",
                  static_cast<unsigned long>(now));
  }
  if (!gSntpReported && voxone::search::esp::sntpSyncs() > 0) {
    gSntpReported = true;
    Serial.printf("TIME sntp=synced uptime_ms=%lu\n", static_cast<unsigned long>(now));
  }
  // HTTP serves the LAN once online and the portal while the AP is up (one listener, port 80).
  if (!gHttpUp && (online || gWifiApUp)) {
    if (online) voxone::net::twguard::ensureInstalled();  // before the first client can connect
    gHttpUp = xTaskCreatePinnedToCore(httpTask, "http", kHttpStack, nullptr, 1, &gHttpTask, 1) == pdPASS;
    Serial.printf("NET http=%s port=80 task_stack=%lu\n", gHttpUp ? "listening" : "failed",
                  static_cast<unsigned long>(kHttpStack));
  }
  // The account setup follows the network (M2c): the code once the device is online.
  if (online && !gSetupIssued) {
    gSetupIssued = true;
    issueSetupCode(now);  // RF is up: esp_fill_random is backed by true entropy now
  }
  housekeeping(now);
#if VOXONE_BENCH_PROVISIONING
  printInputWatch();
#endif
  if (static_cast<int32_t>(now - gNextStatusMs) >= 0) {
    voxone::reportStatus(gFrame);
    if (online) voxone::net::twguard::ensureInstalled();  // netif re-created
    printNetStat(now);
    printHttpStat();
    if (gPanelUp) printUiStat(now);
    printInputStat();
#if VOXONE_BENCH_PROVISIONING
    if (online) voxone::net::trace::ensureInstalled();
    voxone::net::trace::printSummary();
#endif
    if (voxone::audio::started()) {
      const voxone::audio::Snapshot a = voxone::audio::snapshot();
      Serial.printf("AUDIOSTAT state=%s error=%s cause=%s class=%s retries=%u/%u session=%lu attempts=%lu "
                    "recoveries=%lu codec=%s bitrate=%lu vu=%u,%u frames=%lu station=%lu req=%lu/%lu "
                    "audio_task_stack_free=%lu ctl_stack_free=%lu ctl_tick_gap_max_ms=%lu level=%u level_target=%u "
                    "i2s_underrun_buf=%lu i2s_underrun_gaps=%lu i2s_start_buf=%lu i2s_start_gaps=%lu i2s_switch_buf=%lu "
                    "i2s_switch_gaps=%lu i2s_ovf=%lu i2s_buf_frames=%lu rate=%lu i2s_write_waits=%lu\n",
                    voxone::audio::stateId(a.state), voxone::audio::errorId(a.error), voxone::audio::errorId(a.cause),
                    voxone::audio::errorClassId(a.errorClass), static_cast<unsigned>(a.retries),
                    static_cast<unsigned>(a.maxRetries), static_cast<unsigned long>(a.session),
                    static_cast<unsigned long>(a.attempts), static_cast<unsigned long>(a.recoveries),
                    a.media.codec[0] ? a.media.codec : "-", static_cast<unsigned long>(a.media.bitrate),
                    static_cast<unsigned>(a.media.vuLeft), static_cast<unsigned>(a.media.vuRight),
                    static_cast<unsigned long>(a.media.pcmFrames), static_cast<unsigned long>(a.sourceTag),
                    static_cast<unsigned long>(a.requestsApplied), static_cast<unsigned long>(a.requestsAccepted),
                    static_cast<unsigned long>(voxone::audio::audioTaskStackFree()),
                    static_cast<unsigned long>(voxone::audio::controlTaskStackFree()),
                    static_cast<unsigned long>(voxone::audio::takeTickGapMaxMs()), static_cast<unsigned>(a.volume),
                    static_cast<unsigned>(a.levelTarget), static_cast<unsigned long>(a.media.i2sUnderrunBuffers),
                    static_cast<unsigned long>(a.media.i2sUnderrunGaps), static_cast<unsigned long>(a.media.i2sStartupBuffers),
                    static_cast<unsigned long>(a.media.i2sStartupGaps), static_cast<unsigned long>(a.media.i2sSwitchBuffers),
                    static_cast<unsigned long>(a.media.i2sSwitchGaps), static_cast<unsigned long>(a.media.i2sOverflows),
                    static_cast<unsigned long>(a.media.i2sBufferFrames), static_cast<unsigned long>(a.media.sampleRate),
                    static_cast<unsigned long>(a.media.i2sWriteWaits));
      {
        // GEN2-27: verified TLS of the audio library (P14): counts, cost, last refusal; no host.
        const voxone::audio::tls::Figures tf = voxone::audio::tls::figures();
        Serial.printf("AUDIOTLS stat attempts=%lu ok=%lu refused=%lu failed=%lu certs=%lu handshake_ms_last=%lu "
                      "handshake_ms_max=%lu session_heap_max=%lu heap_free_min=%lu last=%s untrusted=%lu name=%lu "
                      "expired=%lu not_yet_valid=%lu time_unavailable=%lu handshake=%lu no_memory=%lu clock=%s\n",
                      static_cast<unsigned long>(tf.attempts), static_cast<unsigned long>(tf.ok),
                      static_cast<unsigned long>(tf.refused), static_cast<unsigned long>(tf.failed),
                      static_cast<unsigned long>(tf.certsChecked), static_cast<unsigned long>(tf.handshakeMsLast),
                      static_cast<unsigned long>(tf.handshakeMsMax), static_cast<unsigned long>(tf.sessionHeapMax),
                      static_cast<unsigned long>(tf.heapFreeMin), voxone::net::tlsFailureId(tf.last),
                      static_cast<unsigned long>(tf.byFailure[static_cast<size_t>(voxone::net::TlsFailure::Untrusted)]),
                      static_cast<unsigned long>(tf.byFailure[static_cast<size_t>(voxone::net::TlsFailure::NameMismatch)]),
                      static_cast<unsigned long>(tf.byFailure[static_cast<size_t>(voxone::net::TlsFailure::Expired)]),
                      static_cast<unsigned long>(tf.byFailure[static_cast<size_t>(voxone::net::TlsFailure::NotYetValid)]),
                      static_cast<unsigned long>(tf.byFailure[static_cast<size_t>(voxone::net::TlsFailure::TimeUnavailable)]),
                      static_cast<unsigned long>(tf.byFailure[static_cast<size_t>(voxone::net::TlsFailure::Handshake)]),
                      static_cast<unsigned long>(tf.byFailure[static_cast<size_t>(voxone::net::TlsFailure::NoMemory)]),
                      voxone::search::esp::clockValid() ? "valid" : "unset");
      }
      if (gHa != nullptr) {
        const voxone::ha::View hv = gHa->view();  // no URL, no host, no metadata
        Serial.printf("HASTAT state=%s error=%s tls=%s media=%lu finished=%lu errors=%lu engine_finished=%lu source=%s\n",
                      voxone::ha::stateId(hv.state),
                      hv.state == voxone::ha::State::Error ? voxone::audio::errorId(hv.error) : "none",
                      voxone::net::tlsFailureId(hv.tls),
                      static_cast<unsigned long>(hv.mediaId), static_cast<unsigned long>(hv.finished),
                      static_cast<unsigned long>(hv.errors), static_cast<unsigned long>(a.finishedCount),
                      gSourceMgr != nullptr ? voxone::core::sourceId(gSourceMgr->active()) : "radio");
      }
      if (gLevels != nullptr) {
        const voxone::audio::LevelView lv = gLevels->view();
        Serial.printf("LEVELSTAT mode=%s volume=%u muted=%d max=%u output=%u last_pending=%d last_saves=%lu "
                      "last_save_failures=%lu settings_writes=%lu\n",
                      voxone::config::outputModeId(lv.settings.outputMode), static_cast<unsigned>(lv.volume),
                      lv.muted ? 1 : 0, static_cast<unsigned>(lv.settings.maxVolume), static_cast<unsigned>(lv.output),
                      lv.lastSavePending ? 1 : 0, static_cast<unsigned long>(lv.lastSaves),
                      static_cast<unsigned long>(lv.lastSaveFailures), static_cast<unsigned long>(gLevels->writes()));
      }
    }
    if (gBt != nullptr) printBtStat();
    gNextStatusMs += kStatusPeriodMs;
  }
  delay(5);
}

#endif  // PIO_UNIT_TESTING
