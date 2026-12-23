#include "m0_playlist_repair_runtime.h"
#if defined(VOXONE_M0_PLAYLIST_REPAIR) && VOXONE_M0_PLAYLIST_REPAIR
#include "m0_playlist_repair_request.h"
#endif
#line 1
#include "m0_storage_diagnostics.h"
#include "m0_hil_readonly.h"
#include "options.h"
#include "system_operation_state.h"
#include "update_progress.h"
#include "update_restart_coordinator.h"
#include "system_restart.h"
#include "update_runtime_guard.h"
#include "ota_boot_runtime.h"
#include "web_update_state.h"
#include "bt_update_progress.h"
#include "source_manager.h"
#include "bt_link.h"
#include "bt_name_contract.h"
#include "../hardware/hardware_descriptor.h"
#include "../hardware/runtime_hardware_web.h"
#if defined(CONFIG_IDF_TARGET_ESP32S3) && VOXONE_HAS_BT && \
    VOXONE_PIN_MAP_COMPLETE && VOXONE_BT_FW_UPDATE_ENABLED
#define VOXONE_BT_UPDATE_UPLOAD 1
#include "bt_manager.h"
#else
#define VOXONE_BT_UPDATE_UPLOAD 0
#endif
#include "web_status_view.h"
#include "bt_audio_input.h"
#include "Arduino.h"
#include <SPIFFS.h>
#include <Update.h>
#include <esp_ota_ops.h>
#include <esp_partition.h>
#include <esp_mac.h>
#include <esp_heap_caps.h>
#include <esp_timer.h>
#include <esp_system.h>
#include <freertos/semphr.h>
#include <nvs.h>
#include <memory>
#include <new>
#include <algorithm>
#include <cerrno>
#include <climits>
#include <cstdio>
#include <cstdlib>
#include "config.h"
#include "tft_theme_support.h"
#include "audio_runtime_config.h"
#include "config_restore.h"
#include "configuration_mutation.h"
#include "first_boot_captive.h"
#include "first_boot_transaction_runtime.h"
#include "version.h"
#include "dsp_build_config.h"
#if VOXONE_INCLUDE_DSP
#include "dsp_transport_runtime.h"
#endif
#include "ap_wifi_recovery.h"
#include "ap_ui_www_binding.h"
#include "playlist_store.h"
#include "playlist_mapping.h"
#include "station_metadata.h"
#include "station_directory.h"
#include "station_directory_format.h"
#include "station_directory_routes.h"
#include "../network/dlna_client.h"
#include "netserver.h"
#include "netserver_backpressure.h"
#include "player.h"
#include "folder_playback_runtime.h"
#include "source_media_request.h"
#include "sd_card.h"
#include "serialcli.h"
#include "display.h"
#include "network.h"
#include "controls.h"
#include "commandhandler.h"
#include "volume_map.h"
#include "timekeeper.h"
#include "ui_timeout_config.h"
#include "ui_state.h"
#include "rtcsupport.h"
#include "security_api.h"
#include "security_http_adapter.h"
#if defined(VOXONE_HEAP_TRACE)
#include "diagnostics.h"
#endif
#include "websocket_command.h"
#include "display_scroll.h"
#include "web_tone_command.h"
#include "web_config_command.h"
#include "rest_config_operation.h"
#include "power_manager.h"
#include "../displays/dspcore.h"
#include "../displays/widgets/widgetsconfig.h" //BitrateFormat

#if DSP_MODEL==DSP_DUMMY
#define DUMMYDISPLAY
#endif

#ifndef MIN_MALLOC
#define MIN_MALLOC 24112
#endif
#ifndef NSQ_SEND_DELAY
  #define NSQ_SEND_DELAY       0
#endif
#ifndef NS_QUEUE_TICKS
  //#define NS_QUEUE_TICKS pdMS_TO_TICKS(2)
  #define NS_QUEUE_TICKS 0
#endif
#ifndef NS_VOLUME_INTERVAL_MS
  #define NS_VOLUME_INTERVAL_MS 75
#endif

#ifdef DEBUG_V
#define DBGVB( ... ) { char buf[200]; sprintf( buf, __VA_ARGS__ ) ; Serial.print("[DEBUG]\t"); Serial.println(buf); }
#else
#define DBGVB( ... )
#endif

//#define CORS_DEBUG //Enable CORS policy: 'Access-Control-Allow-Origin' (for testing)

NetServer netserver;
portMUX_TYPE netserverVolumeMux = portMUX_INITIALIZER_UNLOCKED;
static portMUX_TYPE netserverLoopMux = portMUX_INITIALIZER_UNLOCKED;
static bool netserverLoopActive = false;
static std::atomic<bool> updateNetworkQuiescing{false};
static std::atomic<uint32_t> webSocketSessions{0};
static bool updateNetworkShutdownStarted = false;  // MAIN-loop owner.

namespace {
constexpr UBaseType_t kScrollSettingsCommandQueueLength = 4;
constexpr UBaseType_t kToneCommandQueueLength = 4;
constexpr UBaseType_t kNetserverQueueLength = 20;
constexpr size_t kTrackedClientRequests = kNetserverQueueLength;
constexpr size_t kTrackedWebSocketClients = 8;
constexpr requestType_e kIndexSnapshotRequests[] = {
    TITLE, VOLUME, EQUALIZER, BALANCE, BITRATE, MODE, STATIONNAME, ITEM};
constexpr size_t kIndexSnapshotRequestCount =
    sizeof(kIndexSnapshotRequests) / sizeof(kIndexSnapshotRequests[0]);
constexpr uint32_t kQueueOverloadReportIntervalMs = 1000;
static_assert(WEBSTATUS < 32, "deferred request mask requires 5-bit request IDs");

portMUX_TYPE netserverBackpressureMux = portMUX_INITIALIZER_UNLOCKED;
voxone::netserver_backpressure::ClientIdSet<kTrackedWebSocketClients>
    pendingSnapshotClients;
voxone::netserver_backpressure::ClientIdSet<kTrackedWebSocketClients>
    overloadRejectedClients;
voxone::netserver_backpressure::ClientRequestSet<kTrackedClientRequests>
    pendingClientRequests;
std::atomic<uint32_t> deferredBroadcastRequests{0};
std::atomic<uint32_t> droppedNetserverRequests{0};
std::atomic<uint8_t> lastDroppedNetserverRequest{0};

struct QueuedScrollSettingsCommand {
  uint32_t sequence;
  uint32_t clientId;
  voxone::display_scroll::ScrollSettings settings;
  voxone::security::SecuritySessionBinding binding;
  bool bindingCaptured;
};

struct QueuedToneCommand {
  uint32_t restTicket;
  uint32_t sequence;
  uint32_t clientId;
  voxone::web_tone::Command tone;
  voxone::web_config::Command config;
  bool ordinaryConfig;
  voxone::security::SecuritySessionBinding binding;
  bool bindingCaptured;
};

QueueHandle_t scrollSettingsCommandQueue = nullptr;
QueueHandle_t toneCommandQueue = nullptr;
SemaphoreHandle_t configurationMutationMutex = nullptr;
// Both existing queues share admission ordering, including uint32 wraparound.
// Access only while configurationMutationMutex is held.
uint32_t configurationCommandSequence = 0;
voxone::rest_config::Store<voxone::security::SecuritySessionBinding> restConfigOperations;

voxone::netserver_backpressure::InsertResult reserveSnapshot(
    uint32_t clientId) {
  portENTER_CRITICAL(&netserverBackpressureMux);
  const auto result = pendingSnapshotClients.insert(clientId);
  portEXIT_CRITICAL(&netserverBackpressureMux);
  return result;
}

bool snapshotPending(uint32_t clientId) {
  portENTER_CRITICAL(&netserverBackpressureMux);
  const bool pending = pendingSnapshotClients.contains(clientId);
  portEXIT_CRITICAL(&netserverBackpressureMux);
  return pending;
}

void releaseSnapshot(uint32_t clientId) {
  portENTER_CRITICAL(&netserverBackpressureMux);
  pendingSnapshotClients.erase(clientId);
  portEXIT_CRITICAL(&netserverBackpressureMux);
}

voxone::netserver_backpressure::InsertResult reserveClientRequest(
    uint32_t clientId, requestType_e request) {
  portENTER_CRITICAL(&netserverBackpressureMux);
  const auto result = pendingClientRequests.insert(
      clientId, static_cast<uint8_t>(request));
  portEXIT_CRITICAL(&netserverBackpressureMux);
  return result;
}

void releaseClientRequest(uint32_t clientId, requestType_e request) {
  portENTER_CRITICAL(&netserverBackpressureMux);
  pendingClientRequests.erase(clientId, static_cast<uint8_t>(request));
  portEXIT_CRITICAL(&netserverBackpressureMux);
}

void scheduleOverloadRejection(uint32_t clientId) {
  if (clientId == 0) return;
  portENTER_CRITICAL(&netserverBackpressureMux);
  pendingSnapshotClients.erase(clientId);
  pendingClientRequests.eraseClient(clientId);
  overloadRejectedClients.insert(clientId);
  portEXIT_CRITICAL(&netserverBackpressureMux);
}

bool takeOverloadRejection(uint32_t& clientId) {
  portENTER_CRITICAL(&netserverBackpressureMux);
  const bool available = overloadRejectedClients.takeFirst(clientId);
  portEXIT_CRITICAL(&netserverBackpressureMux);
  return available;
}

void recordQueueDrop(requestType_e request) {
  lastDroppedNetserverRequest.store(static_cast<uint8_t>(request));
  droppedNetserverRequests.fetch_add(1);
}

void deferBroadcastRequest(requestType_e request) {
  deferredBroadcastRequests.fetch_or(1UL << static_cast<uint8_t>(request));
}

void clearBackpressureState() {
  portENTER_CRITICAL(&netserverBackpressureMux);
  pendingSnapshotClients.clear();
  overloadRejectedClients.clear();
  pendingClientRequests.clear();
  portEXIT_CRITICAL(&netserverBackpressureMux);
  deferredBroadcastRequests.store(0);
  droppedNetserverRequests.store(0);
  lastDroppedNetserverRequest.store(0);
}
}  // namespace

static bool parseToneValue(const char* value, int8_t& bass, int8_t& middle, int8_t& treble) {
  int8_t* fields[] = {&bass, &middle, &treble};
  const char* cursor = value;
  for (int index = 0; index < 3; ++index) {
    const char* digits = cursor;
    if (*digits == '+' || *digits == '-') ++digits;
    if (*digits < '0' || *digits > '9') return false;
    errno = 0;
    char* end = nullptr;
    const long parsed = strtol(cursor, &end, 10);
    if (errno == ERANGE || parsed < INT8_MIN || parsed > INT8_MAX) return false;
    if (index < 2 ? *end != ',' : *end != '\0') return false;
    *fields[index] = static_cast<int8_t>(parsed);
    cursor = end + 1;
  }
  return true;
}

AsyncWebServer webserver(80);
AsyncWebSocket websocket("/ws");

void handleUpload(AsyncWebServerRequest *request, String filename, size_t index, uint8_t *data, size_t len, bool final);
void handleStationsReadSnapshot(AsyncWebServerRequest *request);
void handleStationDirectorySearch(AsyncWebServerRequest *request);
void handleDlnaServers(AsyncWebServerRequest *request);
void handleDlnaSelect(AsyncWebServerRequest *request);
void handleDlnaBrowse(AsyncWebServerRequest *request);
void handleDlnaPlay(AsyncWebServerRequest *request);
void handleDlnaMode(AsyncWebServerRequest *request);
void handleSdServers(AsyncWebServerRequest *request);
void handleSdBrowse(AsyncWebServerRequest *request);
void handleSdPlay(AsyncWebServerRequest *request);
void handleSdMode(AsyncWebServerRequest *request);
void handleStationsMutation(AsyncWebServerRequest *request);
void handleStationMetadata(AsyncWebServerRequest *request);
void handleStationsExport(AsyncWebServerRequest *request);
void handleStationsImport(AsyncWebServerRequest *request);
void handleStationsImportUpload(AsyncWebServerRequest *request, String filename,
                                size_t index, uint8_t *data, size_t len, bool final);
void handleHardwareConfigRead(AsyncWebServerRequest *request);
void handleHardwareConfigSave(AsyncWebServerRequest *request);
void handleHaSettingsRead(AsyncWebServerRequest *request);
void handleHaSettingsSave(AsyncWebServerRequest *request);
void handleBtNameRead(AsyncWebServerRequest *request);
void handleBtNameSave(AsyncWebServerRequest *request);
void handleConfigOperationRead(AsyncWebServerRequest *request);
void handleDisplayThemeRead(AsyncWebServerRequest *request);
void handleDisplayThemeSave(AsyncWebServerRequest *request);
void handlePowerSettingsRead(AsyncWebServerRequest *request);
void handlePowerSettingsSave(AsyncWebServerRequest *request);
void handleConfigBackup(AsyncWebServerRequest *request);
void handleConfigRestore(AsyncWebServerRequest *request);
void handleConfigRestoreBody(AsyncWebServerRequest *request, uint8_t *data,
                             size_t len, size_t index, size_t total);
void handleTimeStatus(AsyncWebServerRequest *request);
void handleVariablesJs(AsyncWebServerRequest *request);
void handleTimeSync(AsyncWebServerRequest *request);
void handleSecurityState(AsyncWebServerRequest *request);
void handleSecuritySetup(AsyncWebServerRequest *request);
void handleSecurityLogin(AsyncWebServerRequest *request);
void handleSecurityLogout(AsyncWebServerRequest *request);
void handleSecurityManage(AsyncWebServerRequest *request);
void handleWifiScan(AsyncWebServerRequest *request);
void handleIndex(AsyncWebServerRequest * request);
void handleNotFound(AsyncWebServerRequest * request);
void onWsEvent(AsyncWebSocket *server, AsyncWebSocketClient *client, AwsEventType type, void *arg, uint8_t *data, size_t len);
static bool deviceApiAuthorized(AsyncWebServerRequest* request);

SystemRestartDeadline systemRestartDeadline;
namespace {
SystemOperationState systemOperationState;
UpdateRuntimeGuard updateRuntimeGuard;
UpdateRestartCoordinator updateRestartCoordinator;
uint32_t webBootId = 0;
SemaphoreHandle_t securityRuntimeMutex = nullptr;

class SecurityRuntimeLock {
 public:
  explicit SecurityRuntimeLock(bool required = true,
                               TickType_t wait = portMAX_DELAY)
      : locked_(!required || (securityRuntimeMutex &&
                              xSemaphoreTake(securityRuntimeMutex,
                                             wait) == pdTRUE)),
        owns_(required && locked_) {}
  ~SecurityRuntimeLock() {
    if (owns_) xSemaphoreGive(securityRuntimeMutex);
  }
  bool locked() const { return locked_; }

 private:
  bool locked_;
  bool owns_;
};

bool quiesceForUpdate() {
  const UpdateProgressSnapshot snapshot = updateProgress();
  if (!updateRuntimeGuard.needsQuiesce(snapshot)) return true;
  setUpdateActivity(snapshot.target, UpdateActivity::StoppingAudio);
  network.lostPlaying = false;
  bool audioReady = true;
#if VOXONE_HAS_BT && VOXONE_PIN_MAP_COMPLETE
  sourceManagerStopForUpdate();
#if VOXONE_BT_I2S_RX_ENABLED
  audioReady = btAudioInput.blockForUpdate();
#endif
#endif
  player.suppressSourceMediaReturn();
  player.resetQueue();
  player.sendCommand({PR_UPDATE_STOP, 0});
  return audioReady;
}

void finishFailedUpdateAudio(bool aborted = false, bool storageReady = true) {
  if (!systemOperationState.audioBlocked() || systemOperationState.restartPending() ||
      !systemOperationState.blocksRequests()) return;
  transitionUiMode(PLAYER);
  if (storageReady) systemOperationState.updateFailed();
  const UpdateProgressSnapshot snapshot = updateProgress();
  if (snapshot.target == UpdateTarget::VoxOneFirmware ||
      snapshot.target == UpdateTarget::Filesystem)
    finishUpdate(snapshot.target, aborted ? UpdatePhase::Aborted : UpdatePhase::Error,
                 aborted ? 0 : static_cast<uint16_t>(Update.getError()),
                 aborted ? "Upload disconnected" : "Web Update failed");
}

void scheduleSystemRestart(const char* source) {
  if (!systemRestartDeadline.request(millis())) return;
  systemOperationState.restartRequested();
  Serial.printf("##[%s]# restart pending\n", source);
}

bool recoverFilesystemAfterFailedUpdate(bool required) {
  if (!required)
    return webUpdateStorageReadyAfterFailure(false, false, false);
  systemOperationState.filesystemUnmounting();
  if (!SPIFFS.begin(false)) {
    Serial.println("##[ERROR]# SPIFFS remount failed after update error");
    return webUpdateStorageReadyAfterFailure(true, false, false);
  }
  Serial.println("##[UPDATE]# SPIFFS remounted after failed update");
  if (!restoreWebUpdateData()) {
    Serial.println("##[ERROR]# SPIFFS user data recovery remains pending");
    return webUpdateStorageReadyAfterFailure(true, true, false);
  }
  Serial.println("##[UPDATE]# SPIFFS user data restored after failed update");
  return webUpdateStorageReadyAfterFailure(true, true, true);
}

voxone::security::SecurityHttpDecision authorizeHttpRequest(
    AsyncWebServerRequest* request,
    voxone::security::SecuritySessionBinding* websocketBinding = nullptr);
voxone::security::SecurityAccessMethod securityAccessMethod(
    WebRequestMethodComposite method);

bool securityRecoveryLoginRequired() {
  using namespace voxone::security;
  return securityHttpRecoveryLoginRequired(
      securityHttpEnforcementEnabled(), deviceSecurityService().state(),
      config.currentWwwReady, systemOperationState.filesystemUnavailable());
}

void sendSecurityRecoveryLogin(AsyncWebServerRequest* request) {
  AsyncWebServerResponse* response = request->beginResponse_P(
      200, "text/html; charset=utf-8", security_recovery_login);
  response->addHeader("Cache-Control", "no-store, max-age=0");
  response->addHeader("X-Content-Type-Options", "nosniff");
  response->addHeader("Referrer-Policy", "no-referrer");
  request->send(response);
}

struct SecurityHttpDeniedRequest {
  voxone::security::SecurityAccessStatus status;
  uint16_t httpStatus;
};

class SecurityHttpAccessGate : public AsyncWebHandler {
 public:
  bool canHandle(AsyncWebServerRequest* request) override {
    using namespace voxone::security;
    SecuritySessionBinding binding{};
    auto decision = authorizeHttpRequest(request, &binding);
    if (decision.allowed) {
      if (decision.websocketHandshake && securityHttpEnforcementEnabled()) {
        auto* stored = static_cast<SecuritySessionBinding*>(
            std::malloc(sizeof(SecuritySessionBinding)));
        if (!stored) {
          decision = {SecurityAccessStatus::Locked, 500, false, true};
        } else {
          *stored = binding;
          request->_tempObject = stored;
          return false;
        }
      } else {
        return false;
      }
    }
    auto* denied = static_cast<SecurityHttpDeniedRequest*>(
        std::malloc(sizeof(SecurityHttpDeniedRequest)));
    if (denied) {
      denied->status = decision.status;
      denied->httpStatus = decision.httpStatus;
    }
    request->_tempObject = denied;
    return true;
  }

  void handleRequest(AsyncWebServerRequest* request) override {
    using voxone::security::SecurityAccessStatus;
    auto* denied = static_cast<SecurityHttpDeniedRequest*>(
        request->_tempObject);
    const SecurityAccessStatus status = denied
        ? denied->status : SecurityAccessStatus::Locked;
    const uint16_t httpStatus = denied ? denied->httpStatus : 500;
    std::free(denied);
    request->_tempObject = nullptr;

    const char* error = "request_rejected";
    if (status == SecurityAccessStatus::AuthenticationRequired)
      error = "authentication_required";
    else if (status == SecurityAccessStatus::MethodNotAllowed)
      error = "method_not_allowed";
    else if (status == SecurityAccessStatus::UnknownRoute)
      error = "not_found";

    char body[64];
    std::snprintf(body, sizeof(body), R"({"error":"%s"})", error);
    AsyncWebServerResponse* response = request->beginResponse(
        httpStatus, "application/json; charset=utf-8", body);
    response->addHeader("Cache-Control", "no-store, max-age=0");
    response->addHeader("X-Content-Type-Options", "nosniff");
    response->addHeader("Referrer-Policy", "no-referrer");
    request->send(response);
  }
};

class WebUpdateRequestGuard : public AsyncWebHandler {
public:
  bool canHandle(AsyncWebServerRequest* request) override {
    if (!systemOperationState.blocksRequests()) return false;
    if (request->method() == HTTP_POST && request->url() == "/update")
      return false;
    if (systemOperationState.filesystemUnavailable() &&
        securityRecoveryLoginRequired() &&
        voxone::security::securityHttpFilesystemRecoveryPassthrough(
            securityAccessMethod(request->method()), request->url().c_str()))
      return false;
    return true;
  }

  void handleRequest(AsyncWebServerRequest* request) override {
    if (request->method() == HTTP_GET && request->url() == "/" &&
        securityRecoveryLoginRequired()) {
      sendSecurityRecoveryLogin(request);
      return;
    }
    if (request->method() == HTTP_GET &&
        (request->url() == "/emergency" || request->url() == "/update.html")) {
#if defined(HTTP_USER) && defined(HTTP_PASS)
      if (network.status == CONNECTED && !request->authenticate(HTTP_USER, HTTP_PASS)) {
        request->requestAuthentication();
        return;
      }
#endif
      request->send_P(200, "text/html", emergency_form);
      return;
    }
    request->send(503, "text/plain", "Update in progress");
  }
};

struct WebUpdateFile {
  const char* path;
  const char* key;
};
constexpr WebUpdateFile kWebUpdateFiles[] = {
  {SSIDS_PATH, "wifi"},
  {PLAYLIST_PATH, "stations"},
  {INDEX_PATH, "stidx"},
  {"/data/playlist.csv", "playlist"} // Restore backups made by pre-v1 firmware.
};
constexpr char kWebUpdateNamespace[] = "voxupdate";
AsyncWebServerRequest* activeUpdateRequest = nullptr;

#if VOXONE_BT_UPDATE_UPLOAD
portMUX_TYPE btUpdateMux = portMUX_INITIALIZER_UNLOCKED;
AsyncWebServerRequest* activeBtUploadRequest = nullptr;
BtFirmwareStaging* pendingBtImage = nullptr;
BtFirmwareStaging* activeBtImage = nullptr;  // Main-loop owner until terminal sender state.
BtFirmwareSender::Progress btUpdateSnapshot{};
const char* btStartError = nullptr;
struct BtUploadSession {
  BtFirmwareStaging* image = nullptr;
  const char* error = nullptr;
  bool staged = false;
};

bool btFirmwareBusy() {
  portENTER_CRITICAL(&btUpdateMux);
  const bool busy = !BtFirmwareStaging::uploadSlotAvailable(
      activeBtUploadRequest != nullptr, pendingBtImage != nullptr, activeBtImage != nullptr);
  portEXIT_CRITICAL(&btUpdateMux);
  return busy;
}

uint8_t* allocateBtPsram(size_t length, void*) {
  return static_cast<uint8_t*>(heap_caps_malloc(length, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
}
void freeBtPsram(uint8_t* block, void*) { heap_caps_free(block); }

const char* btUploadError(BtFirmwareStaging::Error error) {
  switch (error) {
    case BtFirmwareStaging::Error::Unsupported: return "Profile does not support VoxOneBT update";
    case BtFirmwareStaging::Error::NoPsram: return "PSRAM unavailable";
    case BtFirmwareStaging::Error::InvalidSize: return "Invalid or oversized VoxOneBT image";
    case BtFirmwareStaging::Error::InsufficientPsram: return "Insufficient free PSRAM with reserve";
    case BtFirmwareStaging::Error::Allocation: return "PSRAM block allocation failed";
    case BtFirmwareStaging::Error::Offset: return "Invalid upload offset or size";
    case BtFirmwareStaging::Error::Incomplete: return "Incomplete VoxOneBT image";
    case BtFirmwareStaging::Error::ImageMagic: return "Not an ESP firmware image";
    case BtFirmwareStaging::Error::ManifestCount: return "Expected exactly one valid VoxOneBT V0 manifest";
    case BtFirmwareStaging::Error::None: return "OK";
  }
  return "Unknown staging error";
}

void handleBtUpload(AsyncWebServerRequest* request, const String& filename,
                    size_t index, uint8_t* data, size_t len, bool final) {
#if defined(HTTP_USER) && defined(HTTP_PASS)
  if (network.status == CONNECTED && !request->authenticate(HTTP_USER, HTTP_PASS)) return;
#endif
  auto* session = static_cast<BtUploadSession*>(request->_tempObject);
  if (index == 0) {
    if (session) { session->error = "Only one image per request is allowed"; return; }
    session = static_cast<BtUploadSession*>(calloc(1, sizeof(BtUploadSession)));
    if (!session) return;
    request->_tempObject = session;
    if (systemOperationState.blocksRequests() || activeUpdateRequest || btFirmwareBusy()) {
      session->error = "Another update is already running";
      return;
    }
    if (!voxone::hardware::hardwareCapabilities().supportsBtFirmwareUpdate) {
      session->error = "Profile does not support VoxOneBT update";
      return;
    }
    const BtLinkState& link = btLink.state();
    if (!link.runtimeAvailable || link.protocolVersion != 2 ||
        !BtFirmwareSender::hasCapability(link.capabilities, "FW_UPDATE") ||
        bluetoothSourceSelected()) {
      session->error = "VoxOneBT must be online with PROTO 2 and FW_UPDATE; select RADIO";
      return;
    }
    if (!request->hasParam("filesize", true)) {
      session->error = "Missing image size";
      return;
    }
    const String& sizeText = request->getParam("filesize", true)->value();
    if (sizeText.isEmpty() || sizeText.length() > 10) {
      session->error = "Invalid image size";
      return;
    }
    uint32_t expected = 0;
    for (size_t i = 0; i < sizeText.length(); ++i) {
      if (!isDigit(sizeText[i])) { session->error = "Invalid image size"; return; }
      const uint32_t digit = static_cast<uint32_t>(sizeText[i] - '0');
      if (expected > (UINT32_MAX - digit) / 10u) {
        session->error = "Invalid image size"; return;
      }
      expected = expected * 10u + digit;
    }
    if (!expected || expected > BtFirmwareStaging::MaxImageSize ||
        expected > request->contentLength()) {
      session->error = "Invalid or oversized VoxOneBT image";
      return;
    }
    if (!filename.endsWith(".bin")) { session->error = "Only .bin images are accepted"; return; }
    portENTER_CRITICAL(&btUpdateMux);
    const bool occupied = !BtFirmwareStaging::uploadSlotAvailable(
        activeBtUploadRequest != nullptr, pendingBtImage != nullptr, activeBtImage != nullptr);
    if (!occupied) activeBtUploadRequest = request;
    portEXIT_CRITICAL(&btUpdateMux);
    if (occupied) { session->error = "Another VoxOneBT update is already running"; return; }
    request->onDisconnect([request]() {
      auto* abandoned = static_cast<BtUploadSession*>(request->_tempObject);
      BtFirmwareStaging* image = nullptr;
      portENTER_CRITICAL(&btUpdateMux);
      if (activeBtUploadRequest == request) {
        activeBtUploadRequest = nullptr;
        if (abandoned) { image = abandoned->image; abandoned->image = nullptr; }
      }
      portEXIT_CRITICAL(&btUpdateMux);
      delete image;
    });
    session->image = new (std::nothrow) BtFirmwareStaging(allocateBtPsram, freeBtPsram, nullptr);
    if (!session->image) { session->error = "Could not allocate staging metadata"; return; }
    const auto error = session->image->prepare(
        expected, heap_caps_get_free_size(MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT),
        true, voxone::hardware::hardwareCapabilities().supportsPsram &&
                  ESP.getPsramSize() != 0 && psramFound());
    if (error != BtFirmwareStaging::Error::None) {
      session->error = btUploadError(error);
      delete session->image;
      session->image = nullptr;
      return;
    }
    if (heap_caps_get_free_size(MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT) <
        BtFirmwareStaging::PsramReserve) {
      session->error = "PSRAM reserve would be exhausted";
      delete session->image;
      session->image = nullptr;
      return;
    }
  }
  if (!session || session->error || !session->image) return;
  const auto written = session->image->append(index, data, len);
  if (written != BtFirmwareStaging::Error::None) {
    session->error = btUploadError(written);
    return;
  }
  if (!final) return;
  const auto checked = session->image->finalize();
  if (checked != BtFirmwareStaging::Error::None) {
    session->error = btUploadError(checked);
    return;
  }
  // Wait for the whole multipart request: a second file must still reject it.
  session->staged = true;
}

void handleBtUpdateStatus(AsyncWebServerRequest* request) {
#if defined(HTTP_USER) && defined(HTTP_PASS)
  if (network.status == CONNECTED && !request->authenticate(HTTP_USER, HTTP_PASS)) {
    request->requestAuthentication();
    return;
  }
#endif
  BtFirmwareSender::Progress snapshot;
  const char* startError;
  bool receiving, pending, active;
  portENTER_CRITICAL(&btUpdateMux);
  snapshot = btUpdateSnapshot;
  startError = btStartError;
  receiving = activeBtUploadRequest != nullptr;
  pending = pendingBtImage != nullptr;
  active = activeBtImage != nullptr;
  portEXIT_CRITICAL(&btUpdateMux);
  const char* confirmedVersion =
      snapshot.state == BtFirmwareSender::State::Success &&
              btLink.state().runtimeAvailable
          ? btLink.state().firmwareVersion
          : "";
  char payload[320];
  snprintf(payload, sizeof(payload),
      "{\"receiving\":%s,\"pending\":%s,\"active\":%s,\"state\":%u,\"phase\":%u,\"error\":%u,\"startError\":\"%s\",\"totalBytes\":%lu,\"confirmedBytes\":%lu,\"percent\":%u,\"confirmedVersion\":\"%s\"}",
      receiving ? "true" : "false", pending ? "true" : "false", active ? "true" : "false",
      static_cast<unsigned>(snapshot.state), static_cast<unsigned>(snapshot.phase),
      static_cast<unsigned>(snapshot.error), startError ? startError : "",
      static_cast<unsigned long>(snapshot.totalBytes),
      static_cast<unsigned long>(snapshot.confirmedBytes), snapshot.percent,
      confirmedVersion);
  AsyncWebServerResponse* response = request->beginResponse(200, "application/json", payload);
  response->addHeader("Cache-Control", "no-store");
  request->send(response);
}
#endif

struct WebUpdateSession {
  size_t expected;
  size_t limit;
  size_t received;
  int target;
  bool started;
  bool finished;
  bool audioBlocked;
  bool filesystemNeedsRecovery;
  const char* error;
};

bool backupWebUpdateData(const char*& error) {
  nvs_handle_t handle;
  if (nvs_open(kWebUpdateNamespace, NVS_READWRITE, &handle) != ESP_OK) {
    error = "Cannot open NVS backup";
    return false;
  }
  uint8_t pending = 0;
  if (nvs_get_u8(handle, "pending", &pending) == ESP_OK && pending) {
    // A failed attempt may retry from the already committed OLD snapshot.
    nvs_close(handle);
    return true;
  }
  if (nvs_erase_all(handle) != ESP_OK) {
    error = "Could not initialize NVS backup";
    nvs_close(handle);
    return false;
  }
  for (const auto& item : kWebUpdateFiles) {
    File file = SPIFFS.open(item.path, "r");
    if (!file) continue;
    const size_t size = file.size();
    if (size == 0 && strcmp(item.path, "/data/playlist.csv") == 0) {
      file.close();
      continue;
    }
    uint8_t* bytes = static_cast<uint8_t*>(malloc(size ? size : 1));
    if (!bytes || file.read(bytes, size) != size ||
        nvs_set_blob(handle, item.key, bytes, size) != ESP_OK) {
      free(bytes);
      file.close();
      error = "NVS backup has insufficient space or could not save data";
      nvs_erase_all(handle);
      nvs_commit(handle);
      nvs_close(handle);
      return false;
    }
    free(bytes);
    file.close();
  }
  if (nvs_set_u8(handle, "pending", 1) != ESP_OK ||
      nvs_commit(handle) != ESP_OK) {
    error = "Could not commit NVS backup";
    nvs_close(handle);
    return false;
  }
  nvs_close(handle);
  if (nvs_open(kWebUpdateNamespace, NVS_READONLY, &handle) != ESP_OK) {
    error = "Could not reopen NVS backup";
    return false;
  }
  if (nvs_get_u8(handle, "pending", &pending) != ESP_OK || pending != 1) {
    error = "Could not verify NVS backup";
    nvs_close(handle);
    return false;
  }
  nvs_close(handle);
  return true;
}
}  // namespace

bool systemRestartPending() { return systemOperationState.restartPending(); }
bool systemUpdateAudioBlocked() {
  return systemOperationState.audioBlocked() || updateLockActive();
}
void systemUpdateRadioStopped() { systemOperationState.radioStopped(); }

void requestSystemRestart() { scheduleSystemRestart("SYSTEM"); }

void serviceSystemRestart() {
  // No display, player, USB logging or web queue dependency. Also serviced
  // while setup waits for its display handoff, after HTTP is already live.
  if (systemRestartPending() && systemRestartDeadline.due(millis()))
    ESP.restart();
}


namespace {

voxone::security::SecuritySessionBinding* webSocketBinding(
    AsyncWebSocketClient* client) {
  return client ? static_cast<voxone::security::SecuritySessionBinding*>(
                      client->_tempObject)
                : nullptr;
}

enum class WebSocketAuthorization : uint8_t {
  Authorized,
  Denied,
  Busy
};

WebSocketAuthorization webSocketClientAuthorization(
    AsyncWebSocketClient* client, bool recordActivity,
    TickType_t wait = 0) {
  using namespace voxone::security;
  if (!client) return WebSocketAuthorization::Denied;
  if (!securityHttpEnforcementEnabled())
    return WebSocketAuthorization::Authorized;
  // NetServer::loop may run on an audio-owning task. Never wait behind a
  // password KDF in an HTTP callback; defer the frame/publication instead.
  SecurityRuntimeLock lock(true, wait);
  if (!lock.locked()) return WebSocketAuthorization::Busy;
  SecuritySessionBinding* binding = webSocketBinding(client);
  return binding && deviceSecuritySessionService().validateBinding(
                        *binding, millis(), recordActivity)
             ? WebSocketAuthorization::Authorized
             : WebSocketAuthorization::Denied;
}

void closeUnauthorizedWebSockets() {
  if (!voxone::security::securityHttpEnforcementEnabled()) return;
  websocket.forEachClient([](AsyncWebSocketClient* client) {
    if (client && client->status() == WS_CONNECTED &&
        webSocketClientAuthorization(client, false) ==
            WebSocketAuthorization::Denied)
      client->close(1008, "Session expired");
  });
}

bool equalSecurityBinding(
    const voxone::security::SecuritySessionBinding& left,
    const voxone::security::SecuritySessionBinding& right) {
  return left.securityGeneration == right.securityGeneration &&
         left.mode == right.mode &&
         memcmp(left.tokenHash, right.tokenHash,
                sizeof(left.tokenHash)) == 0;
}

enum class ScrollCommandQueueStatus : uint8_t {
  Queued,
  Denied,
  Busy
};

ScrollCommandQueueStatus enqueueScrollSettingsCommand(
    uint32_t clientId,
    const voxone::display_scroll::ScrollSettings& settings) {
  QueuedScrollSettingsCommand command{};
  command.clientId = clientId;
  command.settings = settings;

  WebSocketAuthorization authorization = WebSocketAuthorization::Denied;
  websocket.forEachClient([&](AsyncWebSocketClient* client) {
    if (!client || client->id() != clientId ||
        client->status() != WS_CONNECTED)
      return;
    if (!voxone::security::securityHttpEnforcementEnabled()) {
      authorization = WebSocketAuthorization::Authorized;
      return;
    }
    SecurityRuntimeLock lock(true, 0);
    if (!lock.locked()) {
      authorization = WebSocketAuthorization::Busy;
      return;
    }
    const auto* binding = webSocketBinding(client);
    if (!binding ||
        !voxone::security::deviceSecuritySessionService().validateBinding(
            *binding, millis(), false))
      return;
    command.binding = *binding;
    command.bindingCaptured = true;
    authorization = WebSocketAuthorization::Authorized;
  });
  if (authorization == WebSocketAuthorization::Denied)
    return ScrollCommandQueueStatus::Denied;
  if (authorization == WebSocketAuthorization::Busy)
    return ScrollCommandQueueStatus::Busy;

  if (!configurationMutationMutex || !scrollSettingsCommandQueue ||
      xSemaphoreTake(configurationMutationMutex, 0) != pdTRUE)
    return ScrollCommandQueueStatus::Busy;
  command.sequence = configurationCommandSequence;
  const bool queued =
      xQueueSend(scrollSettingsCommandQueue, &command, 0) == pdTRUE;
  if (queued) ++configurationCommandSequence;
  xSemaphoreGive(configurationMutationMutex);
  return queued ? ScrollCommandQueueStatus::Queued
                : ScrollCommandQueueStatus::Busy;
}

WebSocketAuthorization queuedScrollCommandAuthorization(
    const QueuedScrollSettingsCommand& command) {
  WebSocketAuthorization authorization = WebSocketAuthorization::Denied;
  websocket.forEachClient([&](AsyncWebSocketClient* client) {
    if (!client || client->id() != command.clientId ||
        client->status() != WS_CONNECTED)
      return;
    if (!voxone::security::securityHttpEnforcementEnabled()) {
      authorization = WebSocketAuthorization::Authorized;
      return;
    }
    SecurityRuntimeLock lock(true, 0);
    if (!lock.locked()) {
      authorization = WebSocketAuthorization::Busy;
      return;
    }
    const auto* binding = webSocketBinding(client);
    if (!command.bindingCaptured || !binding ||
        !equalSecurityBinding(command.binding, *binding))
      return;
    if (voxone::security::deviceSecuritySessionService().validateBinding(
            *binding, millis(), false))
      authorization = WebSocketAuthorization::Authorized;
  });
  return authorization;
}

enum class ToneCommandQueueStatus : uint8_t {
  Queued,
  Denied,
  Busy
};

ToneCommandQueueStatus enqueueToneCommand(
    uint32_t clientId, const voxone::web_tone::Command& tone,
    const voxone::web_config::Command* configCommand = nullptr) {
  if (!configCommand && !voxone::web_tone::valid(tone))
    return ToneCommandQueueStatus::Denied;

  QueuedToneCommand command{};
  command.clientId = clientId;
  command.tone = tone;
  command.ordinaryConfig = configCommand != nullptr;
  if (configCommand) command.config = *configCommand;

  WebSocketAuthorization authorization = WebSocketAuthorization::Denied;
  websocket.forEachClient([&](AsyncWebSocketClient* client) {
    if (!client || client->id() != clientId ||
        client->status() != WS_CONNECTED)
      return;
    if (!voxone::security::securityHttpEnforcementEnabled()) {
      authorization = WebSocketAuthorization::Authorized;
      return;
    }
    SecurityRuntimeLock lock(true, 0);
    if (!lock.locked()) {
      authorization = WebSocketAuthorization::Busy;
      return;
    }
    const auto* binding = webSocketBinding(client);
    if (!binding ||
        !voxone::security::deviceSecuritySessionService().validateBinding(
            *binding, millis(), false))
      return;
    command.binding = *binding;
    command.bindingCaptured = true;
    authorization = WebSocketAuthorization::Authorized;
  });
  if (authorization == WebSocketAuthorization::Denied)
    return ToneCommandQueueStatus::Denied;
  if (authorization == WebSocketAuthorization::Busy)
    return ToneCommandQueueStatus::Busy;

  if (!configurationMutationMutex || !toneCommandQueue ||
      xSemaphoreTake(configurationMutationMutex, 0) != pdTRUE)
    return ToneCommandQueueStatus::Busy;
  command.sequence = configurationCommandSequence;
  const bool queued = xQueueSend(toneCommandQueue, &command, 0) == pdTRUE;
  if (queued) ++configurationCommandSequence;
  xSemaphoreGive(configurationMutationMutex);
  return queued ? ToneCommandQueueStatus::Queued
                : ToneCommandQueueStatus::Busy;
}

WebSocketAuthorization queuedToneCommandAuthorization(
    const QueuedToneCommand& command) {
  WebSocketAuthorization authorization = WebSocketAuthorization::Denied;
  websocket.forEachClient([&](AsyncWebSocketClient* client) {
    if (!client || client->id() != command.clientId ||
        client->status() != WS_CONNECTED)
      return;
    if (!voxone::security::securityHttpEnforcementEnabled()) {
      authorization = WebSocketAuthorization::Authorized;
      return;
    }
    SecurityRuntimeLock lock(true, 0);
    if (!lock.locked()) {
      authorization = WebSocketAuthorization::Busy;
      return;
    }
    const auto* binding = webSocketBinding(client);
    if (!command.bindingCaptured || !binding ||
        !equalSecurityBinding(command.binding, *binding))
      return;
    if (voxone::security::deviceSecuritySessionService().validateBinding(
            *binding, millis(), false))
      authorization = WebSocketAuthorization::Authorized;
  });
  return authorization;
}

void sendScrollSettingsResult(
    uint32_t clientId,
    voxone::display_scroll::ScrollSettingsApplyStatus status,
    bool coreActive = false) {
  const voxone::display_scroll::ScrollSettingsApplyResult result{
      status, false, false, false, coreActive};
  char response[224];
  if (voxone::display_scroll::formatScrollSettingsResultJson(
          response, sizeof(response), result))
    securityWebSocketText(clientId, response);
}

void sendConfigResult(uint32_t clientId, const char* name, const char* status,
                      bool persisted = false) {
  // name/status are bounded, internal identifiers, never arbitrary user text.
  char response[192];
  snprintf(response, sizeof(response),
           "{\"configResult\":{\"command\":\"%s\",\"status\":\"%s\","
           "\"persisted\":%s,\"runtimeMayDiffer\":%s}}", name, status,
           persisted ? "true" : "false",
           strcmp(status, "apply_or_storage_failed") == 0 ? "true" : "false");
  if (!securityWebSocketText(clientId, response))
    scheduleOverloadRejection(clientId);
}

}  // namespace

bool securityWebSocketText(uint32_t clientId, const char* message) {
  if (!message) return false;
  bool sent = false;
  websocket.forEachClient([clientId, message, &sent](
                              AsyncWebSocketClient* client) {
    if (!client || client->id() != clientId ||
        client->status() != WS_CONNECTED)
      return;
    const WebSocketAuthorization authorization =
        webSocketClientAuthorization(client, false);
    if (authorization == WebSocketAuthorization::Denied) {
      client->close(1008, "Session expired");
      return;
    }
    if (authorization == WebSocketAuthorization::Busy) return;
    client->text(message);
    sent = true;
  });
  return sent;
}

void securityWebSocketTextAll(const char* message) {
  if (!message) return;
  if (!voxone::security::securityHttpEnforcementEnabled()) {
    websocket.textAll(message);
    return;
  }
  websocket.forEachClient([message](AsyncWebSocketClient* client) {
    if (!client || client->status() != WS_CONNECTED) return;
    const WebSocketAuthorization authorization =
        webSocketClientAuthorization(client, false);
    if (authorization == WebSocketAuthorization::Denied) {
      client->close(1008, "Session expired");
      return;
    }
    if (authorization == WebSocketAuthorization::Busy) return;
    client->text(message);
  });
}

bool restoreWebUpdateData() {
  nvs_handle_t handle;
  if (nvs_open(kWebUpdateNamespace, NVS_READWRITE, &handle) != ESP_OK) return false;
  uint8_t pending = 0;
  if (nvs_get_u8(handle, "pending", &pending) != ESP_OK || pending != 1) {
    nvs_close(handle);
    return true;
  }
  Serial.println("##[BOOT]# Restoring Web Update data from NVS");
  for (const auto& item : kWebUpdateFiles) {
    size_t size = 0;
    esp_err_t result = nvs_get_blob(handle, item.key, nullptr, &size);
    if (result == ESP_ERR_NVS_NOT_FOUND) continue;
    uint8_t* bytes = static_cast<uint8_t*>(malloc(size ? size : 1));
    if (result != ESP_OK || !bytes ||
        nvs_get_blob(handle, item.key, bytes, &size) != ESP_OK) {
      free(bytes);
      Serial.printf("##[ERROR]# Web Update restore failed: %s (NVS read)\n", item.path);
      nvs_close(handle);
      return false;
    }
    File file = SPIFFS.open(item.path, "w");
    const bool written = file && file.write(bytes, size) == size;
    file.close();
    free(bytes);
    if (!written) {
      Serial.printf("##[ERROR]# Web Update restore failed: %s (SPIFFS write)\n", item.path);
      nvs_close(handle);
      return false;
    }
    Serial.printf("##[BOOT]# Restored %s (%u B)\n", item.path, static_cast<unsigned>(size));
  }
  const bool cleared = nvs_erase_all(handle) == ESP_OK && nvs_commit(handle) == ESP_OK;
  nvs_close(handle);
  if (!cleared) Serial.println("##[ERROR]# Web Update backup cleanup failed");
  return cleared;
}

namespace {
const char* webUpdateValidationError(WebUpdateValidation validation,
                                     WebUpdateImageKind kind) {
  switch (validation) {
    case WebUpdateValidation::Ok: return nullptr;
    case WebUpdateValidation::Empty: return "Image size is zero";
    case WebUpdateValidation::HeaderTooShort: return "Image header is too short";
    case WebUpdateValidation::BadImage:
      return kind == WebUpdateImageKind::Firmware
          ? "Invalid ESP32 firmware image header"
          : "Invalid SPIFFS image header";
    case WebUpdateValidation::Oversized: return "Image exceeds update partition";
    case WebUpdateValidation::FilesystemSizeMismatch:
      return "SPIFFS image must exactly match the partition size";
    case WebUpdateValidation::DeclaredSizeExceedsRequest:
      return "Declared image size exceeds upload size";
  }
  return "Invalid update image";
}

void cleanupFailedWebUpdate(AsyncWebServerRequest* request, bool aborted) {
  auto* session = static_cast<WebUpdateSession*>(request->_tempObject);
  if (activeUpdateRequest != request) return;
  const WebUpdateFailurePolicy policy = webUpdateFailurePolicy(
      session && session->started,
      session && session->filesystemNeedsRecovery);
  if (policy.abortSession) Update.abort();
  activeUpdateRequest = nullptr;
  const bool storageReady = recoverFilesystemAfterFailedUpdate(
      policy.recoverFilesystem);
  if (session && session->audioBlocked)
    finishFailedUpdateAudio(aborted, storageReady);
}

void releaseWebUpdateSession(AsyncWebServerRequest* request) {
  free(request->_tempObject);
  request->_tempObject = nullptr;
}
}  // namespace

bool NetServer::begin(bool quiet) {
  Serial.printf("##[BOOT]# NetServer::begin called: status=%d started=%s caller=%s\n",
                static_cast<int>(network.status), _started ? "yes" : "no",
                quiet ? "searchWiFi" : "setup");
  if (!netServerShouldInitialize(_started)) return true;
  if (webBootId == 0) {
    webBootId = esp_random();
    if (webBootId == 0) webBootId = 1;
  }
  if (!securityRuntimeMutex) securityRuntimeMutex = xSemaphoreCreateMutex();
  if (!securityRuntimeMutex) {
    Serial.println("##[ERROR]# security runtime mutex unavailable");
    return false;
  }
  if (!configurationMutationMutex)
    configurationMutationMutex = xSemaphoreCreateMutex();
  if (!scrollSettingsCommandQueue)
    scrollSettingsCommandQueue = xQueueCreate(
        kScrollSettingsCommandQueueLength,
        sizeof(QueuedScrollSettingsCommand));
  if (!toneCommandQueue)
    toneCommandQueue = xQueueCreate(
        kToneCommandQueueLength, sizeof(QueuedToneCommand));
  if (!configurationMutationMutex || !scrollSettingsCommandQueue ||
      !toneCommandQueue) {
    Serial.println("##[ERROR]# configuration command queue unavailable");
    return false;
  }
  if(!quiet) Serial.print("##[BOOT]#\tnetserver.begin\t");
  playerBufMax = static_cast<uint32_t>(
      voxone::audio_runtime::currentInputBufferPlan().inputBytes);
  _volumeUpdatePending = false;
  _lastVolumeUpdate = millis() - NS_VOLUME_INTERVAL_MS;
  _lastQueueOverloadReport = millis() - kQueueOverloadReportIntervalMs;
  _snapshotActive = false;
  _snapshotClientId = 0;
  _snapshotIndex = 0;
  clearBackpressureState();
  nsQueue = xQueueCreate(kNetserverQueueLength, sizeof(nsRequestParams_t));
  if (!nsQueue) {
    Serial.println("##[ERROR]# netserver queue unavailable");
    return false;
  }
#if VOXONE_INCLUDE_DSP
  if (!voxone::dsp::beginDspTransport()) {
    Serial.println("[DSP] transport queue unavailable");
    return false;
  }
#endif

  // Must precede static handlers: their canHandle() opens files in SPIFFS.
  // The access gate must be first: AsyncWebServer attaches a handler after
  // parsing headers but before parsing a body or dispatching upload chunks.
  // A denied multipart request is therefore pinned to the rejecting handler
  // and can never reach flash/SPIFFS/config upload callbacks.
  webserver.addHandler(new SecurityHttpAccessGate());
  webserver.addHandler(new WebUpdateRequestGuard());
  webserver.on("/", HTTP_ANY, handleIndex);
  webserver.on("/variables.js", HTTP_GET, handleVariablesJs);
  webserver.on("/api/stations/export", HTTP_GET, handleStationsExport);
  webserver.on("/api/stations/import", HTTP_POST, handleStationsImport,
               handleStationsImportUpload);
  webserver.on(stationDirectory::kStationsSnapshotRoute, HTTP_GET, handleStationsReadSnapshot);
  webserver.on(stationDirectory::kDirectorySearchRoute, HTTP_GET, handleStationDirectorySearch);
  if (voxone::hardware::hardwareCapabilities().supportsDlna) {
    webserver.on(voxone::dlna::kServersRoute, HTTP_GET, handleDlnaServers);
    webserver.on(voxone::dlna::kSelectRoute, HTTP_POST, handleDlnaSelect);
    webserver.on(voxone::dlna::kBrowseRoute, HTTP_GET, handleDlnaBrowse);
    webserver.on(voxone::dlna::kPlayRoute, HTTP_POST, handleDlnaPlay);
    webserver.on("/api/dlna/mode", HTTP_GET, handleDlnaMode);
    webserver.on("/api/dlna/mode", HTTP_POST, handleDlnaMode);
  }
  if (voxone::hardware::hardwareCapabilities().supportsSdCard) {
    webserver.on("/api/sd/servers", HTTP_GET, handleSdServers);
    webserver.on("/api/sd/browse", HTTP_GET, handleSdBrowse);
    webserver.on("/api/sd/play", HTTP_POST, handleSdPlay);
    webserver.on("/api/sd/mode", HTTP_GET, handleSdMode);
    webserver.on("/api/sd/mode", HTTP_POST, handleSdMode);
  }
  webserver.on("/api/stations/add", HTTP_POST, handleStationsMutation);
  webserver.on("/api/stations/edit", HTTP_POST, handleStationsMutation);
  webserver.on("/api/stations/delete", HTTP_POST, handleStationsMutation);
  webserver.on("/api/stations/reorder", HTTP_POST, handleStationsMutation);
  webserver.on("/api/stations/metadata", HTTP_POST, handleStationMetadata);
  webserver.on("/api/hardware", HTTP_GET, handleHardwareConfigRead);
  webserver.on("/api/hardware", HTTP_POST, handleHardwareConfigSave);
  webserver.on("/api/ha", HTTP_GET, handleHaSettingsRead);
  webserver.on("/api/ha", HTTP_POST, handleHaSettingsSave);
  webserver.on("/api/bt/name", HTTP_GET, handleBtNameRead);
  webserver.on("/api/bt/name", HTTP_POST, handleBtNameSave);
  webserver.on("/api/config/operation", HTTP_GET, handleConfigOperationRead);
  webserver.on("/api/display/theme", HTTP_GET, handleDisplayThemeRead);
  webserver.on("/api/display/theme", HTTP_POST, handleDisplayThemeSave);
  webserver.on("/api/power", HTTP_GET, handlePowerSettingsRead);
  webserver.on("/api/power", HTTP_POST, handlePowerSettingsSave);
  webserver.on(voxone::config_backup_web::kBackupRoute, HTTP_GET,
               handleConfigBackup);
  webserver.on(voxone::config_backup_web::kRestoreRoute, HTTP_POST,
               handleConfigRestore,
               [](AsyncWebServerRequest*, String, size_t, uint8_t*, size_t, bool) {},
               handleConfigRestoreBody);
  webserver.on("/api/time", HTTP_GET, handleTimeStatus);
  webserver.on("/api/time/sync", HTTP_POST, handleTimeSync);
  webserver.on(voxone::security::kSecurityStateRoute, HTTP_GET,
               handleSecurityState);
  webserver.on(voxone::security::kSecuritySetupRoute, HTTP_POST,
               handleSecuritySetup);
  webserver.on(voxone::security::kSecurityLoginRoute, HTTP_POST,
               handleSecurityLogin);
  webserver.on(voxone::security::kSecurityLogoutRoute, HTTP_POST,
               handleSecurityLogout);
  webserver.on(voxone::security::kSecurityManageRoute, HTTP_POST,
               handleSecurityManage);
  webserver.on("/api/wifi/scan", HTTP_GET, handleWifiScan);
#if defined(VOXONE_M0_STORAGE_DIAGNOSTICS) && VOXONE_M0_STORAGE_DIAGNOSTICS
  webserver.on(voxone::storage_diag::kRoute, HTTP_GET,
      [](AsyncWebServerRequest* request) {
    // AccessGate already validated the exact route, method, Host and Origin.
    // Never perform storage I/O or take SECURITY/configuration locks here.
    constexpr size_t capacity = voxone::storage_diag::kJsonCapacity;
    auto* body = static_cast<char*>(std::malloc(capacity));
    if (!body) {
      request->send(503, "application/json", "{\"error\":\"diagnostic_memory\"}");
      return;
    }
    const auto report = voxone::storage_diag::snapshot();
    bool formatted = voxone::storage_diag::formatJson(report, body, capacity,
        webBootId, voxone::first_boot_transaction::deviceFirstBootTransactionBlocked());
#if defined(VOXONE_M0_HIL_READONLY) && VOXONE_M0_HIL_READONLY
    formatted = formatted && voxone::storage_diag::formatHilJson(body,capacity);
#endif
#if defined(VOXONE_M0_PLAYLIST_REPAIR) && VOXONE_M0_PLAYLIST_REPAIR
    formatted = formatted && voxone::m0_repair::appendJson(body,capacity);
#endif
#line 1277
    auto* response = request->beginResponse(formatted ? 200 : 500,
        "application/json; charset=utf-8", formatted ? body : "{\"error\":\"diagnostic_format\"}");
    std::free(body);
    response->addHeader("Cache-Control", "no-store, max-age=0");
    response->addHeader("X-Content-Type-Options", "nosniff");
    response->addHeader("Referrer-Policy", "no-referrer");
    request->send(response);
  });
#endif
#if defined(VOXONE_M0_PLAYLIST_REPAIR) && VOXONE_M0_PLAYLIST_REPAIR
  voxone::m0_repair::startWorker();
  webserver.on(voxone::m0_repair::route, HTTP_POST, [](AsyncWebServerRequest* request) {
    char boot[9];std::snprintf(boot,sizeof(boot),"%08lx",static_cast<unsigned long>(webBootId));
    const bool ok=request->header("X-M0-Boot")==boot &&
        voxone::m0_repair::queue(request->header("X-M0-Approval").c_str(),
          request->header("X-M0-Dump-SHA256").c_str(),request->header("X-M0-Confirm").c_str());
    request->send(ok?202:403,"application/json",ok?"{\"repair\":\"queued\"}":"{\"error\":\"repair_not_authorized\"}");
#line 1284
  });
#endif
#line 1286
  webserver.on("/api/ready", HTTP_GET, [](AsyncWebServerRequest* request) {
    voxone::ota::reportHttpApiProbe();
    char ota[448];
    char www[768];
    if (!voxone::ota::formatBootHealthJson(ota, sizeof(ota)))
      std::snprintf(ota, sizeof(ota),
                    "{\"health\":\"diagnostic_error\"}");
    if (!voxone::www_integrity::formatJson(config.wwwAssetIntegrity, www,
                                            sizeof(www)))
      std::snprintf(www, sizeof(www),
                    "{\"status\":\"READ_ERROR\","
                    "\"integrity\":\"failed\","
                    "\"contract\":\"unverifiable\"}");
    AsyncResponseStream* response =
        request->beginResponseStream("application/json; charset=utf-8");
    response->addHeader("Cache-Control", "no-store, max-age=0");
    response->printf(
        "{\"ready\":%s,\"bootId\":\"%08lx\",\"ota\":%s,"
        "\"www\":%s}",
        voxone::ota::bootHealthReady() ? "true" : "false",
        static_cast<unsigned long>(webBootId), ota, www);
    request->send(response);
  });
#if VOXONE_BT_UPDATE_UPLOAD
  webserver.on("/api/bt/update", HTTP_GET, handleBtUpdateStatus);
#endif
  // Browsers may request the legacy icon path even when HTML declares the SVG icon.
  webserver.on("/favicon.ico", HTTP_GET, [](AsyncWebServerRequest* request) {
    request->redirect("/sprite.svg");
  });
#if VOXONE_INCLUDE_DSP
  webserver.on("/api/dsp/state", HTTP_GET, voxone::dsp::handleDspState);
#endif
  webserver.onNotFound(handleNotFound);
  webserver.onFileUpload(handleUpload);

  // Preview HTML must revalidate after a SPIFFS update; legacy WWW keeps its cache policy.
  webserver.serveStatic("/voxone.html", SPIFFS, "/www/voxone.html").setCacheControl("no-cache, max-age=0, must-revalidate");
  webserver.serveStatic("/", SPIFFS, "/www/").setCacheControl("max-age=31536000");
#ifdef CORS_DEBUG
  DefaultHeaders::Instance().addHeader(F("Access-Control-Allow-Origin"), F("*"));
  DefaultHeaders::Instance().addHeader(F("Access-Control-Allow-Headers"), F("content-type"));
#endif
  webserver.begin();
  websocket.onEvent(onWsEvent);
  if (voxone::security::securityHttpEnforcementEnabled())
    websocket.setSubprotocolPolicy(
        voxone::security::kSecurityWebSocketProtocol, true);
  webserver.addHandler(&websocket);
  _started = true;
  if(!quiet) Serial.println("done");
  return true;
}

size_t NetServer::chunkedHtmlPageCallback(uint8_t* buffer, size_t maxLen, size_t index){
  if (systemOperationState.blocksRequests()) {
    display.unlock();
    return 0;
  }
  File requiredfile = SPIFFS.open(netserver.chunkedPathBuffer, "r");
  if (!requiredfile) {
    display.unlock();
    return 0;
  }
  const size_t filesize = requiredfile.size();
  if (!buffer || maxLen == 0 || index >= filesize) {
    requiredfile.close();
    display.unlock();
    return 0;
  }
  const size_t needread = filesize - index;
  #ifdef MAX_PL_READ_BYTES
    if(maxLen>MAX_PL_READ_BYTES) maxLen=MAX_PL_READ_BYTES;
  #endif
  const size_t canread = (needread > maxLen) ? maxLen : needread;
  DBGVB("[%s] seek to %d in %s and read %d bytes with maxLen=%d", __func__, index, netserver.chunkedPathBuffer, canread, maxLen);
  if (!requiredfile.seek(index, SeekSet)) {
    requiredfile.close();
    display.unlock();
    return 0;
  }
  const size_t bytesRead = requiredfile.read(buffer, canread);
  requiredfile.close();
  if (bytesRead == 0) display.unlock();
  return bytesRead;
}

void NetServer::chunkedHtmlPage(const String& contentType, AsyncWebServerRequest *request, const char * path) {
  memset(chunkedPathBuffer, 0, sizeof(chunkedPathBuffer));
  strlcpy(chunkedPathBuffer, path, sizeof(chunkedPathBuffer)-1);
  AsyncWebServerResponse *response;
  display.lock();
  response = request->beginChunkedResponse(contentType, chunkedHtmlPageCallback);
  response->addHeader("Cache-Control","max-age=31536000");
  request->send(response);
}

#ifndef DSP_NOT_FLIPPED
  #define DSP_CAN_FLIPPED true
#else
  #define DSP_CAN_FLIPPED false
#endif

const char *getFormat(BitrateFormat _format) {
  switch (_format) {
    case BF_MP3:  return "MP3";
    case BF_AAC:  return "AAC";
    case BF_FLAC: return "FLAC";
    case BF_OGG:  return "OGG";
    case BF_WAV:  return "WAV";
    default:      return "bitrate";
  }
}

static bool appendJsonEscaped(char *output, size_t capacity, size_t &used, const char *value, bool truncateForWs = false) {
  const size_t valueLength = strlen(value);
  for (size_t i = 0; i < valueLength;) {
    const unsigned char ch = static_cast<unsigned char>(value[i]);
    char encoded[7];
    size_t count = 1;
    size_t consumed = 1;
    if (ch == '"' || ch == '\\') {
      encoded[0] = '\\';
      encoded[1] = static_cast<char>(ch);
      count = 2;
    } else if (ch < 0x20) {
      snprintf(encoded, sizeof(encoded), "\\u%04x", ch);
      count = 6;
    } else if (ch >= 0x80) {
      const size_t utf8Length = ch >= 0xF0 ? (ch <= 0xF4 ? 4 : 0) :
                                ch >= 0xE0 ? 3 : ch >= 0xC2 ? 2 : 0;
      bool valid = utf8Length != 0 && i + utf8Length <= valueLength;
      for (size_t j = 1; valid && j < utf8Length; ++j) {
        valid = (static_cast<unsigned char>(value[i + j]) & 0xC0) == 0x80;
      }
      if (valid) {
        count = consumed = utf8Length;
        memcpy(encoded, value + i, count);
      } else {
        encoded[0] = '?';
      }
    } else {
      encoded[0] = static_cast<char>(ch);
    }
    if (used + count + (truncateForWs ? 5 : 1) > capacity) {
      if (truncateForWs) break;
      return false;
    }
    memcpy(output + used, encoded, count);
    used += count;
    i += consumed;
  }
  output[used] = '\0';
  return true;
}

static size_t jsonEscapedSize(const char* value) {
  size_t size = 0;
  for (const unsigned char* p = reinterpret_cast<const unsigned char*>(value); *p; ++p)
    size += *p < 0x20 ? 6 : (*p == '"' || *p == '\\' ? 2 : 1);
  return size;
}

static void formatWsTextPayload(char *output, size_t capacity, const char *id, const char *value) {
  const int prefix = snprintf(output, capacity,
      "{\"payload\":[{\"id\":\"%s\", \"value\":\"", id);
  if (prefix < 0 || static_cast<size_t>(prefix) >= capacity) {
    output[0] = '\0';
    return;
  }
  size_t used = static_cast<size_t>(prefix);
  if (!appendJsonEscaped(output, capacity, used, value, true) || used + 5 > capacity) {
    output[0] = '\0';
    return;
  }
  memcpy(output + used, "\"}]}", 5);
}

static bool appendWebStatusLiteral(char* output, size_t capacity,
                                   size_t& used, const char* literal) {
  const size_t length = strlen(literal);
  if (used + length >= capacity) return false;
  memcpy(output + used, literal, length);
  used += length;
  output[used] = '\0';
  return true;
}

static bool appendWebStatusText(char* output, size_t capacity, size_t& used,
                                const char* key, const char* value) {
  if (!appendWebStatusLiteral(output, capacity, used, key)) return false;
  // A bounded field keeps unusual control-heavy metadata from exhausting wsBuf.
  const size_t fieldEnd = std::min(capacity, used + 240);
  if (!appendJsonEscaped(output, fieldEnd, used, value, true)) return false;
  return appendWebStatusLiteral(output, capacity, used, "\"");
}

static bool formatNetworkInfo(
    char* output, size_t capacity, size_t& used,
    const voxone::config_runtime::Snapshot& runtime) {
  const String activeSsid = network.status == CONNECTED ? WiFi.SSID() : String();
  if (!appendWebStatusLiteral(output, capacity, used, "{\"hostname\":\"") ||
      !appendJsonEscaped(output, capacity, used, runtime.mdnsName, true) ||
      !appendWebStatusLiteral(output, capacity, used, "\",\"activeSsid\":\"") ||
      !appendJsonEscaped(output, capacity, used, activeSsid.c_str(), true) ||
      !appendWebStatusLiteral(output, capacity, used, "\",\"profiles\":[")) return false;

  const uint8_t profileCount = std::min<uint8_t>(config.ssidsCount, 5);
  for (uint8_t index = 0; index < profileCount; ++index) {
    if (index && !appendWebStatusLiteral(output, capacity, used, ",")) return false;
    if (!appendWebStatusLiteral(output, capacity, used, "{\"ssid\":\"") ||
        !appendJsonEscaped(output, capacity, used, config.ssids[index].ssid, true)) return false;
    char profileFields[80];
    const int length = snprintf(profileFields, sizeof(profileFields),
        "\",\"passwordSet\":%s,\"order\":%u}",
        config.ssids[index].password[0] ? "true" : "false",
        static_cast<unsigned>(index + 1));
    if (length <= 0 || static_cast<size_t>(length) >= sizeof(profileFields) ||
        !appendWebStatusLiteral(output, capacity, used, profileFields)) return false;
  }
  return appendWebStatusLiteral(output, capacity, used, "]}");
}

static void formatWebStatus(char* output, size_t capacity) {
  const MuteOutputSnapshot volume = player.outputSnapshot();
  const auto runtime = config.runtimeSnapshot();
  char radioMetadata[BUFLEN + 1]{};
  stationMetaDisplay(config.station.title,
                     config.station.metadataMode == STATION_META_SWAP,
                     radioMetadata, sizeof(radioMetadata));
  const StationMetadataParts radioParts = parseStationMetadata(
      config.station.title, config.station.metadataMode == STATION_META_SWAP);
  char radioArtist[BUFLEN + 1]{};
  char radioTitle[BUFLEN + 1]{};
  if (radioParts.split) {
    stationMetaCopy(radioArtist, sizeof(radioArtist), radioParts.artist, radioParts.artistLength);
    stationMetaCopy(radioTitle, sizeof(radioTitle), radioParts.title, radioParts.titleLength);
  }
  DisplaySourceView sourceView{};
  SourceWebSnapshot source{};
  sourceManagerWebSnapshot(source);
  sourceView.kind = source.kind;
  sourceView.connected = source.connected;
  sourceView.playback = source.playback;
  sourceView.sampleRate = source.sampleRate;
  sourceView.btName = source.btName;
  sourceView.peerName = source.peerName;
  sourceView.artist = source.artist;
  sourceView.title = source.title;
  bool btOnline = false;
  bool btPhoneConnected = false;
  unsigned btProtocol = 0;
  const char* btFirmware = "";
  const char* btName = "";
  const char* btCapabilities = "";
  const char* btControlResult = "";
  unsigned long btControlRequest = 0;
  bool btControlPending = false;
#if VOXONE_HAS_BT && VOXONE_PIN_MAP_COMPLETE
  const BtLinkState& link = btLink.state();
  btOnline = link.runtimeAvailable;
  btPhoneConnected = link.connected;
  if (btOnline) {
    btProtocol = link.protocolVersion;
    btFirmware = link.firmwareVersion;
    btName = link.btName;
    btCapabilities = link.capabilities;
    btControlResult = link.controlResult;
    btControlRequest = link.controlRequest;
    btControlPending = link.controlPending;
  }
#endif
  const AudioPcmTelemetry pcm = player.pcmTelemetry();
  const WebStatusView status = selectWebStatusView(
      sourceView, config.station.name, radioMetadata, radioArtist, radioTitle,
      getFormat(config.configFmt), config.station.bitrate,
      player.decodedSampleRate(), decodedAudioCodecName(pcm.codec),
      pcm.bitrate / 1000U,
      pcm.sampleRate, pcm.framesWritten, pcm.bytesWritten);
  char selectedFile[voxone::folder_sequence::kIdentityBytes]{};
  if (sourceView.kind == DisplaySourceKind::Dlna)
    voxone::folder_playback::selectedFile(SourceId::Dlna, selectedFile,
                                          sizeof(selectedFile));
  else if (sourceView.kind == DisplaySourceKind::Local)
    voxone::folder_playback::selectedFile(SourceId::Local, selectedFile,
                                          sizeof(selectedFile));
  const uint8_t sourceMask = sourceManagerSourceMask();
  char availableSources[80];
  const int availableLength = snprintf(
      availableSources, sizeof(availableSources),
      "\"radio\"%s%s%s%s",
      sourceIncluded(sourceMask, SourceId::Bluetooth) ? ",\"bt\"" : "",
      sourceIncluded(sourceMask, SourceId::HomeAssistant) ? ",\"ha\"" : "",
      sourceIncluded(sourceMask, SourceId::Dlna) ? ",\"dlna\"" : "",
      sourceIncluded(sourceMask, SourceId::Local) ? ",\"local\"" : "");
  if (availableLength < 0 ||
      static_cast<size_t>(availableLength) >= sizeof(availableSources)) {
    output[0] = '\0';
    return;
  }
  size_t used = 0;
  output[0] = '\0';
  if (!appendWebStatusLiteral(output, capacity, used, "{\"webStatus\":{") ||
      !appendWebStatusText(output, capacity, used, "\"source\":\"", status.source) ||
      !appendWebStatusText(output, capacity, used, ",\"activeSource\":\"", status.activeSource) ||
      !appendWebStatusText(output, capacity, used, ",\"name\":\"", status.name) ||
      !appendWebStatusText(output, capacity, used, ",\"metadata\":\"", status.metadata) ||
      !appendWebStatusText(output, capacity, used, ",\"artist\":\"", status.artist) ||
      !appendWebStatusText(output, capacity, used, ",\"title\":\"", status.title) ||
      !appendWebStatusText(output, capacity, used, ",\"codec\":\"", status.codec) ||
      !appendWebStatusText(output, capacity, used, ",\"playback\":\"", status.playback) ||
      !appendWebStatusText(output, capacity, used, ",\"transport\":\"", status.transport) ||
      !appendWebStatusText(output, capacity, used, ",\"selectedFile\":\"", selectedFile) ||
      !appendWebStatusLiteral(output, capacity, used, ",\"btModule\":{\"firmware\":\"") ||
      !appendWebStatusText(output, capacity, used, "", btFirmware) ||
      !appendWebStatusText(output, capacity, used, ",\"name\":\"", btName) ||
      !appendWebStatusText(output, capacity, used, ",\"capabilities\":\"", btCapabilities)) {
    output[0] = '\0';
    return;
  }
  const int tail = snprintf(output + used, capacity - used,
      ",\"online\":%s,\"protocol\":%u,\"controlRequest\":%lu,\"controlPending\":%s,\"controlResult\":\"%s\"},\"bitrate\":%u,\"sampleRate\":%lu,\"pcmFrames\":%lu,\"pcmBytes\":%lu,\"btConnected\":%s,\"availableSources\":[%s],\"volume100\":%u,\"muted\":%s,\"lineOutEnabled\":%s,\"lineOutVolume\":%u}}",
      btOnline ? "true" : "false", btProtocol, btControlRequest,
      btControlPending ? "true" : "false", btControlResult,
      status.bitrate, static_cast<unsigned long>(status.sampleRate),
      static_cast<unsigned long>(status.pcmFrames),
      static_cast<unsigned long>(status.pcmBytes),
      btPhoneConnected ? "true" : "false",
      availableSources,
      volume.userVolume, volume.muted ? "true" : "false",
      runtime.lineOutEnabled ? "true" : "false", runtime.lineOutVolume);
  if (tail < 0 || static_cast<size_t>(tail) >= capacity - used) output[0] = '\0';
}

static void stationsError(AsyncWebServerRequest* request, int code, const char* error);

void handleStationsReadSnapshot(AsyncWebServerRequest *request) {
  PlaylistGuard guard;
  std::vector<PlaylistRow> rows;
  String revision;
  if (!guard || !playlistStore.snapshot(rows, revision)) {
    Serial.printf("##[ERROR]# stations GET failed: %s\n",
                  guard ? "snapshot" : "lock");
    AsyncWebServerResponse* error = request->beginResponse(
        500, "application/json; charset=utf-8", "{\"error\":\"playlist_read_failed\"}");
    error->addHeader("Cache-Control", "no-store");
    request->send(error);
    return;
  }
  const uint16_t selected = config.lastStation();
  const uint16_t current = selected <= rows.size() ? selected : 0;
  size_t capacity = 80 + rows.size() * 128;
  for (const PlaylistRow& row : rows)
    capacity += jsonEscapedSize(row.name.c_str()) + jsonEscapedSize(row.url.c_str());
  String body;
  if (capacity > ESP.getFreeHeap() / 2 || !body.reserve(capacity)) {
    Serial.printf("##[ERROR]# stations GET response allocation failed: need=%u heap=%u\n",
                  static_cast<unsigned>(capacity), static_cast<unsigned>(ESP.getFreeHeap()));
    AsyncWebServerResponse* error = request->beginResponse(
        500, "application/json; charset=utf-8", "{\"error\":\"playlist_read_failed\"}");
    error->addHeader("Cache-Control", "no-store");
    request->send(error);
    return;
  }
  char fragment[160];
  int written = snprintf(fragment, sizeof(fragment),
      "{\"revision\":\"%s\",\"current\":%u,\"count\":%u,\"stations\":[",
      revision.c_str(), static_cast<unsigned>(current),
      static_cast<unsigned>(rows.size()));
  if (written <= 0 || static_cast<size_t>(written) >= sizeof(fragment)) {
    stationsError(request, 500, "playlist_response_failed");
    return;
  }
  body = fragment;
  char encoded[BUFLEN * 6 + 1];
  for (size_t i = 0; i < rows.size(); ++i) {
    char id[17];
    stationFormatId(rows[i].id, id);
    written = snprintf(fragment, sizeof(fragment),
        "%s{\"number\":%u,\"id\":\"%s\",\"name\":\"",
        i ? "," : "", static_cast<unsigned>(i + 1), id);
    if (written <= 0 || static_cast<size_t>(written) >= sizeof(fragment)) {
      stationsError(request, 500, "playlist_response_failed");
      return;
    }
    body += fragment;
    size_t used = 0;
    if (!appendJsonEscaped(encoded, sizeof(encoded), used, rows[i].name.c_str())) {
      stationsError(request, 500, "playlist_response_failed");
      return;
    }
    body += encoded;
    body += "\",\"url\":\"";
    used = 0;
    if (!appendJsonEscaped(encoded, sizeof(encoded), used, rows[i].url.c_str())) {
      stationsError(request, 500, "playlist_response_failed");
      return;
    }
    body += encoded;
    written = snprintf(fragment, sizeof(fragment),
        "\",\"ovol\":%d,\"metadataMode\":\"%s\",\"swapArtistTitle\":%s}",
        rows[i].ovol,
        rows[i].metadataMode == STATION_META_SWAP ? "swap" : "normal",
        rows[i].metadataMode == STATION_META_SWAP ? "true" : "false");
    if (written <= 0 || static_cast<size_t>(written) >= sizeof(fragment)) {
      stationsError(request, 500, "playlist_response_failed");
      return;
    }
    body += fragment;
  }
  body += "]}";
  AsyncWebServerResponse* response = request->beginResponse(
      200, "application/json; charset=utf-8", body);
  response->addHeader("Cache-Control", "no-store");
  request->send(response);
}

static void stationsReply(AsyncWebServerRequest* request, int code, const String& body) {
  AsyncWebServerResponse* response = request->beginResponse(
      code, "application/json; charset=utf-8", body);
  response->addHeader("Cache-Control", "no-store");
  request->send(response);
}

static bool formatHaSettingsJson(char* output, size_t capacity,
                                 const char* name, bool saved) {
  if (!output || !capacity || !name) return false;
  size_t used = 0;
  const char* prefix = saved ? "{\"ok\":true,\"name\":\"" : "{\"name\":\"";
  const size_t prefixLength = strlen(prefix);
  if (prefixLength >= capacity) return false;
  memcpy(output, prefix, prefixLength);
  used = prefixLength;
  if (!appendJsonEscaped(output, capacity, used, name)) return false;
  const int written = snprintf(
      output + used, capacity - used,
      "\",\"maximumBytes\":%u}",
      static_cast<unsigned>(voxone::ha_name::kMaximumBytes));
  return written > 0 && static_cast<size_t>(written) < capacity - used;
}

void handleStationDirectorySearch(AsyncWebServerRequest* request) {
  const stationDirectory::SearchRequest kind = stationDirectory::classifySearchRequest(
      request->hasParam("job"), request->hasParam("q"));
  if (kind == stationDirectory::SearchRequest::POLL) {
    const String& jobText = request->getParam("job")->value();
    char* end = nullptr;
    const unsigned long parsed = strtoul(jobText.c_str(), &end, 10);
    if (!jobText.length() || !end || *end || !parsed || parsed > UINT32_MAX) {
      stationsReply(request, 400, R"({"error":"bad_job"})");
      return;
    }
    int status = 0;
    String body;
    bool ready = false;
    if (!stationDirectoryPoll(static_cast<uint32_t>(parsed), status, body, ready)) {
      stationsReply(request, 404, R"({"error":"job_not_found"})");
      return;
    }
    stationsReply(request, status, body);
    return;
  }
  if (kind == stationDirectory::SearchRequest::MISSING_QUERY) {
    stationsReply(request, 400, R"({"error":"missing_query"})");
    return;
  }
  const String& query = request->getParam("q")->value();
  static const String defaultCountry("PL");
  const String& country = request->hasParam("country")
                              ? request->getParam("country")->value()
                              : defaultCountry;
  unsigned limit = stationDirectory::kDefaultLimit;
  if (request->hasParam("limit")) {
    const String& limitText = request->getParam("limit")->value();
    char* end = nullptr;
    const unsigned long parsed = strtoul(limitText.c_str(), &end, 10);
    if (!limitText.length() || !end || *end || parsed > UINT_MAX) {
      stationsReply(request, 400, R"({"error":"bad_limit"})");
      return;
    }
    limit = static_cast<unsigned>(parsed);
  }
  if (!stationDirectory::validQuery(query.c_str()) ||
      !stationDirectory::validCountry(country.c_str()) ||
      !stationDirectory::validLimit(limit)) {
    stationsReply(request, 400, R"({"error":"bad_search_parameter"})");
    return;
  }
  uint32_t job = 0;
  const DirectoryStartResult result = stationDirectoryStart(query, country, limit, job);
  if (result == DirectoryStartResult::BUSY) {
    stationsReply(request, 429, R"({"error":"directory_busy"})");
  } else if (result == DirectoryStartResult::OFFLINE) {
    stationsReply(request, 503, R"({"error":"offline"})");
  } else if (result == DirectoryStartResult::NO_MEMORY) {
    stationsReply(request, 503, R"({"error":"insufficient_memory"})");
  } else {
    Serial.printf("##[DIRECTORY]# search q=%s country=%s limit=%u\n",
                  query.c_str(), country.c_str(), limit);
    stationsReply(request, 202,
                  String(R"({"status":"pending","job":)") + job + "}");
  }
}

void handleDlnaServers(AsyncWebServerRequest* request) {
  if (request->hasParam("job")) {
    const String& jobText = request->getParam("job")->value();
    char* end = nullptr;
    const unsigned long parsed = strtoul(jobText.c_str(), &end, 10);
    if (!jobText.length() || !end || *end || !parsed || parsed > UINT32_MAX) {
      stationsReply(request, 400, R"({"error":"bad_job"})");
      return;
    }
    int status = 0;
    String body;
    bool ready = false;
    if (!voxone::dlna::pollServerDiscovery(static_cast<uint32_t>(parsed),
                                           status, body, ready)) {
      stationsReply(request, 404, R"({"error":"job_not_found"})");
      return;
    }
    stationsReply(request, status, body);
    return;
  }

  uint32_t job = 0;
  const voxone::dlna::StartResult result =
      voxone::dlna::startServerDiscovery(job);
  switch (result) {
    case voxone::dlna::StartResult::Busy:
      stationsReply(request, 429, R"({"error":"dlna_busy"})");
      break;
    case voxone::dlna::StartResult::Offline:
      stationsReply(request, 503, R"({"error":"offline"})");
      break;
    case voxone::dlna::StartResult::NoMemory:
      stationsReply(request, 503, R"({"error":"insufficient_memory"})");
      break;
    case voxone::dlna::StartResult::Started:
      Serial.printf("##[DLNA]# discovery job=%lu\n",
                    static_cast<unsigned long>(job));
      stationsReply(request, 202,
                    String(R"({"status":"pending","job":)") + job +
                        R"(,"poll":"/api/dlna/servers?job=)" + job +
                        R"("})");
      break;
  }
}

void handleDlnaSelect(AsyncWebServerRequest* request) {
  const bool hasIndex = request->hasParam("index", true);
  const bool hasIp = request->hasParam("ip", true);
  if (hasIndex == hasIp) {
    stationsReply(request, 400, R"({"error":"provide_index_or_ip"})");
    return;
  }
  int index = -1;
  const char* ip = nullptr;
  if (hasIndex) {
    const String& value = request->getParam("index", true)->value();
    char* end = nullptr;
    const long parsed = strtol(value.c_str(), &end, 10);
    if (!value.length() || !end || *end || parsed < 0 ||
        parsed >= static_cast<long>(voxone::dlna::kMaxDlnaServers)) {
      stationsReply(request, 400, R"({"error":"bad_server_index"})");
      return;
    }
    index = static_cast<int>(parsed);
  } else {
    const String& value = request->getParam("ip", true)->value();
    if (!value.length() ||
        value.length() >= sizeof(voxone::dlna::DlnaServerInfo::ip)) {
      stationsReply(request, 400, R"({"error":"bad_server_ip"})");
      return;
    }
    ip = value.c_str();
  }
  String body;
  switch (voxone::dlna::selectServer(index, ip, body)) {
    case voxone::dlna::SelectResult::Selected:
      if (sourceManagerActiveSource() == SourceId::Dlna)
        player.sendCommand({PR_STOP, 0});
      stationsReply(request, 200, body);
      break;
    case voxone::dlna::SelectResult::Invalid:
      stationsReply(request, 400, R"({"error":"bad_server_selector"})");
      break;
    case voxone::dlna::SelectResult::NotFound:
      stationsReply(request, 404, R"({"error":"server_not_found"})");
      break;
    case voxone::dlna::SelectResult::NoMemory:
      stationsReply(request, 503, R"({"error":"insufficient_memory"})");
      break;
    case voxone::dlna::SelectResult::StorageError:
      stationsReply(request, 500, R"({"error":"server_preference_save_failed"})");
      break;
  }
}

void handleDlnaBrowse(AsyncWebServerRequest* request) {
  if (request->hasParam("job")) {
    const String& jobText = request->getParam("job")->value();
    char* end = nullptr;
    const unsigned long parsed = strtoul(jobText.c_str(), &end, 10);
    if (!jobText.length() || !end || *end || !parsed || parsed > UINT32_MAX) {
      stationsReply(request, 400, R"({"error":"bad_job"})");
      return;
    }
    int status = 0;
    String body;
    bool ready = false;
    if (!voxone::dlna::pollBrowse(static_cast<uint32_t>(parsed), status,
                                 body, ready)) {
      stationsReply(request, 404, R"({"error":"job_not_found"})");
      return;
    }
    stationsReply(request, status, body);
    return;
  }

  static const String rootObject("0");
  const String& parent = request->hasParam("parent")
                             ? request->getParam("parent")->value()
                             : rootObject;
  if (!voxone::dlna::validObjectId(parent.c_str())) {
    stationsReply(request, 400, R"({"error":"bad_parent"})");
    return;
  }
  uint32_t startingIndex = 0;
  uint32_t requestedCount = voxone::dlna::kMaxBrowseItems;
  for (const char* key : {"start", "count"}) {
    if (!request->hasParam(key)) continue;
    const String& raw = request->getParam(key)->value();
    char* end = nullptr;
    const unsigned long parsed = strtoul(raw.c_str(), &end, 10);
    if (!raw.length() || raw[0] < '0' || raw[0] > '9' ||
        !end || *end || parsed > UINT32_MAX ||
        (key[0] == 'c' && (parsed == 0 ||
                           parsed > voxone::dlna::kMaxBrowseItems))) {
      stationsReply(request, 400, R"({"error":"bad_page"})");
      return;
    }
    if (key[0] == 's') startingIndex = static_cast<uint32_t>(parsed);
    else requestedCount = static_cast<uint32_t>(parsed);
  }
  uint32_t job = 0;
  const voxone::dlna::StartResult result =
      voxone::dlna::startBrowse(parent.c_str(), job, startingIndex,
                               requestedCount);
  switch (result) {
    case voxone::dlna::StartResult::Busy:
      stationsReply(request, 429, R"({"error":"dlna_busy"})");
      break;
    case voxone::dlna::StartResult::Offline:
      stationsReply(request, 503, R"({"error":"offline"})");
      break;
    case voxone::dlna::StartResult::NoMemory:
      stationsReply(request, 503, R"({"error":"insufficient_memory"})");
      break;
    case voxone::dlna::StartResult::Started:
      Serial.printf("##[DLNA]# browse parent=%s job=%lu\n", parent.c_str(),
                    static_cast<unsigned long>(job));
      stationsReply(request, 202,
                    String(R"({"status":"pending","job":)") + job +
                        R"(,"poll":"/api/dlna/browse?job=)" + job +
                        R"("})");
      break;
  }
}

void handleDlnaPlay(AsyncWebServerRequest* request) {
  if (!request->hasParam("url", true)) {
    stationsReply(request, 400, R"({"error":"missing_url"})");
    return;
  }
  const String& url = request->getParam("url", true)->value();
  static const String defaultTitle("DLNA");
  const String& title = request->hasParam("title", true)
                            ? request->getParam("title", true)->value()
                            : defaultTitle;
  if (!voxone::source_media::isSafeUrl(url.c_str(), url.length()) ||
      title.length() >= voxone::source_media::kMetadataCapacity) {
    stationsReply(request, 400, R"({"error":"invalid_dlna_item"})");
    return;
  }
  uint32_t browseJob = 0;
  size_t itemIndex = 0;
  voxone::dlna::BrowseItem item{};
  if (!voxone::dlna::findBrowseItemByUrl(
          url.c_str(), browseJob, itemIndex, item) ||
      !voxone::dlna::validObjectId(item.parentId)) {
    stationsReply(request, 409, R"({"error":"catalogue_unavailable"})");
    return;
  }
  if (!voxone::folder_playback::selectDlna(
          browseJob, itemIndex, item.parentId)) {
    stationsReply(request, 409, R"({"error":"media_request_rejected"})");
    return;
  }
  stationsReply(request, 202, R"({"status":"starting","source":"dlna"})");
}

void appendSdJsonString(String& output, const char* value) {
  output += '"';
  for (const unsigned char* cursor =
           reinterpret_cast<const unsigned char*>(value ? value : "");
       *cursor; ++cursor) {
    if (*cursor == '"' || *cursor == '\\') {
      output += '\\';
      output += static_cast<char>(*cursor);
    } else if (*cursor == '\n') output += F("\\n");
    else if (*cursor == '\r') output += F("\\r");
    else if (*cursor == '\t') output += F("\\t");
    else if (*cursor >= 0x20) output += static_cast<char>(*cursor);
  }
  output += '"';
}

int sdHttpStatus(voxone::sd_card::Status status) {
  switch (status) {
    case voxone::sd_card::Status::Ok: return 200;
    case voxone::sd_card::Status::InvalidPath: return 400;
    case voxone::sd_card::Status::NotFound:
    case voxone::sd_card::Status::NotDirectory: return 404;
    case voxone::sd_card::Status::Busy: return 429;
    case voxone::sd_card::Status::Unsupported:
    case voxone::sd_card::Status::NotMounted: return 503;
  }
  return 500;
}

void handleSdServers(AsyncWebServerRequest* request) {
  const bool mounted = voxone::sd_card::ensureMounted();
  if (!mounted) {
    stationsReply(request, 503,
                  R"({"status":"error","error":"sd_not_mounted"})");
    return;
  }
  stationsReply(
      request, 200,
      R"({"status":"ok","active":0,"mounted":true,"servers":[{"index":0,"name":"Karta SD","ip":"","udn":"sd"}]})");
}

void handleSdBrowse(AsyncWebServerRequest* request) {
  static const String rootPath("/");
  const String& path = request->hasParam("path")
                           ? request->getParam("path")->value()
                           : rootPath;
  size_t startingIndex = 0;
  if (request->hasParam("start")) {
    const String& raw = request->getParam("start")->value();
    char* end = nullptr;
    const unsigned long parsed = strtoul(raw.c_str(), &end, 10);
    if (!raw.length() || raw[0] < '0' || raw[0] > '9' ||
        !end || *end) {
      stationsReply(request, 400, R"({"error":"bad_page"})");
      return;
    }
    startingIndex = static_cast<size_t>(parsed);
  }
  std::unique_ptr<voxone::sd_card::BrowseListing> listing(
      new (std::nothrow) voxone::sd_card::BrowseListing());
  if (!listing) {
    stationsReply(request, 503, R"({"error":"insufficient_memory"})");
    return;
  }
  const auto status = voxone::sd_card::browse(path.c_str(), *listing,
                                               startingIndex);
  if (status != voxone::sd_card::Status::Ok) {
    stationsReply(request, sdHttpStatus(status),
                  String("{\"error\":\"") +
                      voxone::sd_card::statusName(status) + "\"}");
    return;
  }
  if (startingIndex > listing->total) {
    stationsReply(request, 409, R"({"error":"page_out_of_range"})");
    return;
  }
  String body;
  body.reserve(320 + listing->count * 420);
  body = R"({"status":"ok","parent":)";
  appendSdJsonString(body, listing->path);
  body += R"(,"server":{"name":"Karta SD","ip":"","udn":"sd","location":"sd://","contentDirectory":"/"},"numberReturned":)";
  body += static_cast<unsigned>(listing->count);
  body += R"(,"totalMatches":)";
  body += static_cast<unsigned>(listing->total);
  body += R"(,"startingIndex":)";
  body += static_cast<unsigned>(listing->startingIndex);
  body += R"(,"nextIndex":)";
  body += static_cast<unsigned>(listing->startingIndex + listing->count);
  body += R"(,"complete":)";
  body += listing->startingIndex == 0 && !listing->truncated ? "true" : "false";
  body += R"(,"hasMore":)";
  body += listing->truncated ? "true" : "false";
  body += R"(,"truncated":)";
  body += listing->startingIndex != 0 || listing->truncated ? "true" : "false";
  body += R"(,"items":[)";
  for (size_t index = 0; index < listing->count; ++index) {
    if (index) body += ',';
    const auto& item = listing->items[index];
    body += R"({"type":")";
    body += item.folder ? "folder" : "file";
    body += R"(","id":)";
    appendSdJsonString(body, item.path);
    body += R"(,"parentId":)";
    appendSdJsonString(body, item.parent);
    body += R"(,"title":)";
    appendSdJsonString(body, item.title);
    body += R"(,"url":)";
    appendSdJsonString(body, item.playable ? item.path : "");
    body += R"(,"mime":)";
    appendSdJsonString(body, item.mime);
    body += '}';
  }
  body += "]}";
  stationsReply(request, 200, body);
}

void handleSdPlay(AsyncWebServerRequest* request) {
  if (!request->hasParam("path", true)) {
    stationsReply(request, 400, R"({"error":"missing_path"})");
    return;
  }
  const String& path = request->getParam("path", true)->value();
  const auto status = voxone::sd_card::validatePlayableFile(path.c_str());
  if (status != voxone::sd_card::Status::Ok) {
    stationsReply(request, sdHttpStatus(status),
                  String("{\"error\":\"") +
                      voxone::sd_card::statusName(status) + "\"}");
    return;
  }
  static const String defaultTitle("Karta SD");
  const String& title = request->hasParam("title", true)
                            ? request->getParam("title", true)->value()
                            : defaultTitle;
  if (title.length() >= voxone::source_media::kMetadataCapacity) {
    stationsReply(request, 400, R"({"error":"invalid_sd_title"})");
    return;
  }
  const int separator = path.lastIndexOf('/');
  if (separator < 0) {
    stationsReply(request, 400, R"({"error":"invalid_sd_path"})");
    return;
  }
  const String folder = separator == 0 ? String("/")
                                       : path.substring(0, separator);
  if (!voxone::folder_playback::selectSd(folder.c_str(), path.c_str())) {
    stationsReply(request, 409, R"({"error":"media_request_rejected"})");
    return;
  }
  stationsReply(request, 202,
                R"({"status":"starting","source":"local"})");
}

const char* mediaModeName(voxone::folder_sequence::Mode mode) {
  switch (mode) {
    case voxone::folder_sequence::Mode::RepeatOne: return "repeat_one";
    case voxone::folder_sequence::Mode::RepeatFolder: return "repeat_folder";
    case voxone::folder_sequence::Mode::ShuffleFolder: return "shuffle_folder";
  }
  return "repeat_folder";
}

void handleMediaMode(AsyncWebServerRequest* request, SourceId source) {
  if (request->method() == HTTP_POST) {
    if (!powerManager.controlCommandsAllowed()) {
      stationsReply(request, 409, R"({"error":"power_not_ready"})");
      return;
    }
    if (!request->hasParam("mode", true)) {
      stationsReply(request, 400, R"({"error":"missing_mode"})");
      return;
    }
    const String& requested = request->getParam("mode", true)->value();
    voxone::folder_sequence::Mode mode;
    if (requested == "repeat_one")
      mode = voxone::folder_sequence::Mode::RepeatOne;
    else if (requested == "repeat_folder")
      mode = voxone::folder_sequence::Mode::RepeatFolder;
    else if (requested == "shuffle_folder")
      mode = voxone::folder_sequence::Mode::ShuffleFolder;
    else {
      stationsReply(request, 400, R"({"error":"invalid_mode"})");
      return;
    }
    if (!voxone::folder_playback::setMode(source, mode)) {
      stationsReply(request, 500, R"({"error":"mode_save_failed"})");
      return;
    }
  }
  stationsReply(request, 200,
                String(R"({"mode":")") +
                    mediaModeName(voxone::folder_playback::mode(source)) +
                    R"(","saved":true})");
}

void handleDlnaMode(AsyncWebServerRequest* request) {
  handleMediaMode(request, SourceId::Dlna);
}

void handleSdMode(AsyncWebServerRequest* request) {
  handleMediaMode(request, SourceId::Local);
}
namespace {

void clearSensitive(char* value, size_t size) {
  volatile uint8_t* bytes = reinterpret_cast<volatile uint8_t*>(value);
  while (size--) *bytes++ = 0;
}

voxone::security::SecurityRequestContext securityRequestContext(
    AsyncWebServerRequest* request, const String& localAddress,
    const char* deviceHostname) {
  return {request->host().c_str(),
          request->hasHeader("Origin") ? request->header("Origin").c_str()
                                       : nullptr,
          localAddress.c_str(), deviceHostname,
          request->contentType().c_str(), request->contentLength()};
}

void securityJsonReply(AsyncWebServerRequest* request, int status,
                       const char* body, const char* cookie = nullptr,
                       const char* retryAfter = nullptr) {
  AsyncWebServerResponse* response = request->beginResponse(
      status, "application/json; charset=utf-8", body ? body : "");
  response->addHeader("Cache-Control", "no-store, max-age=0");
  response->addHeader("X-Content-Type-Options", "nosniff");
  response->addHeader("Referrer-Policy", "no-referrer");
  if (cookie) response->addHeader("Set-Cookie", cookie);
  if (retryAfter) response->addHeader("Retry-After", retryAfter);
  request->send(response);
}

void securityRequestRejected(
    AsyncWebServerRequest* request,
    voxone::security::SecurityRequestStatus status) {
  using voxone::security::SecurityRequestStatus;
  switch (status) {
    case SecurityRequestStatus::InvalidHost:
    case SecurityRequestStatus::InvalidOrigin:
      securityJsonReply(request, 403, R"({"error":"request_rejected"})");
      return;
    case SecurityRequestStatus::UnsupportedMediaType:
      securityJsonReply(request, 415,
                        R"({"error":"unsupported_media_type"})");
      return;
    case SecurityRequestStatus::BodyTooLarge:
      securityJsonReply(request, 413, R"({"error":"body_too_large"})");
      return;
    case SecurityRequestStatus::BodyRequired:
      securityJsonReply(request, 400, R"({"error":"body_required"})");
      return;
    case SecurityRequestStatus::Allowed:
      return;
  }
}

const char* postParameter(AsyncWebServerRequest* request, const char* name) {
  AsyncWebParameter* parameter = request->getParam(name, true, false);
  return parameter ? parameter->value().c_str() : nullptr;
}

String firstBootHardwareOptions(
    const voxone::hardware::RuntimeHardwareWebOption* options, size_t count,
    const char* selected) {
  String output;
  output.reserve(count * 72);
  for (size_t index = 0; index < count; ++index) {
    output += "<option value=\"";
    output += options[index].value;
    output += "\"";
    if (selected && strcmp(options[index].value, selected) == 0)
      output += " selected";
    output += ">";
    output += options[index].label;
    output += "</option>";
  }
  return output;
}

String firstBootTemplateValue(const String& name) {
  using namespace voxone::hardware;
  const auto& capabilities = hardwareCapabilities();
  const auto& config = runtimeHardwareConfig();
  RuntimeHardwareWebOption options[kRuntimeDisplayOptionCapacity]{};
  size_t count = 0;
  const char* selected = nullptr;
  if (name == "FIRST_BOOT_DISPLAY_OPTIONS") {
    count = selectableRuntimeDisplayOptions(
        currentHardware(), options, kRuntimeDisplayOptionCapacity);
    selected = runtimeDisplayWebValue(config.display);
  } else if (name == "FIRST_BOOT_INPUT_OPTIONS") {
    count = supportedRuntimeInputOptions(capabilities, options, 5);
    selected = runtimeInputWebValue(config.input);
  } else if (name == "FIRST_BOOT_AUDIO_OPTIONS") {
    if (capabilities.supportsDspMini) {
      options[0] = {"pcm5102a", "PCM5102 (Domyślny)"};
      options[1] = {"dspmini", "DSPmini (ADAU1701)"};
      count = 2;
    } else {
      count = supportedRuntimeAudioOutputOptions(capabilities, options, 5);
    }
    selected = runtimeAudioOutputWebValue(config.audio);
  } else {
    return String();
  }
  return firstBootHardwareOptions(options, count, selected);
}

bool requestSessionToken(
    AsyncWebServerRequest* request,
    char token[voxone::security::kSecuritySessionTokenBufferSize]) {
  return request->hasHeader("Cookie") &&
         voxone::security::securitySessionTokenFromCookie(
             request->header("Cookie").c_str(), token);
}

voxone::security::SecurityAccessMethod securityAccessMethod(
    WebRequestMethodComposite method) {
  using voxone::security::SecurityAccessMethod;
  if (method == HTTP_GET) return SecurityAccessMethod::Get;
  if (method == HTTP_POST) return SecurityAccessMethod::Post;
  if (method == HTTP_PUT) return SecurityAccessMethod::Put;
  if (method == HTTP_DELETE) return SecurityAccessMethod::Delete;
  if (method == HTTP_PATCH) return SecurityAccessMethod::Patch;
  if (method == HTTP_HEAD) return SecurityAccessMethod::Head;
  if (method == HTTP_OPTIONS) return SecurityAccessMethod::Options;
  return SecurityAccessMethod::Unknown;
}

voxone::security::SecurityHttpDecision authorizeHttpRequest(
    AsyncWebServerRequest* request,
    voxone::security::SecuritySessionBinding* websocketBinding) {
  using namespace voxone::security;
#if defined(VOXONE_M0_PLAYLIST_REPAIR) && VOXONE_M0_PLAYLIST_REPAIR
  if(request->url()==voxone::m0_repair::route) {
    unsigned counts[5]={};unsigned h=0;
    for(const char* key : {"Host","X-M0-Boot","X-M0-Approval","X-M0-Dump-SHA256","X-M0-Confirm"}) {
      for(size_t i=0;i<request->headers();++i)if(request->headerName(i).equalsIgnoreCase(key))++counts[h];
      ++h;
    }
    const bool allowed=voxone::m0_repair::requestAllowed(request->method()==HTTP_POST,
        request->requestedConnType()==RCT_WS,request->contentLength(),request->params(),
        request->host().c_str(),request->hasHeader("Origin"),request->hasHeader("Transfer-Encoding"),counts);
    return {allowed?SecurityAccessStatus::Allowed:SecurityAccessStatus::Locked,
            static_cast<uint16_t>(allowed?200:403),allowed,false};
  }
#endif
#line 2194
#if defined(VOXONE_M0_HIL_READONLY) && VOXONE_M0_HIL_READONLY
  if(!voxone::storage_diag::hilHttpAllowed(request->method()==HTTP_GET,
       request->requestedConnType()==RCT_WS,request->url().c_str()))
    return {SecurityAccessStatus::Locked,423,false,request->requestedConnType()==RCT_WS};
#endif
  if (voxone::first_boot_transaction::deviceFirstBootTransactionBlocked()
#if defined(VOXONE_M0_STORAGE_DIAGNOSTICS) && VOXONE_M0_STORAGE_DIAGNOSTICS
      && !voxone::storage_diag::blockedReadAllowed(request->method() == HTTP_GET,
          request->requestedConnType() == RCT_WS, request->url().c_str(),
          request->url().length())
#endif
      )
    return {SecurityAccessStatus::Locked, 503, false,
            request->requestedConnType() == RCT_WS};
  if (powerManager.standby() && request->method() != HTTP_GET &&
      !(request->method() == HTTP_POST &&
        request->url() == "/api/security/login"))
    return {SecurityAccessStatus::Locked, 423, false, false};
  SecurityAccessMethod accessMethod =
      securityAccessMethod(request->method());
  SecurityWebSocketHandshake handshake{
      request->requestedConnType() == RCT_WS, 0, 0, 0, 0, 0, 0,
      nullptr, nullptr, nullptr, nullptr, nullptr};
  for (size_t index = 0; index < request->headers(); ++index) {
    const String& name = request->headerName(index);
    const char* value = request->header(index).c_str();
    if (name.equalsIgnoreCase("Connection")) {
      if (++handshake.connectionHeaders == 1) handshake.connection = value;
    } else if (name.equalsIgnoreCase("Upgrade")) {
      if (++handshake.upgradeHeaders == 1) handshake.upgrade = value;
    } else if (name.equalsIgnoreCase("Sec-WebSocket-Version")) {
      if (++handshake.versionHeaders == 1) handshake.version = value;
    } else if (name.equalsIgnoreCase("Sec-WebSocket-Key")) {
      if (++handshake.keyHeaders == 1) handshake.key = value;
    } else if (name.equalsIgnoreCase("Sec-WebSocket-Protocol")) {
      if (++handshake.protocolHeaders == 1) handshake.protocol = value;
    } else if (name.equalsIgnoreCase("Cookie")) {
      ++handshake.cookieHeaders;
    }
  }
  const SecurityWebSocketHandshakeStatus handshakeStatus =
      securityWebSocketHandshakeStatus(accessMethod, request->url().c_str(),
                                       handshake);
  const bool websocketRequest =
      handshakeStatus == SecurityWebSocketHandshakeStatus::Valid;
  if (handshakeStatus == SecurityWebSocketHandshakeStatus::Invalid &&
      securityHttpEnforcementEnabled())
    return {SecurityAccessStatus::InvalidHandshake, 400, false, true};
  if (websocketRequest) accessMethod = SecurityAccessMethod::WebSocketHandshake;
  if (!securityHttpEnforcementEnabled()) {
    SecurityAccessRequest bypass{deviceSecurityService().state(),
                                 SecurityAccessMethod::Unknown,
                                 request->url().c_str(), false, false, false,
                                 false, false, false};
    return evaluateSecurityHttpRequest(
        bypass, securityHttpEnforcementEnabled(), websocketRequest);
  }
  SecurityRuntimeLock securityLock;
  if (!securityLock.locked())
    return {SecurityAccessStatus::Locked, 503, false, websocketRequest};

  const String localAddress = request->client()->localIP().toString();
  const auto configRuntime = config.runtimeSnapshot();
  const SecurityRequestContext context =
      securityRequestContext(request, localAddress, configRuntime.mdnsName);
  if (!securityHttpPathRepresentationAllowed(request->url().c_str(),
                                             request->url().length())) {
    return {SecurityAccessStatus::UnknownRoute, 404, false, false};
  }
  const auto presentation = network.presentationSnapshot();
  const auto webBinding = voxone::first_boot::webBindingFor(presentation);
  if (voxone::first_boot::captivePortalRedirectAllowed(
          webBinding, request->method() == HTTP_GET,
          request->url().c_str()))
    return {SecurityAccessStatus::Allowed, 200, true, false};
  size_t hostHeaders = 0;
  size_t originHeaders = 0;
  for (size_t index = 0; index < request->headers(); ++index) {
    if (request->headerName(index).equalsIgnoreCase("Host"))
      ++hostHeaders;
    else if (request->headerName(index).equalsIgnoreCase("Origin"))
      ++originHeaders;
  }
  char token[kSecuritySessionTokenBufferSize]{};
  const bool hasToken = requestSessionToken(request, token);
  bool sessionValid = false;
  if (websocketRequest && websocketBinding) {
    sessionValid = deviceSecuritySessionService().bind(
        hasToken ? token : nullptr, millis(), *websocketBinding);
  } else {
    sessionValid = hasToken &&
        deviceSecuritySessionService().validate(token, millis());
  }
  clearSensitive(token, sizeof(token));

  const bool originPresent = originHeaders != 0;
  const SecurityAccessRequest access{
      deviceSecurityService().state(), accessMethod,
      request->url().c_str(), sessionValid,
      hostHeaders == 1 && securityRequestHostAllowed(context), originPresent,
      originHeaders == 1 && securityRequestOriginAllowed(context),
      webBinding.wifiProvisioning,
      !config.currentWwwReady || systemOperationState.filesystemUnavailable()};
  const SecurityHttpDecision decision =
      evaluateSecurityHttpRequest(access, true, websocketRequest);
  if (!decision.allowed && websocketBinding)
    SecuritySessionService::clearBinding(*websocketBinding);
  return decision;
}

void securityApiResultReply(
    AsyncWebServerRequest* request,
    voxone::security::SecurityApiResult& result) {
  using namespace voxone::security;
  char cookie[128]{};
  const char* cookieHeader = nullptr;
  if (result.setSessionCookie) {
    std::snprintf(cookie, sizeof(cookie),
                  "%s=%s; Path=/; HttpOnly; SameSite=Strict; Max-Age=86400",
                  kSecuritySessionCookieName, result.sessionToken);
    cookieHeader = cookie;
  } else if (result.clearSessionCookie) {
    std::snprintf(cookie, sizeof(cookie),
                  "%s=; Path=/; HttpOnly; SameSite=Strict; Max-Age=0",
                  kSecuritySessionCookieName);
    cookieHeader = cookie;
  }

  if (result.httpStatus == 204) {
    AsyncWebServerResponse* response = request->beginResponse(204);
    response->addHeader("Cache-Control", "no-store, max-age=0");
    if (cookieHeader) response->addHeader("Set-Cookie", cookieHeader);
    request->send(response);
  } else if (result.error == SecurityApiError::None) {
    securityJsonReply(request, result.httpStatus, R"({"ok":true})",
                      cookieHeader);
  } else {
    char body[80];
    std::snprintf(body, sizeof(body), R"({"error":"%s"})",
                  securityApiErrorName(result.error));
    securityJsonReply(request, result.httpStatus, body, cookieHeader,
                      result.error == SecurityApiError::RateLimited ? "60"
                                                                    : nullptr);
    clearSensitive(body, sizeof(body));
  }
  clearSensitive(cookie, sizeof(cookie));
  clearSensitive(result.sessionToken, sizeof(result.sessionToken));
}

}  // namespace

void handleSecurityState(AsyncWebServerRequest* request) {
  using namespace voxone::security;
  const String localAddress = request->client()->localIP().toString();
  const auto configRuntime = config.runtimeSnapshot();
  const SecurityRequestStatus validation =
      validateSecurityReadRequest(securityRequestContext(request,
          localAddress, configRuntime.mdnsName));
  if (validation != SecurityRequestStatus::Allowed) {
    securityRequestRejected(request, validation);
    return;
  }
  char token[kSecuritySessionTokenBufferSize]{};
  const bool hasToken = requestSessionToken(request, token);
  SecurityApiService api(deviceSecurityService(),
                         deviceSecuritySessionService(),
                         securityHttpEnforcementMode());
  SecurityApiState state{};
  {
    SecurityRuntimeLock lock;
    if (!lock.locked()) {
      clearSensitive(token, sizeof(token));
      securityJsonReply(request, 503, R"({"error":"service_unavailable"})");
      return;
    }
    state = api.state(hasToken ? token : nullptr, millis());
  }
  char body[kSecurityStateJsonSize];
  if (!securityStateJson(state, body, sizeof(body))) {
    securityJsonReply(request, 500, R"({"error":"internal_error"})");
  } else {
    securityJsonReply(request, 200, body);
  }
  clearSensitive(token, sizeof(token));
  clearSensitive(body, sizeof(body));
}

void handleSecuritySetup(AsyncWebServerRequest* request) {
  using namespace voxone::security;
  const String localAddress = request->client()->localIP().toString();
  const auto configRuntime = config.runtimeSnapshot();
  const SecurityRequestStatus validation =
      validateSecurityFormRequest(securityRequestContext(request,
          localAddress, configRuntime.mdnsName));
  if (validation != SecurityRequestStatus::Allowed) {
    securityRequestRejected(request, validation);
    return;
  }
  SecurityApiService api(deviceSecurityService(),
                         deviceSecuritySessionService(),
                         securityHttpEnforcementMode());
  SecurityApiResult result{};
  {
    SecurityRuntimeLock lock;
    if (!lock.locked()) {
      securityJsonReply(request, 503, R"({"error":"service_unavailable"})");
      return;
    }
    result = api.setup(postParameter(request, "mode"),
                       postParameter(request, "password"));
  }
  securityApiResultReply(request, result);
}

void handleSecurityLogin(AsyncWebServerRequest* request) {
  using namespace voxone::security;
  const String localAddress = request->client()->localIP().toString();
  const auto configRuntime = config.runtimeSnapshot();
  const SecurityRequestStatus validation =
      validateSecurityFormRequest(securityRequestContext(request,
          localAddress, configRuntime.mdnsName));
  if (validation != SecurityRequestStatus::Allowed) {
    securityRequestRejected(request, validation);
    return;
  }
  SecurityApiService api(deviceSecurityService(),
                         deviceSecuritySessionService(),
                         securityHttpEnforcementMode());
  SecurityApiResult result{};
  {
    SecurityRuntimeLock lock;
    if (!lock.locked()) {
      securityJsonReply(request, 503, R"({"error":"service_unavailable"})");
      return;
    }
    result = api.login(postParameter(request, "password"), millis());
  }
  securityApiResultReply(request, result);
}

void handleSecurityLogout(AsyncWebServerRequest* request) {
  using namespace voxone::security;
  const String localAddress = request->client()->localIP().toString();
  const auto configRuntime = config.runtimeSnapshot();
  const SecurityRequestStatus validation =
      validateSecurityActionRequest(securityRequestContext(request,
          localAddress, configRuntime.mdnsName));
  if (validation != SecurityRequestStatus::Allowed) {
    securityRequestRejected(request, validation);
    return;
  }
  char token[kSecuritySessionTokenBufferSize]{};
  const bool hasToken = requestSessionToken(request, token);
  SecurityApiService api(deviceSecurityService(),
                         deviceSecuritySessionService(),
                         securityHttpEnforcementMode());
  SecurityApiResult result{};
  {
    SecurityRuntimeLock lock;
    if (!lock.locked()) {
      clearSensitive(token, sizeof(token));
      securityJsonReply(request, 503, R"({"error":"service_unavailable"})");
      return;
    }
    result = api.logout(hasToken ? token : nullptr);
  }
  closeUnauthorizedWebSockets();
  securityApiResultReply(request, result);
  clearSensitive(token, sizeof(token));
}

void handleSecurityManage(AsyncWebServerRequest* request) {
  using namespace voxone::security;
  const String localAddress = request->client()->localIP().toString();
  const auto configRuntime = config.runtimeSnapshot();
  const SecurityRequestStatus validation =
      validateSecurityFormRequest(securityRequestContext(
          request, localAddress, configRuntime.mdnsName));
  if (validation != SecurityRequestStatus::Allowed) {
    securityRequestRejected(request, validation);
    return;
  }
  char token[kSecuritySessionTokenBufferSize]{};
  const bool hasToken = requestSessionToken(request, token);
  SecurityApiService api(deviceSecurityService(), deviceSecuritySessionService(),
                         securityHttpEnforcementMode());
  SecurityApiResult result{};
  bool closeWebSockets = false;
  {
    SecurityRuntimeLock lock;
    if (!lock.locked()) {
      clearSensitive(token, sizeof(token));
      securityJsonReply(request, 503, R"({"error":"service_unavailable"})");
      return;
    }
    result = api.manage(hasToken ? token : nullptr, postParameter(request, "mode"),
                        postParameter(request, "password"), millis());
    closeWebSockets = result.error == SecurityApiError::None;
    // Queue the authoritative HTTP result while the security transition still
    // owns the runtime lock.  The successful transition has already persisted
    // the new generation and invalidated sessions; closing their WebSockets
    // before this response was queued raced the browser's management request.
    securityApiResultReply(request, result);
  }
  if (closeWebSockets) closeUnauthorizedWebSockets();
  clearSensitive(token, sizeof(token));
}

static bool deviceApiAuthorized(AsyncWebServerRequest* request) {
#if defined(HTTP_USER) && defined(HTTP_PASS)
  if (network.status == CONNECTED && !request->authenticate(HTTP_USER, HTTP_PASS)) {
    request->requestAuthentication();
    return false;
  }
#endif
  return true;
}

namespace {
struct ConfigRestoreUploadSession {
  voxone::config_backup_web::UploadState state;
  voxone::config_restore::ProductionRestoreUpload* upload = nullptr;
  int status = 0;
  const char* error = nullptr;
};

AsyncWebServerRequest* activeConfigRestoreUpload = nullptr;
AsyncWebServerRequest* activeConfigBackupRequest = nullptr;

void finishConfigRestoreUpload(AsyncWebServerRequest* request) {
  auto* session = static_cast<ConfigRestoreUploadSession*>(request->_tempObject);
  if (session) {
    delete session->upload;
    delete session;
    request->_tempObject = nullptr;
  }
  if (activeConfigRestoreUpload == request) activeConfigRestoreUpload = nullptr;
}

void configApiReply(AsyncWebServerRequest* request, int status,
                    const String& body) {
  AsyncWebServerResponse* response = request->beginResponse(
      status, "application/json; charset=utf-8", body);
  response->addHeader("Cache-Control", voxone::config_backup_web::kCacheControl);
  request->send(response);
}
}  // namespace

void handleConfigBackup(AsyncWebServerRequest* request) {
#if defined(VOXONE_HEAP_TRACE)
  voxone::http_heap_trace::requestPoint(request, "config_backup_enter");
#endif
  if (!deviceApiAuthorized(request)) return;
#if defined(VOXONE_HEAP_TRACE)
  voxone::http_heap_trace::requestPoint(request, "config_backup_authorized");
#endif
  if (activeConfigBackupRequest && activeConfigBackupRequest != request) {
    configApiReply(request, 409, R"({"error":"backup_busy"})");
    return;
  }
  voxone::configuration_mutation::Lease mutation(
      voxone::configuration_mutation::deviceCoordinator(),
      voxone::configuration_mutation::Owner::ConfigBackup);
  if (!mutation.acquired()) {
    configApiReply(request, 409, R"({"error":"configuration_busy"})");
    return;
  }
  if (!configurationMutationMutex ||
      xSemaphoreTake(configurationMutationMutex, 0) != pdTRUE) {
    configApiReply(request, 409, R"({"error":"configuration_busy"})");
    return;
  }
#if defined(VOXONE_HEAP_TRACE)
  voxone::http_heap_trace::requestPoint(request, "config_backup_lock_acquired");
#endif
  std::shared_ptr<voxone::config_restore::ProductionBackupStream> stream =
      std::make_shared<voxone::config_restore::ProductionBackupStream>();
#if defined(VOXONE_HEAP_TRACE)
  voxone::http_heap_trace::requestPoint(request, "config_backup_stream_alloc");
#endif
  voxone::config_backup::Status status = voxone::config_backup::Status::StorageReadFailed;
  const bool prepared = stream->begin(status);
  const std::size_t preparedSize = stream->size();
  xSemaphoreGive(configurationMutationMutex);
#if defined(VOXONE_HEAP_TRACE)
  voxone::http_heap_trace::requestPoint(request, "config_backup_prepared", true,
                                        prepared ? 1 : 0, preparedSize,
                                        static_cast<size_t>(status));
#endif
  if (!prepared || !preparedSize ||
      preparedSize > voxone::config_backup_web::kMaxUploadBytes) {
    const char* stage = preparedSize > voxone::config_backup_web::kMaxUploadBytes
                            ? "BACKUP_SIZE_LIMIT"
                            : voxone::config_restore::backupStageName(stream->stage());
    Serial.printf("##[CONFIG-BACKUP]# failed stage=%s status=%s total=%u\n",
                  stage,
                  voxone::config_backup::statusName(status),
                  static_cast<unsigned>(preparedSize));
    configApiReply(request, 500, R"({"error":"backup_failed"})");
    return;
  }
  Serial.printf(
      "##[CONFIG-BACKUP]# ready total=%u wifi=%u stations=%u crc=%08lX\n",
      static_cast<unsigned>(stream->size()),
      static_cast<unsigned>(stream->wifiSize()),
      static_cast<unsigned>(stream->stationsSize()),
      static_cast<unsigned long>(stream->checksum()));
#if defined(VOXONE_HEAP_TRACE)
  voxone::http_heap_trace::requestPoint(request, "config_backup_ready", true,
                                        stream->size(), stream->wifiSize(),
                                        stream->stationsSize());
#endif
  activeConfigBackupRequest = request;
  request->onDisconnect([request]() {
    if (activeConfigBackupRequest == request) activeConfigBackupRequest = nullptr;
  });
  const std::size_t size = stream->size();
  AsyncWebServerResponse* response = request->beginResponse(
      voxone::config_backup_web::kContentType, size,
      [stream](uint8_t* output, size_t capacity, size_t index) {
        return stream->read(index, output, capacity);
      });
#if defined(VOXONE_HEAP_TRACE)
  voxone::http_heap_trace::requestPoint(request,
                                        "config_backup_response_created", true,
                                        size, response ? 1 : 0, 0);
#endif
  response->addHeader("Content-Disposition",
      "attachment; filename=\"VoxOne-" VOXONE_VERSION "-backup.vxcf\"");
  response->addHeader("Cache-Control", voxone::config_backup_web::kCacheControl);
#if defined(VOXONE_HEAP_TRACE)
  voxone::http_heap_trace::requestPoint(request,
                                        "config_backup_before_send", true,
                                        size, 0, 0);
#endif
  request->send(response);
#if defined(VOXONE_HEAP_TRACE)
  voxone::http_heap_trace::requestPoint(request, "config_backup_after_send",
                                        true, size, 0, 0);
#endif
}

void handleConfigRestoreBody(AsyncWebServerRequest* request, uint8_t* data,
                             size_t len, size_t index, size_t total) {
#if defined(HTTP_USER) && defined(HTTP_PASS)
  if (network.status == CONNECTED &&
      !request->authenticate(HTTP_USER, HTTP_PASS)) return;
#endif
  auto* session = static_cast<ConfigRestoreUploadSession*>(request->_tempObject);
  if (!session) {
    session = new (std::nothrow) ConfigRestoreUploadSession;
    if (!session) return;
    request->_tempObject = session;
    request->onDisconnect([request]() { finishConfigRestoreUpload(request); });
    if (activeConfigRestoreUpload && activeConfigRestoreUpload != request) {
      session->status = 409;
      session->error = "restore_busy";
      return;
    }
    activeConfigRestoreUpload = request;
  }
  if (session->error) return;
  const auto decision = session->state.append(index, len, total);
  if (decision == voxone::config_backup_web::UploadDecision::InvalidSize) {
    session->status = total > voxone::config_backup_web::kMaxUploadBytes ? 413 : 400;
    session->error = total > voxone::config_backup_web::kMaxUploadBytes
                         ? "backup_too_large" : "invalid_file";
    return;
  }
  if (decision == voxone::config_backup_web::UploadDecision::InvalidOffset ||
      decision == voxone::config_backup_web::UploadDecision::AlreadyComplete) {
    session->status = 400;
    session->error = "invalid_file";
    return;
  }
  if (!session->upload) {
    session->upload =
        new (std::nothrow) voxone::config_restore::ProductionRestoreUpload;
    if (!session->upload) {
      session->status = 507;
      session->error = "insufficient_memory";
      return;
    }
    const auto status = session->upload->begin(total);
    if (status != voxone::config_backup::Status::Ok) {
      const auto mapped = voxone::config_backup_web::mapRestoreResult(
          {status, false});
      session->status = mapped.httpStatus;
      session->error = mapped.error;
      return;
    }
  }
  const auto uploadStatus = session->upload->append(index, data, len);
  if (uploadStatus != voxone::config_backup::Status::Ok) {
    const auto mapped = voxone::config_backup_web::mapRestoreResult(
        {uploadStatus, false});
    session->status = mapped.httpStatus;
    session->error = mapped.error;
  }
}

void handleConfigRestore(AsyncWebServerRequest* request) {
  if (!deviceApiAuthorized(request)) {
    finishConfigRestoreUpload(request);
    return;
  }
  auto* session = static_cast<ConfigRestoreUploadSession*>(request->_tempObject);
  if (systemRestartPending()) {
    configApiReply(request, 409, R"({"error":"reboot_pending"})");
    finishConfigRestoreUpload(request);
    return;
  }
  if (!session || session->error || !session->state.complete() ||
      !session->upload || !session->upload->complete()) {
    const int status = session && session->status ? session->status : 400;
    const char* error = session && session->error ? session->error : "incomplete_upload";
    configApiReply(request, status,
                   String("{\"error\":\"") + error + "\"}");
    finishConfigRestoreUpload(request);
    return;
  }

  // Global order for operations needing both domains:
  // configuration mutation lease -> SECURITY lock -> legacy queue mutex.
  voxone::configuration_mutation::Lease mutation(
      voxone::configuration_mutation::deviceCoordinator(),
      voxone::configuration_mutation::Owner::ConfigRestore);
  if (!mutation.acquired()) {
    configApiReply(request, 409, R"({"error":"configuration_busy"})");
    finishConfigRestoreUpload(request);
    return;
  }
  SecurityRuntimeLock securityLock;
  if (!securityLock.locked()) {
    configApiReply(request, 503, R"({"error":"service_unavailable"})");
    finishConfigRestoreUpload(request);
    return;
  }
  const bool mutationLocked = configurationMutationMutex &&
      xSemaphoreTake(configurationMutationMutex, 0) == pdTRUE;
  if (!mutationLocked ||
      (scrollSettingsCommandQueue &&
       uxQueueMessagesWaiting(scrollSettingsCommandQueue) != 0) ||
      (toneCommandQueue && uxQueueMessagesWaiting(toneCommandQueue) != 0)) {
    if (mutationLocked) xSemaphoreGive(configurationMutationMutex);
    configApiReply(request, 409, R"({"error":"configuration_busy"})");
    finishConfigRestoreUpload(request);
    return;
  }

  const auto restored = session->upload->finish();
  xSemaphoreGive(configurationMutationMutex);
  finishConfigRestoreUpload(request);
  const auto result = voxone::config_backup_web::mapRestoreResult(restored);
  if (result.error) {
    configApiReply(request, result.httpStatus,
                   String("{\"error\":\"") + result.error + "\"}");
    return;
  }
  configApiReply(request, 200,
                 result.restartRequired
                     ? R"({"ok":true,"restartRequired":true})"
                     : R"({"ok":true,"restartRequired":false})");
}

bool captureRestConfigOwner(AsyncWebServerRequest* request,
                           voxone::security::SecuritySessionBinding& owner) {
  if (!deviceApiAuthorized(request)) return false;
  const auto decision = authorizeHttpRequest(request);
  if (!decision.allowed) {
    stationsReply(request, decision.httpStatus, R"({"error":"request_rejected"})");
    return false;
  }
  SecurityRuntimeLock lock(true, 0);
  if (!lock.locked()) {
    stationsReply(request, 503, R"({"error":"configuration_busy"})");
    return false;
  }
  char token[voxone::security::kSecuritySessionTokenBufferSize]{};
  const bool hasToken = requestSessionToken(request, token);
  const bool bound = voxone::security::deviceSecuritySessionService().bind(
      hasToken ? token : nullptr, millis(), owner);
  clearSensitive(token, sizeof(token));
  if (!bound) stationsReply(request, 401, R"({"error":"unauthorized"})");
  return bound;
}

void enqueueRestConfig(AsyncWebServerRequest* request, voxone::rest_config::Kind kind,
                       const char* value,
                       const voxone::hardware::RuntimeHardwareConfig* hardware = nullptr) {
  voxone::security::SecuritySessionBinding owner{};
  if (!captureRestConfigOwner(request, owner)) return;
  if (systemRestartPending() || systemOperationState.blocksRequests() ||
      updateNetworkQuiescing.load() || !toneCommandQueue ||
      !configurationMutationMutex ||
      xSemaphoreTake(configurationMutationMutex, 0) != pdTRUE) {
    stationsReply(request, 503, R"({"error":"configuration_busy"})");
    return;
  }
  char id[33];
  snprintf(id, sizeof(id), "%08lx%08lx%08lx%08lx",
           static_cast<unsigned long>(esp_random()), static_cast<unsigned long>(esp_random()),
           static_cast<unsigned long>(esp_random()), static_cast<unsigned long>(esp_random()));
  auto* operation = restConfigOperations.create(id, kind, value, owner, millis());
  QueuedToneCommand command{};
  bool queued = false;
  if (operation) {
    if (hardware) operation->hardware = *hardware; // bounded value copy, never retain request data
    command.restTicket = operation->ticket;
    command.sequence = configurationCommandSequence;
    queued = xQueueSend(toneCommandQueue, &command, 0) == pdTRUE;
    if (queued) ++configurationCommandSequence;
    else restConfigOperations.discard(operation->ticket);
  }
  xSemaphoreGive(configurationMutationMutex);
  if (!queued) {
    stationsReply(request, 503, R"({"error":"configuration_busy"})");
    return;
  }
  char body[100];
  snprintf(body, sizeof(body), "{\"id\":\"%s\",\"status\":\"pending\"}", id);
  stationsReply(request, 202, body);
}

void handleConfigOperationRead(AsyncWebServerRequest* request) {
  voxone::security::SecuritySessionBinding owner{};
  if (!captureRestConfigOwner(request, owner)) return;
  if (!request->hasParam("id") ||
      !voxone::rest_config::Store<voxone::security::SecuritySessionBinding>::validId(
          request->getParam("id")->value().c_str())) {
    stationsReply(request, 400, R"({"error":"invalid_operation"})");
    return;
  }
  if (!configurationMutationMutex ||
      xSemaphoreTake(configurationMutationMutex, 0) != pdTRUE) {
    stationsReply(request, 503, R"({"error":"configuration_busy"})");
    return;
  }
  const auto* operation = restConfigOperations.read(
      request->getParam("id")->value().c_str(), owner, millis());
  char body[320]{};
  if (operation && operation->kind == voxone::rest_config::Kind::Hardware &&
      operation->status == voxone::rest_config::Status::Saved) {
    char result[192]{};
    if (voxone::hardware::formatRuntimeHardwareWebSaveJson(
            result, sizeof(result), operation->hardware, operation->hardwareChanged))
      snprintf(body, sizeof(body), "{\"id\":\"%s\",\"status\":\"saved\",\"result\":%s}",
               operation->id, result);
  } else if (operation)
    snprintf(body, sizeof(body), "{\"id\":\"%s\",\"status\":\"%s\"}",
             operation->id, voxone::rest_config::statusName(operation->status));
  xSemaphoreGive(configurationMutationMutex);
  stationsReply(request, body[0] ? 200 : 404,
                body[0] ? body : R"({"error":"operation_not_found"})");
}

// Called only by the 01A consumer, with configurationMutationMutex held.
// Returns false only for transient contention: retain the FIFO head.
bool executeRestConfig(uint32_t ticket) {
  using namespace voxone::rest_config;
  auto* operation = restConfigOperations.find(ticket);
  if (!operation) return true;
  if (operation->status != Status::Pending) return true;
  if (uint32_t(millis() - operation->created) >= kPendingMs || systemRestartPending()) {
    restConfigOperations.finish(*operation, Status::Cancelled, millis());
    return true;
  }
  voxone::configuration_mutation::Lease mutation(
      voxone::configuration_mutation::deviceCoordinator(),
      operation->kind == Kind::HaName ? voxone::configuration_mutation::Owner::HaSettingsApi
      : operation->kind == Kind::PowerMode ? voxone::configuration_mutation::Owner::PowerSettingsApi
      : operation->kind == Kind::Hardware ? voxone::configuration_mutation::Owner::HardwareApi
                                          : voxone::configuration_mutation::Owner::DisplayThemeApi);
  if (!mutation.acquired()) return false; // tryAcquire never waits
  {
    SecurityRuntimeLock lock(true, 0);
    if (!lock.locked()) return false;
    if (!voxone::security::deviceSecuritySessionService().validateBinding(
            operation->owner, millis(), false)) {
      restConfigOperations.finish(*operation, Status::Cancelled, millis());
      return true;
    }
    // Authorization linearizes the start of execution here. Do not hold the
    // security mutex over NVS and stall the HTTP authorization gate.
  }
  bool persisted = false;
  if (operation->kind == Kind::HaName) {
    persisted = config.setHaName(operation->value);
  } else if (operation->kind == Kind::Theme) {
    TftTheme theme = THEME_DEFAULT;
    if (!voxone::tft_theme::parseApiName(operation->value, theme)) {
      restConfigOperations.finish(*operation, Status::Failed, millis());
      return true;
    }
    persisted = config.setTftTheme(theme);
  } else if (operation->kind == Kind::PowerMode) {
    PowerMode mode = MODE_SOFT_STANDBY;
    if (!voxone::power_mode::parseApiName(operation->value, mode) ||
        !voxone::power_mode::available(
            mode, voxone::hardware::powerOutputAssigned(
                      voxone::hardware::currentHardware()))) {
      restConfigOperations.finish(*operation, Status::Failed, millis());
      return true;
    }
    // Only persist the preference; do not initiate standby, relay or restart.
    persisted = config.setPowerMode(mode);
  } else if (operation->kind == Kind::Hardware) {
    // One existing CRC-protected NVS record. The hardware setter publishes
    // its RAM selection only after commit; no GPIO activation or reboot here.
    const auto saved = voxone::hardware::saveRuntimeHardwareConfig(operation->hardware);
    operation->hardwareChanged = saved == voxone::hardware::RuntimeHardwareSaveStatus::Saved;
    persisted = operation->hardwareChanged ||
        saved == voxone::hardware::RuntimeHardwareSaveStatus::Unchanged;
    restConfigOperations.finish(*operation, persisted ? Status::Saved : Status::Failed, millis());
    return true;
  } else {
    restConfigOperations.finish(*operation, Status::Failed, millis());
    return true;
  }
  restConfigOperations.finish(*operation,
      persisted ? Status::Saved : Status::AppliedNotPersisted, millis());
  return true;
}

void handleHaSettingsRead(AsyncWebServerRequest* request) {
  if (!deviceApiAuthorized(request)) return;
  const auto runtime = config.runtimeSnapshot();
  char body[160];
  if (!formatHaSettingsJson(body, sizeof(body), runtime.haName, false)) {
    stationsReply(request, 500, R"({"error":"ha_settings_unavailable"})");
    return;
  }
  stationsReply(request, 200, body);
}

void handleHaSettingsSave(AsyncWebServerRequest* request) {
  if (!deviceApiAuthorized(request)) return;
  if (systemRestartPending()) {
    stationsReply(request, 409, R"({"error":"reboot_pending"})");
    return;
  }
  voxone::configuration_mutation::Lease mutation(
      voxone::configuration_mutation::deviceCoordinator(),
      voxone::configuration_mutation::Owner::HaSettingsApi);
  if (!mutation.acquired()) {
    stationsReply(request, 409, R"({"error":"configuration_busy"})");
    return;
  }
  if (!request->hasParam("name", true)) {
    stationsReply(request, 400, R"({"error":"missing_name"})");
    return;
  }
  const String& name = request->getParam("name", true)->value();
  if (!voxone::ha_name::valid(name.c_str(), name.length())) {
    stationsReply(request, 400, R"({"error":"invalid_name"})");
    return;
  }
  enqueueRestConfig(request, voxone::rest_config::Kind::HaName, name.c_str());
}

void handleBtNameRead(AsyncWebServerRequest* request) {
  if (!deviceApiAuthorized(request)) return;
#if VOXONE_HAS_BT && VOXONE_PIN_MAP_COMPLETE
  const BtLinkState link = btLink.state();
  const BtLink::NameChange change = btLink.nameChange();
  const bool supported = sourceIncluded(sourceManagerSourceMask(),
                                        SourceId::Bluetooth);
  const bool capable = supported && link.runtimeAvailable &&
                       link.protocolVersion == 2 &&
                       strstr(link.capabilities, "NAME_SET_1") != nullptr &&
                       link.btName[0] != '\0' &&
                       link.btDefaultName[0] != '\0';
  const char* phase = change.phase == BtLink::NameChangePhase::Pending ? "pending"
      : change.phase == BtLink::NameChangePhase::Applied ? "applied"
      : change.phase == BtLink::NameChangePhase::Failed ? "failed" : "idle";
  char body[480]{};
  size_t used = 0;
  if (!appendWebStatusLiteral(body, sizeof(body), used, "{\"supported\":") ||
      !appendWebStatusLiteral(body, sizeof(body), used,
                              supported ? "true" : "false") ||
      !appendWebStatusLiteral(body, sizeof(body), used, ",\"online\":") ||
      !appendWebStatusLiteral(body, sizeof(body), used,
                              link.runtimeAvailable ? "true" : "false") ||
      !appendWebStatusLiteral(body, sizeof(body), used,
                              ",\"peerConnected\":") ||
      !appendWebStatusLiteral(body, sizeof(body), used,
                              link.connected ? "true" : "false") ||
      !appendWebStatusLiteral(body, sizeof(body), used, ",\"capable\":") ||
      !appendWebStatusLiteral(body, sizeof(body), used,
                              capable ? "true" : "false") ||
      !appendWebStatusLiteral(body, sizeof(body), used, ",\"name\":\"") ||
      !appendJsonEscaped(body, sizeof(body), used,
                         link.runtimeAvailable ? link.btName : "") ||
      !appendWebStatusLiteral(body, sizeof(body), used,
                              "\",\"defaultName\":\"") ||
      !appendJsonEscaped(body, sizeof(body), used,
                         link.runtimeAvailable ? link.btDefaultName : "") ||
      !appendWebStatusLiteral(body, sizeof(body), used,
                              "\",\"phase\":\"") ||
      !appendWebStatusLiteral(body, sizeof(body), used, phase) ||
      !appendWebStatusLiteral(body, sizeof(body), used,
                              "\",\"maximumBytes\":32}")) {
    stationsReply(request, 500, R"({"error":"bt_name_unavailable"})");
    return;
  }
  stationsReply(request, 200, body);
#else
  stationsReply(request, 200,
      R"({"supported":false,"online":false,"peerConnected":false,"capable":false,"name":"","defaultName":"","phase":"idle","maximumBytes":32})");
#endif
}

void handleBtNameSave(AsyncWebServerRequest* request) {
  if (!deviceApiAuthorized(request)) return;
#if VOXONE_HAS_BT && VOXONE_PIN_MAP_COMPLETE
  if (systemRestartPending() || btLink.firmwareUpdateInProgress()) {
    stationsReply(request, 409, R"({"error":"update_or_reboot_pending"})");
    return;
  }
  const bool reset = request->hasParam("reset", true) &&
                     request->getParam("reset", true)->value() == "1";
  if (!reset && !request->hasParam("name", true)) {
    stationsReply(request, 400, R"({"error":"missing_name"})");
    return;
  }
  const String name = reset ? String() :
      request->getParam("name", true)->value();
  if (!reset && !voxone::bt_name::valid(name.c_str(), name.length())) {
    stationsReply(request, 400, R"({"error":"invalid_name"})");
    return;
  }
  const BtLinkState link = btLink.state();
  if (link.connected) {
    stationsReply(request, 409, R"({"error":"bt_peer_connected"})");
    return;
  }
  if (!link.runtimeAvailable || link.protocolVersion != 2 ||
      strstr(link.capabilities, "NAME_SET_1") == nullptr ||
      link.btName[0] == '\0' ||
      link.btDefaultName[0] == '\0') {
    stationsReply(request, 409, R"({"error":"bt_module_unavailable_or_old"})");
    return;
  }
  if (!btLink.changeBroadcastName(name.c_str(), reset)) {
    stationsReply(request, 409, R"({"error":"bt_name_busy"})");
    return;
  }
  stationsReply(request, 202, R"({"phase":"pending"})");
#else
  stationsReply(request, 404, R"({"error":"bt_not_supported"})");
#endif
}

void handleDisplayThemeRead(AsyncWebServerRequest* request) {
  if (!deviceApiAuthorized(request)) return;
  const TftTheme theme = static_cast<TftTheme>(
      config.runtimeSnapshot().tftTheme);
  char body[96];
  snprintf(body, sizeof(body),
           "{\"supported\":%s,\"theme\":\"%s\"}",
           voxone::tft_theme::supported(
               display.active(),
               voxone::hardware::runtimeHardwareConfig().display)
               ? "true" : "false",
           voxone::tft_theme::apiName(theme));
  stationsReply(request, 200, body);
}

void handleDisplayThemeSave(AsyncWebServerRequest* request) {
  if (!deviceApiAuthorized(request)) return;
  if (systemRestartPending()) {
    stationsReply(request, 409, R"({"error":"reboot_pending"})");
    return;
  }
  voxone::configuration_mutation::Lease mutation(
      voxone::configuration_mutation::deviceCoordinator(),
      voxone::configuration_mutation::Owner::DisplayThemeApi);
  if (!mutation.acquired()) {
    stationsReply(request, 409, R"({"error":"configuration_busy"})");
    return;
  }
  if (!request->hasParam("theme", true)) {
    stationsReply(request, 400, R"({"error":"missing_theme"})");
    return;
  }
  const String& requested = request->getParam("theme", true)->value();
  TftTheme theme = THEME_DEFAULT;
  if (!voxone::tft_theme::parseApiName(requested.c_str(), theme)) {
    stationsReply(request, 400, R"({"error":"invalid_theme"})");
    return;
  }
  enqueueRestConfig(request, voxone::rest_config::Kind::Theme,
                    voxone::tft_theme::apiName(theme));
}

void handlePowerSettingsRead(AsyncWebServerRequest* request) {
  if (!deviceApiAuthorized(request)) return;
  const PowerMode mode = static_cast<PowerMode>(
      config.runtimeSnapshot().powerMode);
  const auto& hardware = voxone::hardware::currentHardware();
  const bool powerOutput = voxone::hardware::powerOutputAssigned(hardware);
  // Offer only modes with an implemented control path on this profile.
  char modes[64] = "";
  size_t modesLength = 0;
  for (const PowerMode candidate :
       {MODE_SOFT_STANDBY, MODE_HARD_POWER, MODE_MUTE_ONLY}) {
    if (!voxone::power_mode::available(candidate, powerOutput)) continue;
    const int written = snprintf(modes + modesLength,
        sizeof(modes) - modesLength, "%s\"%s\"", modesLength ? "," : "",
        voxone::power_mode::apiName(candidate));
    if (written > 0) modesLength = std::min(
        modesLength + static_cast<size_t>(written), sizeof(modes) - 1);
  }
  char body[288];
  snprintf(body, sizeof(body),
           "{\"mode\":\"%s\",\"availableModes\":[%s],\"standby\":%s,"
           "\"buttonPin\":%d,\"relayAvailable\":%s,\"btDisconnect\":\"%s\"}",
           voxone::power_mode::apiName(mode), modes,
           powerManager.standby() ? "true" : "false", hardware.power.button,
           powerOutput ? "true" : "false",
           PowerManager::btStandbyOutcomeName(powerManager.btStandbyOutcome()));
  stationsReply(request, 200, body);
}

void handlePowerSettingsSave(AsyncWebServerRequest* request) {
  if (!deviceApiAuthorized(request)) return;
  if (systemRestartPending()) {
    stationsReply(request, 409, R"({"error":"reboot_pending"})");
    return;
  }
  voxone::configuration_mutation::Lease mutation(
      voxone::configuration_mutation::deviceCoordinator(),
      voxone::configuration_mutation::Owner::PowerSettingsApi);
  if (!mutation.acquired()) {
    stationsReply(request, 409, R"({"error":"configuration_busy"})");
    return;
  }
  if (!request->hasParam("mode", true)) {
    stationsReply(request, 400, R"({"error":"missing_mode"})");
    return;
  }
  const String& requested = request->getParam("mode", true)->value();
  PowerMode mode = MODE_SOFT_STANDBY;
  if (!voxone::power_mode::parseApiName(requested.c_str(), mode)) {
    stationsReply(request, 400, R"({"error":"invalid_mode"})");
    return;
  }
  if (!voxone::power_mode::available(
          mode, voxone::hardware::powerOutputAssigned(
                    voxone::hardware::currentHardware()))) {
    stationsReply(request, 400, R"({"error":"unavailable_mode"})");
    return;
  }
  enqueueRestConfig(request, voxone::rest_config::Kind::PowerMode,
                    voxone::power_mode::apiName(mode));
}

void handleHardwareConfigRead(AsyncWebServerRequest* request) {
  if (!deviceApiAuthorized(request)) return;
  // The deferred writer runs on loopTask. Copy a coherent selection without
  // waiting for its NVS transaction or holding the mutex while formatting JSON.
  if (!configurationMutationMutex ||
      xSemaphoreTake(configurationMutationMutex, 0) != pdTRUE) {
    stationsReply(request, 503, R"({"error":"configuration_busy"})");
    return;
  }
  const auto selected = voxone::hardware::runtimeHardwareConfig();
  xSemaphoreGive(configurationMutationMutex);
  std::unique_ptr<char[]> body(new (std::nothrow)
      char[voxone::hardware::kRuntimeHardwareWebJsonCapacity]);
  if (!body) {
    stationsReply(request, 500, R"({"error":"hardware_config_unavailable"})");
    return;
  }
  if (!voxone::hardware::formatRuntimeHardwareWebJson(
          body.get(), voxone::hardware::kRuntimeHardwareWebJsonCapacity,
          voxone::hardware::currentHardware(),
          selected)) {
    stationsReply(request, 500, R"({"error":"hardware_config_unavailable"})");
    return;
  }
  stationsReply(request, 200, body.get());
}

void handleHardwareConfigSave(AsyncWebServerRequest* request) {
  if (!deviceApiAuthorized(request)) return;
  if (systemRestartPending()) {
    stationsReply(request, 409, R"({"error":"reboot_pending"})");
    return;
  }
  voxone::configuration_mutation::Lease mutation(
      voxone::configuration_mutation::deviceCoordinator(),
      voxone::configuration_mutation::Owner::HardwareApi);
  if (!mutation.acquired()) {
    stationsReply(request, 409, R"({"error":"configuration_busy"})");
    return;
  }
  if (!request->hasParam("display", true) ||
      !request->hasParam("input", true) ||
      !request->hasParam("audio", true)) {
    stationsReply(request, 400, R"({"error":"missing_field"})");
    return;
  }
  const String& display = request->getParam("display", true)->value();
  const String& input = request->getParam("input", true)->value();
  const String& audio = request->getParam("audio", true)->value();
  if (!display.length() || display.length() > 31 || !input.length() ||
      input.length() > 15 || !audio.length() || audio.length() > 15) {
    stationsReply(request, 400, R"({"error":"invalid_value"})");
    return;
  }

  const auto& current = voxone::hardware::runtimeHardwareConfig();
  voxone::hardware::RuntimeHardwareConfig requested = current;
  const auto validation = voxone::hardware::makeRuntimeHardwareWebCandidate(
      current, voxone::hardware::hardwareCapabilities(), display.c_str(),
      input.c_str(), audio.c_str(), requested);
  if (validation == voxone::hardware::RuntimeHardwareValidation::Invalid) {
    stationsReply(request, 400, R"({"error":"invalid_value"})");
    return;
  }
  if (validation == voxone::hardware::RuntimeHardwareValidation::Unsupported) {
    stationsReply(request, 422, R"({"error":"unsupported_hardware"})");
    return;
  }

  enqueueRestConfig(request, voxone::rest_config::Kind::Hardware, "", &requested);
}

static void apiError(AsyncWebServerRequest* request, int code, const char* error) {
  stationsReply(request, code, String("{\"error\":\"") + error + "\"}");
}

void handleTimeStatus(AsyncWebServerRequest* request) {
  if (!deviceApiAuthorized(request)) return;
  char systemTime[20] = "";
  char rtcTime[20] = "";
  char systemJson[24] = "null";
  char rtcJson[24] = "null";
  const time_t now = time(nullptr);
  tm localTime = {};
  if (localtime_r(&now, &localTime) && localTime.tm_year >= 120)
    strftime(systemTime, sizeof(systemTime), "%Y-%m-%d %H:%M:%S", &localTime);
  if (systemTime[0]) snprintf(systemJson, sizeof(systemJson), "\"%s\"", systemTime);
  if (config.isRTCFound() && rtc.isRunning()) {
    tm rtcLocalTime = {};
    rtc.getTime(&rtcLocalTime);
    strftime(rtcTime, sizeof(rtcTime), "%Y-%m-%d %H:%M:%S", &rtcLocalTime);
    if (rtcTime[0]) snprintf(rtcJson, sizeof(rtcJson), "\"%s\"", rtcTime);
  }
  const auto runtime = config.runtimeSnapshot();
  char body[256];
  const int length = snprintf(body, sizeof(body),
      "{\"rtcSupported\":%s,\"rtcFound\":%s,\"systemTime\":%s,\"rtcTime\":%s,"
      "\"timeSyncInterval\":%u,\"timeSyncIntervalRTC\":%u,\"syncCount\":%lu}",
      voxone::hardware::hardwareCapabilities().supportsRtc ? "true" : "false",
      config.isRTCFound() ? "true" : "false",
      systemJson, rtcJson,
      runtime.timeSyncInterval, runtime.timeSyncIntervalRtc,
      static_cast<unsigned long>(timekeeper.successfulSyncCount));
  if (length < 0 || static_cast<size_t>(length) >= sizeof(body)) {
    apiError(request, 500, "time_status_failed");
    return;
  }
  stationsReply(request, 200, body);
}

void handleTimeSync(AsyncWebServerRequest* request) {
  if (!deviceApiAuthorized(request)) return;
  if (!voxone::hardware::hardwareCapabilities().supportsRtc) {
    apiError(request, 404, "rtc_unsupported"); return;
  }
  if (network.status != CONNECTED) { apiError(request, 503, "network_unavailable"); return; }
  const uint32_t beforeSync = timekeeper.successfulSyncCount;
  network.requestTimeSync(false);
  stationsReply(request, 202, String("{\"ok\":true,\"syncCount\":") + beforeSync + "}");
}

static void stationsError(AsyncWebServerRequest* request, int code, const char* error) {
  stationsReply(request, code, String("{\"error\":\"") + error + "\"}");
}

static bool stationParam(AsyncWebServerRequest* request, const char* key, String& value);

namespace {
constexpr char kPlaylistUploadPath[] = "/data/stations.upload";
constexpr size_t kPlaylistUploadLimit = 192 * 1024;
AsyncWebServerRequest* activePlaylistUpload = nullptr;

struct PlaylistImportSession {
  File file;
  size_t bytes = 0;
  bool finished = false;
  int status = 0;
  const char* error = nullptr;
};

void finishPlaylistUpload(AsyncWebServerRequest* request) {
  PlaylistImportSession* session =
      static_cast<PlaylistImportSession*>(request->_tempObject);
  if (session) {
    session->file.close();
    delete session;
    request->_tempObject = nullptr;
  }
  if (activePlaylistUpload == request) {
    activePlaylistUpload = nullptr;
    if (SPIFFS.exists(kPlaylistUploadPath)) SPIFFS.remove(kPlaylistUploadPath);
  }
}
}  // namespace

void handleStationsExport(AsyncWebServerRequest* request) {
  PlaylistGuard guard;
  std::vector<PlaylistRow> rows;
  String revision;
  if (!guard || !playlistStore.snapshot(rows, revision)) {
    stationsError(request, 500, "playlist_read_failed");
    return;
  }
  if (!SPIFFS.exists(PLAYLIST_PATH)) {
    AsyncWebServerResponse* response = request->beginResponse(
        200, "text/tab-separated-values; charset=utf-8", kStationsHeader);
    response->addHeader("Content-Disposition", "attachment; filename=\"VoxOne-stations.tsv\"");
    response->addHeader("Cache-Control", "no-store");
    request->send(response);
    return;
  }
  File file = SPIFFS.open(PLAYLIST_PATH, "r");
  if (!file) {
    stationsError(request, 500, "playlist_read_failed");
    return;
  }
  AsyncWebServerResponse* response = request->beginResponse(
      file, "VoxOne-stations.tsv", "text/tab-separated-values; charset=utf-8", true);
  response->addHeader("Cache-Control", "no-store");
  request->send(response);
}

void handleStationsImportUpload(AsyncWebServerRequest* request, String,
                                size_t index, uint8_t* data, size_t len, bool final) {
  PlaylistImportSession* session =
      static_cast<PlaylistImportSession*>(request->_tempObject);
  if (!session) {
    session = new (std::nothrow) PlaylistImportSession;
    if (!session) return;
    request->_tempObject = session;
    request->onDisconnect([request]() { finishPlaylistUpload(request); });
    if (activePlaylistUpload && activePlaylistUpload != request) {
      session->status = 507;
      session->error = "insufficient_storage";
      return;
    }
    activePlaylistUpload = request;
    if (index != 0 || (SPIFFS.exists(kPlaylistUploadPath) &&
                       !SPIFFS.remove(kPlaylistUploadPath))) {
      session->status = 500;
      session->error = "upload_failed";
      return;
    }
    session->file = SPIFFS.open(kPlaylistUploadPath, "w");
    if (!session->file) {
      session->status = 507;
      session->error = "insufficient_storage";
      return;
    }
  }
  if (session->error) return;
  if (session->finished || index != session->bytes) {
    session->status = 400;
    session->error = "bad_upload";
    return;
  }
  if (len > kPlaylistUploadLimit - session->bytes) {
    session->status = 413;
    session->error = "playlist_too_large";
    return;
  }
  if (len && session->file.write(data, len) != len) {
    session->status = 507;
    session->error = "insufficient_storage";
    return;
  }
  session->bytes += len;
  if (final) {
    session->file.flush();
    session->file.close();
    session->finished = true;
  }
}

void handleStationsImport(AsyncWebServerRequest* request) {
  PlaylistImportSession* session =
      static_cast<PlaylistImportSession*>(request->_tempObject);
  if (!request->multipart()) {
    stationsError(request, 400, "bad_request");
    finishPlaylistUpload(request);
    return;
  }
  String clientRevision;
  if (!stationParam(request, "revision", clientRevision) ||
      clientRevision.length() != 8) {
    stationsError(request, 400, "bad_revision");
    finishPlaylistUpload(request);
    return;
  }
  clientRevision.toUpperCase();
  for (char ch : clientRevision) {
    if (!isxdigit(static_cast<unsigned char>(ch))) {
      stationsError(request, 400, "bad_revision");
      finishPlaylistUpload(request);
      return;
    }
  }
  const bool hasEmpty = request->hasParam("empty", true);
  const bool empty = hasEmpty && request->getParam("empty", true)->value() == "1";
  if (hasEmpty) {
    stationsError(request, 422, "invalid_stations");
    finishPlaylistUpload(request);
    return;
  }
  size_t fileCount = 0;
  for (size_t i = 0; i < request->params(); ++i)
    if (request->getParam(i)->isFile()) ++fileCount;

  PlaylistGuard guard;
  std::vector<PlaylistRow> rows;
  String currentRevision;
  if (!guard || !playlistStore.recover() ||
      !playlistStore.snapshot(rows, currentRevision)) {
    stationsError(request, 500, "playlist_read_failed");
    finishPlaylistUpload(request);
    return;
  }
  if (clientRevision != currentRevision) {
    stationsError(request, 409, "revision_conflict");
    finishPlaylistUpload(request);
    return;
  }
  const size_t oldCount = rows.size();
  const uint16_t oldCurrent = config.lastStation();
  if (oldCurrent > oldCount) {
    stationsError(request, 500, "invalid_playlist_state");
    finishPlaylistUpload(request);
    return;
  }
  const PlaylistRow oldActive = oldCurrent ? rows[oldCurrent - 1] : PlaylistRow{};
  if (hasEmpty && !empty) {
    stationsError(request, 400, "bad_empty");
    finishPlaylistUpload(request);
    return;
  }
  if ((!empty && fileCount == 0) || (empty && (fileCount != 0 || session))) {
    stationsError(request, 400, empty ? "bad_request" : "missing_file");
    finishPlaylistUpload(request);
    return;
  }
  if (fileCount > 1) {
    stationsError(request, 400, "bad_request");
    finishPlaylistUpload(request);
    return;
  }
  if (activePlaylistUpload && activePlaylistUpload != request) {
    stationsError(request, 507, "insufficient_storage");
    finishPlaylistUpload(request);
    return;
  }
  if (!empty) {
    if (!session) {
      stationsError(request, 500, "upload_failed");
      return;
    }
    if (session->error) {
      stationsError(request, session->status, session->error);
      finishPlaylistUpload(request);
      return;
    }
    if (!session->finished || !session->bytes) {
      stationsError(request, 400, "bad_upload");
      finishPlaylistUpload(request);
      return;
    }
    File uploaded = SPIFFS.open(kPlaylistUploadPath, "r");
    const bool intact = uploaded && uploaded.size() == session->bytes;
    uploaded.close();
    if (!intact) {
      stationsError(request, 500, "upload_failed");
      finishPlaylistUpload(request);
      return;
    }
    const PlaylistReadError readResult =
        playlistStore.readImport(kPlaylistUploadPath, rows);
    if (readResult != PlaylistReadError::OK) {
      stationsError(request, readResult == PlaylistReadError::INVALID ? 422 : 500,
                    readResult == PlaylistReadError::INVALID ?
                        "invalid_stations" : "upload_failed");
      finishPlaylistUpload(request);
      return;
    }
    // Free upload space before PlaylistStore creates its transactional copy.
    if (!SPIFFS.remove(kPlaylistUploadPath)) {
      stationsError(request, 500, "upload_failed");
      finishPlaylistUpload(request);
      return;
    }
  } else {
    if (SPIFFS.exists(kPlaylistUploadPath) &&
        !SPIFFS.remove(kPlaylistUploadPath)) {
      stationsError(request, 500, "upload_failed");
      finishPlaylistUpload(request);
      return;
    }
    rows.clear();
  }
  const uint16_t newCurrent =
      stationImportCurrent(rows, oldCurrent, oldActive.id);
  String newRevision;
  const PlaylistWriteError result =
      playlistStore.commit(rows, newCurrent, newRevision);
  if (result != PlaylistWriteError::OK) {
    if (result == PlaylistWriteError::NO_SPACE)
      stationsError(request, 507, "insufficient_storage");
    else if (result == PlaylistWriteError::INVALID)
      stationsError(request, 422, "invalid_stations");
    else
      stationsError(request, 500, "playlist_write_failed");
    finishPlaylistUpload(request);
    return;
  }
  // Publish while PlaylistGuard still orders this request with the commit.
  // Player derives STOP/reconnect/refresh from the latest committed state.
  player.requestPlaylistSync(newCurrent == 0);
  guard.release();
  finishPlaylistUpload(request);
  stationsReply(request, 200, String("{\"ok\":true,\"revision\":\"") +
      newRevision + "\",\"current\":" + String(newCurrent) +
      ",\"count\":" + String(rows.size()) + "}");
}

static bool stationNumber(const String& text, uint16_t& number) {
  if (!text.length() || text.length() > 5) return false;
  uint32_t value = 0;
  for (size_t i = 0; i < text.length(); ++i) {
    if (text[i] < '0' || text[i] > '9') return false;
    value = value * 10 + text[i] - '0';
  }
  if (value > UINT16_MAX) return false;
  number = static_cast<uint16_t>(value);
  return true;
}

static bool stationParam(AsyncWebServerRequest* request, const char* key, String& value) {
  if (!request->hasParam(key, true)) return false;
  value = request->getParam(key, true)->value();
  return true;
}

static bool stationPositionByRequestId(AsyncWebServerRequest* request,
                                       const std::vector<PlaylistRow>& rows,
                                       uint16_t& number) {
  String idText;
  uint64_t id = 0;
  if (!stationParam(request, "id", idText) || !stationParseId(idText.c_str(), id)) return false;
  return stationFindPositionById(rows, id, number);
}

void handleStationMetadata(AsyncWebServerRequest* request) {
  String revision, idText, swapText;
  uint64_t id = 0;
  if (!stationParam(request, "revision", revision) || revision.length() != 8 ||
      !stationParam(request, "id", idText) || !stationParseId(idText.c_str(), id) ||
      !stationParam(request, "swapArtistTitle", swapText) ||
      (swapText != "0" && swapText != "1")) {
    stationsError(request, 400, "bad_parameter");
    return;
  }
  revision.toUpperCase();
  for (char ch : revision) {
    if (!isxdigit(static_cast<unsigned char>(ch))) {
      stationsError(request, 400, "bad_revision");
      return;
    }
  }
  PlaylistGuard guard;
  std::vector<PlaylistRow> rows;
  String currentRevision;
  if (!guard || !playlistStore.recover() ||
      !playlistStore.snapshot(rows, currentRevision)) {
    stationsError(request, 500, "playlist_read_failed");
    return;
  }
  if (!stationRevisionMatches(revision.c_str(), currentRevision.c_str())) {
    stationsError(request, 409, "revision_conflict");
    return;
  }
  size_t index = 0;
  while (index < rows.size() && rows[index].id != id) ++index;
  if (index == rows.size()) {
    stationsError(request, 404, "station_not_found");
    return;
  }
  const uint8_t previousMetadataMode = rows[index].metadataMode;
  rows[index].metadataMode = swapText == "1" ? STATION_META_SWAP : STATION_META_NORMAL;
  String newRevision;
  const uint16_t current = config.lastStation();
  if (current > rows.size()) {
    stationsError(request, 500, "invalid_playlist_state");
    return;
  }
  const bool active = current != 0 && rows[current - 1].id == id;
  const bool modeChanged = active &&
      previousMetadataMode != rows[index].metadataMode;
  const PlaylistWriteError metadataResult =
      playlistStore.commit(rows, current, newRevision);
  if (metadataResult != PlaylistWriteError::OK) {
    stationsError(request, metadataResult == PlaylistWriteError::NO_SPACE ? 507 : 500,
                  "station_write_failed");
    return;
  }
  if (modeChanged) player.requestPlaylistSync();
  guard.release();
  stationsReply(request, 200, String("{\"ok\":true,\"revision\":\"") +
      newRevision + "\",\"id\":\"" + idText +
      "\",\"metadataMode\":\"" + (swapText == "1" ? "swap" : "normal") +
      "\",\"swapArtistTitle\":" + (swapText == "1" ? "true" : "false") + "}");
}

void handleStationsMutation(AsyncWebServerRequest *request) {
  const String route = request->url();
  const bool add = route == "/api/stations/add";
  const bool edit = route == "/api/stations/edit";
  const bool remove = route == "/api/stations/delete";
  const bool reorder = route == "/api/stations/reorder";
  if (!add && !edit && !remove && !reorder) {
    stationsError(request, 404, "not_found");
    return;
  }
  const char* operation = add ? "add" : edit ? "edit" : remove ? "delete" : "reorder";
  const uint32_t mutationStartedUs = micros();
  const uint32_t bufferBefore = player.inBufferFilled();
  const bool runningBefore = player.isRunning();
  String clientRevision;
  if (!stationParam(request, "revision", clientRevision) || clientRevision.length() != 8) {
    stationsError(request, 400, "bad_revision");
    return;
  }
  clientRevision.toUpperCase();
  for (char ch : clientRevision) {
    if (!isxdigit(static_cast<unsigned char>(ch))) {
      stationsError(request, 400, "bad_revision");
      return;
    }
  }
  PlaylistGuard guard;
  std::vector<PlaylistRow> rows;
  String currentRevision;
  if (!guard || !playlistStore.recover() ||
      !playlistStore.snapshot(rows, currentRevision)) {
    stationsError(request, 500, "playlist_read_failed");
    return;
  }
  if (clientRevision != currentRevision) {
    stationsError(request, 409, "revision_conflict");
    return;
  }
  const uint16_t oldCurrent = config.lastStation();
  uint16_t newCurrent = oldCurrent;
  uint16_t number = 0;
  bool reconnect = false, refreshCurrent = false;
  if (oldCurrent > rows.size()) {
    stationsError(request, 500, "invalid_playlist_state");
    return;
  }
  const PlaylistRow activeBefore = oldCurrent ? rows[oldCurrent - 1] : PlaylistRow{};
  if (add || edit) {
    String name, url, ovolText;
    if (!stationParam(request, "name", name) || !stationParam(request, "url", url) ||
        !stationParam(request, "ovol", ovolText)) {
      stationsError(request, 400, "missing_parameter");
      return;
    }
    int ovol = 0;
    if (!PlaylistStore::parseInteger(ovolText, ovol)) {
      stationsError(request, 400, "bad_ovol");
      return;
    }
    PlaylistRow replacement;
    replacement.name = name;
    replacement.url = url;
    replacement.ovol = ovol;
    if (edit) {
      if (!stationPositionByRequestId(request, rows, number)) {
        stationsError(request, 404, "station_not_found");
        return;
      }
      reconnect = number == oldCurrent && player.isRunning() &&
                  rows[number - 1].url != replacement.url;
      refreshCurrent = number == oldCurrent;
      replacement.id = rows[number - 1].id;
      replacement.metadataMode = rows[number - 1].metadataMode;
      if (!PlaylistStore::validRecord(replacement)) {
        stationsError(request, 422, "invalid_station");
        return;
      }
      rows[number - 1] = replacement;
    } else {
      if (rows.size() >= UINT16_MAX) {
        stationsError(request, 507, "playlist_full");
        return;
      }
      replacement.id = playlistStore.generateId(rows);
      if (!replacement.id) { stationsError(request, 500, "id_generation_failed"); return; }
      if (!PlaylistStore::validRecord(replacement)) {
        stationsError(request, 422, "invalid_station");
        return;
      }
      rows.push_back(replacement);
    }
  }
  if (remove) {
    if (!stationPositionByRequestId(request, rows, number)) {
      stationsError(request, 404, "station_not_found");
      return;
    }
    rows.erase(rows.begin() + number - 1);
    newCurrent = stationAfterDelete(oldCurrent, number, rows.size());
    if (number == oldCurrent) {
      reconnect = newCurrent != 0 && player.isRunning();
    }
    refreshCurrent = number <= oldCurrent;
  }
  if (reorder) {
    String toText;
    uint16_t from = 0, to = 0;
    if (!stationPositionByRequestId(request, rows, from)) {
      stationsError(request, 404, "station_not_found");
      return;
    }
    if (!stationParam(request, "targetPosition", toText) || !stationNumber(toText, to)) {
      stationsError(request, 400, "bad_number");
      return;
    }
    if (from == 0 || to == 0 || from > rows.size() || to > rows.size()) {
      stationsError(request, 404, "station_not_found");
      return;
    }
    PlaylistRow moved = rows[from - 1];
    rows.erase(rows.begin() + from - 1);
    rows.insert(rows.begin() + to - 1, moved);
    newCurrent = stationAfterMove(oldCurrent, from, to);
    refreshCurrent = newCurrent != oldCurrent;
  }
  String newRevision;
  PlaylistCommitDiagnostics commitDiagnostics;
  const PlaylistWriteError result =
      playlistStore.commit(rows, newCurrent, newRevision, &commitDiagnostics);
  if (result != PlaylistWriteError::OK) {
    const char* resultText = result == PlaylistWriteError::INVALID ? "invalid" :
        result == PlaylistWriteError::NO_SPACE ? "no-space" : "io-error";
    Serial.printf(
        "##[PLAYLIST-DIAG]# op=%s result=%s totalUs=%lu commitUs=%lu "
        "lock=%lu validate=%lu stage=%lu write=%lu verify=%lu index=%lu "
        "install=%lu persist=%lu cleanup=%lu buf=%lu->%lu run=%u->%u\n",
        operation, resultText, static_cast<unsigned long>(micros() - mutationStartedUs),
        static_cast<unsigned long>(commitDiagnostics.totalUs),
        static_cast<unsigned long>(commitDiagnostics.lockUs),
        static_cast<unsigned long>(commitDiagnostics.validateUs),
        static_cast<unsigned long>(commitDiagnostics.stageUs),
        static_cast<unsigned long>(commitDiagnostics.writeUs),
        static_cast<unsigned long>(commitDiagnostics.verifyUs),
        static_cast<unsigned long>(commitDiagnostics.indexUs),
        static_cast<unsigned long>(commitDiagnostics.installUs),
        static_cast<unsigned long>(commitDiagnostics.persistUs),
        static_cast<unsigned long>(commitDiagnostics.cleanupUs),
        static_cast<unsigned long>(bufferBefore),
        static_cast<unsigned long>(player.inBufferFilled()), runningBefore ? 1U : 0U,
        player.isRunning() ? 1U : 0U);
    if (result == PlaylistWriteError::INVALID) stationsError(request, 422, "invalid_station");
    else if (result == PlaylistWriteError::NO_SPACE) stationsError(request, 507, "insufficient_storage");
    else stationsError(request, 500, "playlist_write_failed");
    return;
  }
  const char* playerAction = "none";
  const bool affectsActive = (edit || remove) && number == oldCurrent;
  const StationRuntimeAction runtimeAction =
      stationRuntimeAction(affectsActive, newCurrent != 0, reconnect);
  if (runtimeAction != StationRuntimeAction::None)
    player.requestPlaylistSync();
  guard.release();
  switch (runtimeAction) {
  case StationRuntimeAction::Stop:
    playerAction = "PR_STOP";
    break;
  case StationRuntimeAction::Play:
    netserver.requestOnChange(ITEM, 0);
    playerAction = "PR_PLAY";
    break;
  case StationRuntimeAction::Refresh:
    playerAction = "PR_STATION_REFRESH";
    break;
  case StationRuntimeAction::None:
    if (refreshCurrent) netserver.requestOnChange(STATION, 0);
    break;
  }
  const uint64_t activeIdTarget = newCurrent ? rows[newCurrent - 1].id : 0;
  const int targetOvol = newCurrent ? rows[newCurrent - 1].ovol : 0;
  const uint32_t bufferAfter = player.inBufferFilled();
  const bool runningAfter = player.isRunning();
  const uint32_t mutationTotalUs = micros() - mutationStartedUs;
  Serial.printf(
      "##[PLAYLIST-DIAG]# op=%s result=ok totalUs=%lu commitUs=%lu "
      "lock=%lu validate=%lu stage=%lu write=%lu verify=%lu index=%lu "
      "install=%lu persist=%lu cleanup=%lu rows=%u bytes=%lu "
      "buf=%lu->%lu run=%u->%u action=%s reconnect=%u current=%u->%u "
      "active=%016llX->%016llX ovol=%d->%d targetOvol=%d\n",
      operation, static_cast<unsigned long>(mutationTotalUs),
      static_cast<unsigned long>(commitDiagnostics.totalUs),
      static_cast<unsigned long>(commitDiagnostics.lockUs),
      static_cast<unsigned long>(commitDiagnostics.validateUs),
      static_cast<unsigned long>(commitDiagnostics.stageUs),
      static_cast<unsigned long>(commitDiagnostics.writeUs),
      static_cast<unsigned long>(commitDiagnostics.verifyUs),
      static_cast<unsigned long>(commitDiagnostics.indexUs),
      static_cast<unsigned long>(commitDiagnostics.installUs),
      static_cast<unsigned long>(commitDiagnostics.persistUs),
      static_cast<unsigned long>(commitDiagnostics.cleanupUs),
      static_cast<unsigned>(commitDiagnostics.rows),
      static_cast<unsigned long>(commitDiagnostics.bytes),
      static_cast<unsigned long>(bufferBefore), static_cast<unsigned long>(bufferAfter),
      runningBefore ? 1U : 0U, runningAfter ? 1U : 0U, playerAction,
      reconnect ? 1U : 0U, static_cast<unsigned>(oldCurrent),
      static_cast<unsigned>(newCurrent),
      static_cast<unsigned long long>(activeBefore.id),
      static_cast<unsigned long long>(activeIdTarget), activeBefore.ovol,
      targetOvol, targetOvol);
  stationsReply(request, 200, String("{\"ok\":true,\"revision\":\"") +
      newRevision + "\",\"current\":" + String(newCurrent) +
      ",\"count\":" + String(rows.size()) + "}");
}

void NetServer::processQueue(){
  if(nsQueue==NULL) return;
  nsRequestParams_t request{};
  bool snapshotFrame = false;
  if (_snapshotActive && !snapshotPending(_snapshotClientId)) {
    _snapshotActive = false;
    _snapshotClientId = 0;
    _snapshotIndex = 0;
  }
  if (_snapshotActive) {
    request.type = kIndexSnapshotRequests[_snapshotIndex];
    request.clientId = _snapshotClientId;
    snapshotFrame = true;
  } else if (!xQueueReceive(nsQueue, &request, NS_QUEUE_TICKS)) {
    return;
  }

  if (!snapshotFrame && request.clientId != 0 && request.type != GETINDEX)
    releaseClientRequest(request.clientId, request.type);
  if (request.clientId != 0 && !websocket.hasClient(request.clientId)) {
    if (request.type == GETINDEX) releaseSnapshot(request.clientId);
    return;
  }

  {
    uint32_t clientId = request.clientId;
    const auto runtime = config.runtimeSnapshot();
    wsBuf[0]='\0';
    switch (request.type) {
      case GETINDEX:      {
          if (!snapshotPending(clientId)) return;
          _snapshotActive = true;
          _snapshotClientId = clientId;
          _snapshotIndex = 0;
          return;
        }
      case GETSYSTEM: {
        uint8_t mac[6]{};
        char macText[18] = "";
        if (esp_read_mac(mac, ESP_MAC_WIFI_STA) == ESP_OK) {
          snprintf(macText, sizeof(macText), "%02X:%02X:%02X:%02X:%02X:%02X",
                   mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
        }
        const IPAddress address = network.status == SOFT_AP ? WiFi.softAPIP() : WiFi.localIP();
        char ipText[16];
        snprintf(ipText, sizeof(ipText), "%u.%u.%u.%u", address[0], address[1],
                 address[2], address[3]);

        char capabilities[128] = "";
        size_t capabilityLength = 0;
        const auto& boardCapabilities = voxone::hardware::hardwareCapabilities();
        const struct { bool enabled; const char* name; } profileCapabilities[] = {
          {boardCapabilities.hasLocalDisplay(), "DISPLAY"},
          {boardCapabilities.supportsInput(
              voxone::hardware::LocalInputKind::Ec11), "ENCODER"},
          {boardCapabilities.supportsInput(
              voxone::hardware::LocalInputKind::Buttons3), "BUTTONS3"},
          {boardCapabilities.supportsLocalUi, "LOCAL_UI"},
          {boardCapabilities.supportsVoxOneBt, "BT"},
          {boardCapabilities.supportsBtAudioRx, "BT_AUDIO_RX"},
          {boardCapabilities.supportsVu, "VU"},
          {boardCapabilities.supportsRtc, "RTC"},
          {boardCapabilities.supportsAudioOutput(
              voxone::hardware::AudioOutputKind::Pcm5102a), "PCM5102A"},
          {boardCapabilities.supportsAudioOutput(
              voxone::hardware::AudioOutputKind::Max98357),
              "MAX98357A_MONO"},
          {boardCapabilities.supportsAudioOutput(
              voxone::hardware::AudioOutputKind::Max98357Stereo),
              "MAX98357A_STEREO"},
          {boardCapabilities.supportsPsram, "PSRAM"},
          {boardCapabilities.supportsDacHardwareMute, "DAC_XSMT"},
          {boardCapabilities.supportsDsp, "DSP"},
          {boardCapabilities.supportsDspMini, "DSPMINI"},
          {boardCapabilities.supportsHa, "HA"},
          {boardCapabilities.supportsDlna, "DLNA"},
          {boardCapabilities.supportsSdCard, "SD"},
          {boardCapabilities.supportsIrReceiver(), "IR"},
          {boardCapabilities.supportsW5500, "W5500"}
        };
        for (const auto& capability : profileCapabilities) {
          if (!capability.enabled || capabilityLength >= sizeof(capabilities)) continue;
          const int written = snprintf(capabilities + capabilityLength,
              sizeof(capabilities) - capabilityLength, "%s%s",
              capabilityLength ? ", " : "", capability.name);
          if (written > 0) capabilityLength = std::min(
              capabilityLength + static_cast<size_t>(written), sizeof(capabilities) - 1);
        }

        const uint32_t internalHeapCaps = MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT;
        const uint32_t freeHeap = heap_caps_get_free_size(internalHeapCaps);
        const uint32_t minimumFreeHeap = heap_caps_get_minimum_free_size(internalHeapCaps);
        const uint32_t psramTotal = ESP.getPsramSize();
        const uint32_t psramFree = ESP.getFreePsram();
        const TaskHandle_t asyncTcpTask = xTaskGetHandle("async_tcp");
        const uint32_t asyncTcpStackHwm = asyncTcpTask
            ? uxTaskGetStackHighWaterMark(asyncTcpTask) : 0;
        const uint32_t loopStackHwm = uxTaskGetStackHighWaterMark(nullptr);
        const uint32_t displayStackHwm = displayTaskStackHighWaterMark();
        const uint32_t audioStackHwm = player.audioTaskStackHighWaterMark();
        const uint32_t connectStackHwm = player.connectTaskStackHighWaterMark();
        const int wifiRssi = network.status == CONNECTED ? WiFi.RSSI() : -127;
        const unsigned long long uptimeSeconds =
            static_cast<unsigned long long>(esp_timer_get_time() / 1000000LL);
        const int prefixLength = snprintf(wsBuf, sizeof(wsBuf),
            "{\"sst\":%d,\"vu\":%d,\"canVu\":%d,\"softr\":%d,\"vut\":%d,\"mdns\":\"%s\",\"haDiscoveryEnabled\":%s,\"ipaddr\":\"%s\",\"abuff\":%d,\"audioPath\":\"%s\",\"systemInfo\":{\"version\":\"%s\",\"channel\":\"%s\",\"build\":\"%s\",\"profile\":\"%s\",\"mac\":\"%s\",\"rssi\":%d,\"uptimeSeconds\":%llu,\"freeHeap\":%lu,\"minimumFreeHeap\":%lu,\"psramTotal\":%lu,\"psramFree\":%lu,\"loopStackHwm\":%lu,\"displayStackHwm\":%lu,\"audioTaskStackHwm\":%lu,\"connectTaskStackHwm\":%lu,\"asyncTcpStackHwm\":%lu,\"btFirmwareUpdateSupported\":%s,\"capabilities\":\"%s\"},\"networkInfo\":",
            runtime.smartStart != 2, runtime.vuMeter,
            boardCapabilities.supportsVu, runtime.softApDelay,
            config.vuThresholdSnapshot(), runtime.mdnsName,
            runtime.haDiscoveryEnabled ? "true" : "false", ipText,
            runtime.audioBuffer,
            voxone::audio_path::apiName(
                static_cast<AudioPath>(runtime.audioPath)),
            VOXONE_VERSION, VOXONE_BUILD_CHANNEL, VOXONE_BUILD_SHA,
            VOXONE_BUILD_PROFILE, macText, wifiRssi,
            uptimeSeconds, static_cast<unsigned long>(freeHeap),
            static_cast<unsigned long>(minimumFreeHeap),
            static_cast<unsigned long>(psramTotal),
            static_cast<unsigned long>(psramFree),
            static_cast<unsigned long>(loopStackHwm),
            static_cast<unsigned long>(displayStackHwm),
            static_cast<unsigned long>(audioStackHwm),
            static_cast<unsigned long>(connectStackHwm),
            static_cast<unsigned long>(asyncTcpStackHwm),
            boardCapabilities.supportsBtFirmwareUpdate ? "true" : "false",
            capabilities);
        if (prefixLength < 0 || static_cast<size_t>(prefixLength) >= sizeof(wsBuf)) {
          wsBuf[0] = '\0';
          break;
        }
        size_t used = static_cast<size_t>(prefixLength);
        if (!formatNetworkInfo(wsBuf, sizeof(wsBuf), used, runtime) ||
            !appendWebStatusLiteral(wsBuf, sizeof(wsBuf), used, "}")) wsBuf[0] = '\0';
        break;
      }
      case GETSCREEN: {
        const auto scroll =
            voxone::display_scroll::currentScrollSettingsWebView();
        snprintf (wsBuf, sizeof(wsBuf), "{\"flip\":%d,\"canFlip\":%d,\"canBrightness\":%d,\"br\":%d,\"nump\":%d,\"dspon\":%d,\"con\":%d,\"scre\":%d,\"scrt\":%d,\"scrb\":%d,\"scrpe\":%d,\"scrpt\":%d,\"scrpb\":%d,\"stationListTimeout\":%u,\"btTransportTimeout\":%u,\"menuTimeout\":%u,\"canBtTransport\":%d,\"canScrollSettings\":%s,\"scrollEnabled\":%s,\"scrollSpeed\":\"%s\",\"scrollPauseMs\":%u,\"scrollSettingsSource\":\"%s\",\"scrollCoreActive\":%s,\"encoderUiReversed\":%s}",
                                  runtime.flipScreen,
                                  voxone::hardware::hardwareCapabilities().hasLocalDisplay(),
                                  voxone::hardware::hasPin(
                                      voxone::hardware::currentHardware()
                                          .display.backlight),
                                  runtime.brightness,
                                  runtime.numPlaylist,
                                  runtime.dspOn,
                                  runtime.contrast,
                                  runtime.screensaverEnabled,
                                  runtime.screensaverTimeout,
                                  runtime.screensaverBlank,
                                  runtime.screensaverPlayingEnabled,
                                  runtime.screensaverPlayingTimeout,
                                  runtime.screensaverPlayingBlank,
                                  uiTimeoutConfig().stationListSeconds,
                                  uiTimeoutConfig().btTransportSeconds,
                                  uiTimeoutConfig().menuSeconds,
                                  display.supportsBluetoothTransportView(),
                                  scroll.canScrollSettings ? "true" : "false",
                                  scroll.settings.enabled ? "true" : "false",
                                  voxone::display_scroll::scrollSpeedApiName(
                                      scroll.settings.speed),
                                  scroll.settings.pauseMs,
                                  voxone::display_scroll::scrollSettingsSourceApiName(
                                      scroll.source),
                                  scroll.scrollCoreActive ? "true" : "false",
                                  runtime.encoderUiReversed ? "true" : "false");
        break;
      }
      case STATION:       requestOnChange(STATIONNAME, clientId); requestOnChange(ITEM, clientId); break;
      case STATIONNAME:   formatWsTextPayload(wsBuf, sizeof(wsBuf), "nameset", config.station.name); break;
      case ITEM:          sprintf (wsBuf, "{\"current\": %d}", runtime.lastStation); break;
      case TITLE: {
        char interpreted[BUFLEN + 1];
        stationMetaDisplay(config.station.title, config.station.metadataMode == STATION_META_SWAP,
                           interpreted, sizeof(interpreted));
        formatWsTextPayload(wsBuf, sizeof(wsBuf), "meta", interpreted);
        serialCli.printf("##CLI.META#: %s\n> ", interpreted);
        break;
      }
      case VOLUME: {
        const PlayerRuntimeVolumeSnapshot volume =
            player.runtimeVolumeSnapshot();
        sprintf (wsBuf, "{\"payload\":[{\"id\":\"volume\",\"value\":%d},{\"id\":\"volume100\",\"value\":%d},{\"id\":\"muted\",\"value\":%d},{\"id\":\"maximumVolume\",\"value\":%d},{\"id\":\"startupMode\",\"value\":%d},{\"id\":\"startupFixedVolume\",\"value\":%d},{\"id\":\"lineOutEnabled\",\"value\":%d},{\"id\":\"lineOutVolume\",\"value\":%d}]}", volume.config.volume, volume.output.userVolume, volume.output.muted, volume.config.maximumVolume, volume.config.startupMode, volume.config.startupFixedVolume, volume.config.lineOutEnabled, volume.config.lineOutVolume);
        serialCli.printf("##CLI.VOL#: %d\n", volume.config.volume);
        break;
      }
      case NRSSI:         rssi = WiFi.RSSI(); sprintf (wsBuf, "{\"payload\":[{\"id\":\"rssi\", \"value\": %d}, {\"id\":\"heap\", \"value\": %d}]}", rssi, (player.isRunning() && runtime.audioInfo)?(int)(100*player.inBufferFilled()/playerBufMax):0); break;
      case BITRATE:       sprintf (wsBuf, "{\"payload\":[{\"id\":\"bitrate\", \"value\": %d}, {\"id\":\"fmt\", \"value\": \"%s\"}]}", config.station.bitrate, getFormat(config.configFmt)); break;
      case MODE:          sprintf (wsBuf, "{\"payload\":[{\"id\":\"playerwrap\", \"value\": \"%s\"}]}", player.status() == PLAYING ? "playing" : "stopped"); serialCli.info(); break;
      case EQUALIZER:     sprintf (wsBuf, "{\"payload\":[{\"id\":\"bass\", \"value\": %d}, {\"id\": \"middle\", \"value\": %d}, {\"id\": \"treble\", \"value\": %d}]}", runtime.bass, runtime.middle, runtime.treble); break;
      case BALANCE:       sprintf (wsBuf, "{\"payload\":[{\"id\": \"balance\", \"value\": %d}]}", runtime.balance); break;
      case WEBSTATUS:     formatWebStatus(wsBuf, sizeof(wsBuf)); break;
      default:          break;
    }
    bool delivered = strlen(wsBuf) > 0;
    if (delivered) {
      if (clientId == 0) {
        securityWebSocketTextAll(wsBuf);
      } else {
        delivered = securityWebSocketText(clientId, wsBuf);
      }
    }
    if (clientId == 0 && websocket.count() > 0 &&
        (request.type == STATIONNAME || request.type == TITLE ||
         request.type == BITRATE || request.type == MODE)) {
#if VOXONE_HAS_BT && VOXONE_PIN_MAP_COMPLETE
      if (!bluetoothSourceSelected())
#endif
      {
        // A station transition already emits the dedicated legacy frames.
        // Coalesce their richer status companion until the queue drains.
        deferBroadcastRequest(WEBSTATUS);
      }
    }
    if (snapshotFrame) {
      if (!delivered) {
        releaseSnapshot(clientId);
        scheduleOverloadRejection(clientId);
        _snapshotActive = false;
        _snapshotClientId = 0;
        _snapshotIndex = 0;
      } else if (++_snapshotIndex >= kIndexSnapshotRequestCount) {
        releaseSnapshot(clientId);
        _snapshotActive = false;
        _snapshotClientId = 0;
        _snapshotIndex = 0;
      }
    }
  }
}

void NetServer::processDeferredRequest() {
  if (_snapshotActive || (nsQueue && uxQueueMessagesWaiting(nsQueue) != 0))
    return;
  uint32_t pending = deferredBroadcastRequests.load();
  for (uint8_t requestId = 0; pending && requestId < 32; ++requestId) {
    const uint32_t bit = 1UL << requestId;
    if ((pending & bit) == 0) continue;
    const uint32_t claimed = deferredBroadcastRequests.fetch_and(~bit);
    if ((claimed & bit) != 0)
      requestOnChange(static_cast<requestType_e>(requestId), 0);
    return;
  }
}

void NetServer::processOverloadRejection() {
  const uint32_t now = millis();
  if (droppedNetserverRequests.load() != 0 &&
      static_cast<uint32_t>(now - _lastQueueOverloadReport) >=
          kQueueOverloadReportIntervalMs) {
    const uint32_t dropped = droppedNetserverRequests.exchange(0);
    _lastQueueOverloadReport = now;
    serialCli.printf(
        "##ERROR#:\tnetserver queue overload: %lu request(s), last %u\n",
        static_cast<unsigned long>(dropped),
        static_cast<unsigned>(lastDroppedNetserverRequest.load()));
  }
  uint32_t clientId = 0;
  if (takeOverloadRejection(clientId))
    websocket.close(clientId, 1013, "Server busy; reconnect");
}

void NetServer::processVolumeUpdate(){
  bool pending;
  portENTER_CRITICAL(&netserverVolumeMux);
  pending = _volumeUpdatePending;
  portEXIT_CRITICAL(&netserverVolumeMux);
  if(!pending) return;

  bool hasWebClients = websocket.count() > 0;
  uint32_t now = millis();
  if((uint32_t)(now - _lastVolumeUpdate) < NS_VOLUME_INTERVAL_MS) return;
  if(hasWebClients && websocket.hasQueuedMessages()) return;

  portENTER_CRITICAL(&netserverVolumeMux);
  pending = _volumeUpdatePending;
  _volumeUpdatePending = false;
  portEXIT_CRITICAL(&netserverVolumeMux);
  if(!pending) return;

  _lastVolumeUpdate = now;
  const PlayerRuntimeVolumeSnapshot volume = player.runtimeVolumeSnapshot();
  sprintf(wsBuf, "{\"payload\":[{\"id\":\"volume\",\"value\":%d},{\"id\":\"volume100\",\"value\":%d},{\"id\":\"muted\",\"value\":%d},{\"id\":\"maximumVolume\",\"value\":%d},{\"id\":\"startupMode\",\"value\":%d},{\"id\":\"startupFixedVolume\",\"value\":%d},{\"id\":\"lineOutEnabled\",\"value\":%d},{\"id\":\"lineOutVolume\",\"value\":%d}]}", volume.config.volume, volume.output.userVolume, volume.output.muted, volume.config.maximumVolume, volume.config.startupMode, volume.config.startupFixedVolume, volume.config.lineOutEnabled, volume.config.lineOutVolume);
  if(hasWebClients) securityWebSocketTextAll(wsBuf);
  serialCli.printf("##CLI.VOL#: %d\n", volume.config.volume);
}

void NetServer::loop() {
  if (systemOperationState.audioBlocked() && !systemOperationState.blocksRequests() &&
      systemOperationState.isRadioStopped())
    systemOperationState.releaseFailedUpdateAudio();
  if (systemOperationState.blocksRequests() || updateNetworkQuiescing.load()) return;
  // Core 0 can enter through playback preparation as well as its regular
  // service point; only one invocation may use wsBuf at a time.
  portENTER_CRITICAL(&netserverLoopMux);
  if (netserverLoopActive) {
    portEXIT_CRITICAL(&netserverLoopMux);
    return;
  }
  netserverLoopActive = true;
  portEXIT_CRITICAL(&netserverLoopMux);
  closeUnauthorizedWebSockets();
  processQueue();
  processDeferredRequest();
  processOverloadRejection();
#if VOXONE_INCLUDE_DSP
  voxone::dsp::processDspTransportQueue();
#endif
  processVolumeUpdate();
  websocket.cleanupClients();
  portENTER_CRITICAL(&netserverLoopMux);
  netserverLoopActive = false;
  portEXIT_CRITICAL(&netserverLoopMux);
}

void NetServer::serviceBtFirmwareUpdate() {
#if VOXONE_BT_UPDATE_UPLOAD
  BtFirmwareStaging* next = nullptr;
  portENTER_CRITICAL(&btUpdateMux);
  if (pendingBtImage && !activeBtImage) {
    next = pendingBtImage;
    pendingBtImage = nullptr;
    activeBtImage = next;
  }
  portEXIT_CRITICAL(&btUpdateMux);
  if (next) {
    // The sender is owned by the main loop, not the AsyncTCP upload callback.
    const bool acquired = beginUpdate(UpdateTarget::VoxOneBtFirmware,
                                      UpdatePhase::Preparing, next->size());
    if (!acquired || systemOperationState.blocksRequests() || activeUpdateRequest ||
        !btLink.startFirmwareUpdate(*next)) {
      if (acquired)
        finishUpdate(UpdateTarget::VoxOneBtFirmware, UpdatePhase::Error, 1,
                     "VoxOneBT sender rejected start");
      portENTER_CRITICAL(&btUpdateMux);
      btUpdateSnapshot = btLink.firmwareUpdateProgress();
      btStartError = acquired
          ? "VoxOneBT sender rejected start (offline, protocol, capability, BT source or busy)"
          : "Another update is already running";
      activeBtImage = nullptr;
      portEXIT_CRITICAL(&btUpdateMux);
      delete next;
      return;
    }
    if (!quiesceForUpdate()) btLink.abortFirmwareUpdate();
  }
  if (!activeBtImage) return;
  const BtFirmwareSender::Progress progress = btLink.firmwareUpdateProgress();
  const bool terminal = progress.state == BtFirmwareSender::State::Success ||
                        progress.state == BtFirmwareSender::State::Error ||
                        progress.state == BtFirmwareSender::State::Aborted;
  const UpdatePhase phase = btUpdatePhase(progress);
  if (terminal) {
    finishUpdate(UpdateTarget::VoxOneBtFirmware, phase,
                 static_cast<uint16_t>(progress.error));
  } else {
    setUpdatePhase(UpdateTarget::VoxOneBtFirmware, phase);
    setUpdateActivity(UpdateTarget::VoxOneBtFirmware,
                      btUpdateActivity(progress,
                          btLink.state().otaState == BtOtaState::PendingVerify));
    if (phase == UpdatePhase::Sending)
      setUpdateProgress(UpdateTarget::VoxOneBtFirmware,
                        progress.confirmedBytes, progress.totalBytes);
  }
  BtFirmwareStaging* completed = nullptr;
  portENTER_CRITICAL(&btUpdateMux);
  btUpdateSnapshot = progress;
  if (terminal) { completed = activeBtImage; activeBtImage = nullptr; }
  portEXIT_CRITICAL(&btUpdateMux);
  delete completed;
#endif
}

void NetServer::serviceUpdateRestart() {
  if (updateNetworkQuiescing.load() && !updateNetworkShutdownStarted) {
    portENTER_CRITICAL(&netserverLoopMux);
    const bool loopBusy = netserverLoopActive;
    portEXIT_CRITICAL(&netserverLoopMux);
    if (!loopBusy) {
      updateNetworkShutdownStarted = true;
      // Stop accepts first; end() closes the listener, not accepted clients.
      webserver.end();
      websocket.closeAll(1001, "VoxOne restarting");
    }
  }
  const uint32_t wsCount = webSocketSessions.load();
  const uint32_t httpCount = webserver.activeRequestCount();
  const UpdateProgressSnapshot snapshot = updateProgress();
  const bool webReady = updateNetworkShutdownStarted && wsCount == 0 && httpCount == 0;
  const bool networkReady = webReady;
  switch (updateRestartCoordinator.tick(snapshot, millis(), networkReady)) {
    case UpdateRestartCoordinator::Action::BeginNetworkQuiesce:
      restartingUpdate(snapshot.target);
      updateNetworkQuiescing.store(true);
      Serial.println("##[UPDATE-NET]# network quiesce requested");
      break;
    case UpdateRestartCoordinator::Action::Restart:
      Serial.println("##[UPDATE-NET]# network quiesce complete");
      Serial.println("##[UPDATE]# restarting VoxOne after successful update");
      ESP.restart();
      break;
    case UpdateRestartCoordinator::Action::RestartAfterTimeout:
      Serial.printf("##[UPDATE-NET]# network quiesce timeout websocket=%lu http=%lu\n",
                    static_cast<unsigned long>(wsCount),
                    static_cast<unsigned long>(httpCount));
      Serial.println("##[UPDATE]# restarting VoxOne after successful update");
      ESP.restart();
      break;
    case UpdateRestartCoordinator::Action::None:
      break;
  }
}

void NetServer::serviceScrollSettings() {
  if (!scrollSettingsCommandQueue || !toneCommandQueue ||
      !configurationMutationMutex ||
      systemOperationState.blocksRequests() || updateNetworkQuiescing.load())
    return;

  QueuedToneCommand toneCommand{};
  QueuedScrollSettingsCommand command{};
  if (xSemaphoreTake(configurationMutationMutex, 0) != pdTRUE) return;
  // Reap terminal results even with no clients/pending commands. Do not retain
  // session bindings until the next HTTP request (or a millis wraparound).
  restConfigOperations.expire(millis());
  const bool hasTone = xQueuePeek(toneCommandQueue, &toneCommand, 0) == pdTRUE;
  const bool hasScroll = xQueuePeek(scrollSettingsCommandQueue, &command, 0) == pdTRUE;
  if (!hasTone && !hasScroll) {
    xSemaphoreGive(configurationMutationMutex);
    return;
  }
  if (hasTone && (!hasScroll || voxone::web_config::before(
                                    toneCommand.sequence, command.sequence))) {

    if (toneCommand.restTicket) {
      if (executeRestConfig(toneCommand.restTicket))
        xQueueReceive(toneCommandQueue, &toneCommand, 0);
      xSemaphoreGive(configurationMutationMutex);
      return;
    }

    // The async_tcp callback only validates and enqueues. Authorization is
    // checked again immediately before loopTask performs the durable write.
    const WebSocketAuthorization authorization =
        queuedToneCommandAuthorization(toneCommand);
    using Authorization = voxone::web_config::Authorization;
    voxone::web_config::execute(
        authorization == WebSocketAuthorization::Authorized ? Authorization::Authorized :
        authorization == WebSocketAuthorization::Busy ? Authorization::Busy : Authorization::Denied,
        [&]() { xQueueReceive(toneCommandQueue, &toneCommand, 0); },
        [&]() {
          if (toneCommand.ordinaryConfig)
            return cmd.exec(toneCommand.config.name, toneCommand.config.value,
                            toneCommand.clientId, true);
          const auto runtime = config.runtimeSnapshot();
          const voxone::web_tone::Values current{
              runtime.bass, runtime.middle, runtime.treble};
          voxone::web_tone::Values requested{};
          return voxone::web_tone::resolve(toneCommand.tone, current, requested) &&
                 config.setTone(requested.bass, requested.middle, requested.treble);
        },
        [&](bool authorized, bool success) {
          if (!authorized) {
            websocket.close(toneCommand.clientId, 1008, "Session expired");
            return;
          }
          const bool durable = !toneCommand.ordinaryConfig ||
                               voxone::web_config::durable(toneCommand.config);
          sendConfigResult(toneCommand.clientId,
                           toneCommand.ordinaryConfig ? toneCommand.config.name : "tone",
                           !success ? "apply_or_storage_failed" : durable ? "saved" : "applied",
                           success && durable);
        });
    xSemaphoreGive(configurationMutationMutex);
    return;
  }

  // Authorization is checked both when the AsyncTCP callback enqueues the
  // command and immediately before the main loop starts the durable write.
  const WebSocketAuthorization authorization =
      queuedScrollCommandAuthorization(command);
  if (authorization == WebSocketAuthorization::Busy) {
    xSemaphoreGive(configurationMutationMutex);
    return;
  }
  xQueueReceive(scrollSettingsCommandQueue, &command, 0);
  if (authorization == WebSocketAuthorization::Denied) {
    xSemaphoreGive(configurationMutationMutex);
    websocket.close(command.clientId, 1008, "Session expired");
    return;
  }

  const auto view = voxone::display_scroll::currentScrollSettingsWebView();
  voxone::display_scroll::ScrollSettingsApplyResult result{
      voxone::display_scroll::ScrollSettingsApplyStatus::Unsupported,
      false, false, false, false};
  if (view.canScrollSettings) {
    result = voxone::display_scroll::applyPersistentScrollSettings(
        command.settings, view.scrollCoreActive);
  }
  xSemaphoreGive(configurationMutationMutex);

  char response[224];
  if (voxone::display_scroll::formatScrollSettingsResultJson(
          response, sizeof(response), result))
    securityWebSocketText(command.clientId, response);
  if (result.status ==
      voxone::display_scroll::ScrollSettingsApplyStatus::Applied)
    requestOnChange(GETSCREEN, 0);
}

void NetServer::onWsMessage(void *arg, const uint8_t *data, size_t len,
                            uint32_t clientId) {
  AwsFrameInfo *info = (AwsFrameInfo*)arg;
#if VOXONE_INCLUDE_DSP
  if (info->index == 0 &&
      voxone::dsp::handleDspWsFrame(data, len, clientId,
          info->final && info->len == len && info->opcode == WS_TEXT)) return;
#endif
  if (info->final && info->index == 0 && info->len == len && info->opcode == WS_TEXT) {
    const auto parsed = voxone::websocket::parseCommand(
        data, len, _wscmd, sizeof(_wscmd), _wsval, sizeof(_wsval));
    if (parsed == voxone::websocket::CommandParseStatus::CommandTooLong ||
        parsed == voxone::websocket::CommandParseStatus::ValueTooLong) {
      websocket.close(clientId, 1009, "Command too long");
      return;
    }
    if (parsed != voxone::websocket::CommandParseStatus::Ok) {
      if (voxone::security::securityHttpEnforcementEnabled())
        websocket.close(clientId, 1008, "Invalid command");
      return;
    }
    if (voxone::security::securityHttpEnforcementEnabled() &&
        !voxone::security::securityWebSocketCommandAllowed(_wscmd)) {
      websocket.close(clientId, 1008, "Command not allowed");
      return;
    }
    if (strcmp(_wscmd, "ping") == 0) {
      securityWebSocketText(clientId, "{\"pong\": 1}");
      return;
    }
    voxone::web_config::Command configCommand{};
    const auto configParsed = voxone::web_config::parse(_wscmd, _wsval, configCommand);
    if (configParsed != voxone::web_config::Parse::Other) {
      if (configParsed == voxone::web_config::Parse::Invalid) {
        sendConfigResult(clientId, _wscmd, "invalid");
      } else if (updateLockActive()) {
        sendConfigResult(clientId, configCommand.name, "busy");
      } else {
        const voxone::web_tone::Command unused{};
        switch (enqueueToneCommand(clientId, unused, &configCommand)) {
          case ToneCommandQueueStatus::Queued: break;
          case ToneCommandQueueStatus::Denied:
            websocket.close(clientId, 1008, "Unauthorized");
            break;
          case ToneCommandQueueStatus::Busy:
            sendConfigResult(clientId, configCommand.name, "busy");
            break;
        }
      }
      return;
    }
    const bool otaLockedMutation =
        strcmp(_wscmd, "scrollsettings") == 0 ||
        strcmp(_wscmd, "tone") == 0 ||
        strcmp(_wscmd, "bass") == 0 ||
        strcmp(_wscmd, "middle") == 0 ||
        strcmp(_wscmd, "treble") == 0;
    if (otaLockedMutation && updateLockActive()) {
      if (strcmp(_wscmd, "scrollsettings") == 0) {
        sendScrollSettingsResult(
            clientId,
            voxone::display_scroll::ScrollSettingsApplyStatus::Busy);
      } else sendConfigResult(clientId, "tone", "busy");
      return;
    }
    if (strcmp(_wscmd, "scrollsettings") == 0) {
      voxone::display_scroll::ScrollSettings requested{};
      if (voxone::display_scroll::parseScrollSettingsCommand(
              _wsval, requested) !=
          voxone::display_scroll::ScrollSettingsCommandStatus::Ok) {
        sendScrollSettingsResult(
            clientId,
            voxone::display_scroll::ScrollSettingsApplyStatus::Invalid);
        return;
      }
      const auto view =
          voxone::display_scroll::currentScrollSettingsWebView();
      if (!view.canScrollSettings) {
        sendScrollSettingsResult(
            clientId,
            voxone::display_scroll::ScrollSettingsApplyStatus::Unsupported);
        return;
      }
      switch (enqueueScrollSettingsCommand(clientId, requested)) {
        case ScrollCommandQueueStatus::Queued:
          break;
        case ScrollCommandQueueStatus::Denied:
          websocket.close(clientId, 1008, "Unauthorized");
          break;
        case ScrollCommandQueueStatus::Busy:
          sendScrollSettingsResult(
              clientId,
              voxone::display_scroll::ScrollSettingsApplyStatus::Busy,
              view.scrollCoreActive);
          break;
      }
      return;
    }
    if (strcmp(_wscmd, "tone") == 0) {
      int8_t bass, middle, treble;
      if (len > 64 || !parseToneValue(_wsval, bass, middle, treble)) return;
      const voxone::web_tone::Command command{
          voxone::web_tone::Kind::Preset, {bass, middle, treble}};
      switch (enqueueToneCommand(clientId, command)) {
        case ToneCommandQueueStatus::Queued:
          break;
        case ToneCommandQueueStatus::Denied:
          websocket.close(clientId, 1008, "Unauthorized");
          break;
        case ToneCommandQueueStatus::Busy:
          sendConfigResult(clientId, "tone", "busy");
          break;
      }
      return;
    }
    voxone::web_tone::Kind toneKind{};
    if (strcmp(_wscmd, "bass") == 0)
      toneKind = voxone::web_tone::Kind::Bass;
    else if (strcmp(_wscmd, "middle") == 0)
      toneKind = voxone::web_tone::Kind::Middle;
    else if (strcmp(_wscmd, "treble") == 0)
      toneKind = voxone::web_tone::Kind::Treble;
    else
      toneKind = voxone::web_tone::Kind::Preset;
    if (toneKind != voxone::web_tone::Kind::Preset) {
      int8_t value = 0;
      if (!voxone::web_tone::parseSingleValue(_wsval, value)) return;
      voxone::web_tone::Command command{toneKind, {0, 0, 0}};
      switch (toneKind) {
        case voxone::web_tone::Kind::Bass:
          command.values.bass = value;
          break;
        case voxone::web_tone::Kind::Middle:
          command.values.middle = value;
          break;
        case voxone::web_tone::Kind::Treble:
          command.values.treble = value;
          break;
        case voxone::web_tone::Kind::Preset:
          break;
      }
      switch (enqueueToneCommand(clientId, command)) {
        case ToneCommandQueueStatus::Queued:
          break;
        case ToneCommandQueueStatus::Denied:
          websocket.close(clientId, 1008, "Unauthorized");
          break;
        case ToneCommandQueueStatus::Busy:
          sendConfigResult(clientId, _wscmd, "busy");
          break;
      }
      return;
    }
    // Fail closed for future setters: they must explicitly join the deferred
    // configuration path, not silently fall through to synchronous execution.
    if(voxone::web_config::immediate(_wscmd)){
      if (!cmd.exec(_wscmd, _wsval, clientId))
        securityWebSocketText(clientId, "{\"error\":\"command_rejected\"}");
      return;
    }
  }
}

void NetServer::requestOnChange(requestType_e request, uint32_t clientId) {
  if(nsQueue==NULL) return;
  if(request == VOLUME && clientId == 0){
    portENTER_CRITICAL(&netserverVolumeMux);
    _volumeUpdatePending = true;
    portEXIT_CRITICAL(&netserverVolumeMux);
    return;
  }

  bool snapshotReserved = false;
  bool clientRequestReserved = false;
  if (request == GETINDEX) {
    const auto reservation = reserveSnapshot(clientId);
    if (reservation ==
        voxone::netserver_backpressure::InsertResult::Existing)
      return;
    if (reservation == voxone::netserver_backpressure::InsertResult::Full) {
      recordQueueDrop(request);
      if (clientId == 0)
        deferBroadcastRequest(request);
      else
        scheduleOverloadRejection(clientId);
      return;
    }
    snapshotReserved = true;
  } else if (clientId != 0) {
    const auto reservation = reserveClientRequest(clientId, request);
    if (reservation ==
        voxone::netserver_backpressure::InsertResult::Existing)
      return;
    if (reservation == voxone::netserver_backpressure::InsertResult::Full) {
      recordQueueDrop(request);
      scheduleOverloadRejection(clientId);
      return;
    }
    clientRequestReserved = true;
  }

  nsRequestParams_t nsrequest;
  nsrequest.type = request;
  nsrequest.clientId = clientId;
  if(xQueueSend(nsQueue, &nsrequest, NSQ_SEND_DELAY) != pdPASS){
    if (snapshotReserved) releaseSnapshot(clientId);
    if (clientRequestReserved) releaseClientRequest(clientId, request);
    recordQueueDrop(request);
    if (clientId == 0)
      deferBroadcastRequest(request);
    else
      scheduleOverloadRejection(clientId);
  }
}

void NetServer::cancelClientRequests(uint32_t clientId) {
  portENTER_CRITICAL(&netserverBackpressureMux);
  pendingSnapshotClients.erase(clientId);
  pendingClientRequests.eraseClient(clientId);
  overloadRejectedClients.erase(clientId);
  portEXIT_CRITICAL(&netserverBackpressureMux);
}

void NetServer::resetQueue(){
  if(nsQueue!=NULL) xQueueReset(nsQueue);
  _snapshotActive = false;
  _snapshotClientId = 0;
  _snapshotIndex = 0;
  clearBackpressureState();
}

void handleWebUpdateUpload(AsyncWebServerRequest *request, const String& filename,
                           size_t index, uint8_t *data, size_t len, bool final) {
#if defined(HTTP_USER) && defined(HTTP_PASS)
  if (network.status == CONNECTED && !request->authenticate(HTTP_USER, HTTP_PASS)) return;
#endif
  WebUpdateSession* session = static_cast<WebUpdateSession*>(request->_tempObject);
  if (index == 0) {
    if (session) {
      session->error = "Only one image per request is allowed";
      if (activeUpdateRequest == request) Update.abort();
      return;
    }
    session = static_cast<WebUpdateSession*>(calloc(1, sizeof(WebUpdateSession)));
    if (!session) return;
    request->_tempObject = session;
    session->error = nullptr;
    session->filesystemNeedsRecovery =
        systemOperationState.filesystemUnavailable();
    if (!voxone::ota::bootHealthReady()) {
      session->error = "Firmware boot health validation is still in progress";
      return;
    }
    if (systemOperationState.blocksRequests() &&
        !session->filesystemNeedsRecovery) {
      session->error = "Update or restart already in progress";
      return;
    }
#if VOXONE_BT_UPDATE_UPLOAD
    if (btFirmwareBusy()) {
      session->error = "VoxOneBT update already in progress";
      return;
    }
#endif
    if ((activeUpdateRequest && activeUpdateRequest != request) ||
        activeConfigRestoreUpload || activeConfigBackupRequest) {
      session->error = "Another update is already running";
      return;
    }
    activeUpdateRequest = request;
    request->onDisconnect([request]() {
      cleanupFailedWebUpdate(request, true);
      releaseWebUpdateSession(request);
    });
    if (!request->hasParam("updatetarget", true)) {
      session->error = "Missing update target";
      return;
    }
    const String& target = request->getParam("updatetarget", true)->value();
    if (target == "firmware" || target == "fw") {
      session->target = U_FLASH;
    } else if (target == "spiffs") {
      session->target = U_SPIFFS;
    } else {
      session->error = "Unknown update target";
      return;
    }
    if (session->target == U_FLASH) {
      const voxone::ota::FirmwareUpdatePreflight preflight =
          voxone::ota::firmwareUpdatePreflight();
      if (preflight.block != voxone::ota::FirmwareUpdateBlock::None) {
        Serial.printf(
            "##[UPDATE]# firmware preflight blocked: reason=%s "
            "running=%s boot=%s update=%s\n",
            voxone::ota::firmwareUpdateBlockName(preflight.block),
            preflight.runningSlot, preflight.bootSlot, preflight.updateSlot);
        session->error =
            "Firmware OTA requires the running image to be VALID and selected "
            "for boot; use verified USB recovery/provisioning";
        return;
      }
    }
    String lowerName = filename;
    lowerName.toLowerCase();
    if (!lowerName.endsWith(".bin")) {
      session->error = "Only .bin images are accepted";
      return;
    }
    if (lowerName.indexOf("-full.bin") >= 0) {
      session->error = "full.bin is for esptool recovery only";
      return;
    }
    if ((session->target == U_FLASH && lowerName.indexOf("spiffs") >= 0) ||
        (session->target == U_SPIFFS && lowerName.indexOf("firmware") >= 0)) {
      session->error = "Image filename does not match the selected target";
      return;
    }
    const esp_partition_t* partition = session->target == U_FLASH
        ? esp_ota_get_next_update_partition(nullptr)
        : esp_partition_find_first(ESP_PARTITION_TYPE_DATA,
                                   ESP_PARTITION_SUBTYPE_DATA_SPIFFS, nullptr);
    if (!partition) {
      session->error = "Update partition not found";
      return;
    }
    session->limit = partition->size;
    if (request->hasParam("filesize", true)) {
      const String& sizeText = request->getParam("filesize", true)->value();
      for (size_t i = 0; i < sizeText.length(); ++i) {
        if (!isDigit(sizeText[i])) {
          session->error = "Invalid image size";
          return;
        }
      }
      session->expected = static_cast<size_t>(sizeText.toInt());
    }
    const WebUpdateImageKind imageKind = session->target == U_FLASH
        ? WebUpdateImageKind::Firmware : WebUpdateImageKind::Filesystem;
    const WebUpdateValidation validation = validateWebUpdateStart(
        imageKind, data, len, session->expected, request->contentLength(),
        session->limit);
    if (validation != WebUpdateValidation::Ok) {
      session->error = webUpdateValidationError(validation, imageKind);
      return;
    }
    const UpdateTarget updateTarget = session->target == U_FLASH
        ? UpdateTarget::VoxOneFirmware : UpdateTarget::Filesystem;
    if (!beginUpdate(updateTarget, UpdatePhase::Preparing,
                     static_cast<uint32_t>(session->expected))) {
      session->error = "Another update is already running";
      return;
    }
    if (!systemOperationState.updateStarted()) {
      session->error = "Update already in progress";
      finishUpdate(updateTarget, UpdatePhase::Error, 1, session->error);
      return;
    }
    session->audioBlocked = true;
    if (!quiesceForUpdate()) {
      session->error = "Could not stop Bluetooth audio output";
      return;
    }
    setUpdateActivity(updateTarget, UpdateActivity::PreparingUpdate);
    transitionUiMode(UPDATING);
    const uint32_t stopStarted = millis();
    while (!systemOperationState.isRadioStopped() && millis() - stopStarted < 2000)
      delay(1);
    if (!systemOperationState.isRadioStopped()) {
      session->error = "Radio did not stop before update";
      return;
    }
    if (session->target == U_SPIFFS) {
      setUpdateActivity(updateTarget, UpdateActivity::BackingUpSettings);
      if (!backupWebUpdateData(session->error)) return;
      session->filesystemNeedsRecovery = true;
      systemOperationState.filesystemUnmounting();
      SPIFFS.end();
      Serial.println("##[UPDATE]# SPIFFS unmounted");
    }
    if (!Update.begin(session->expected ? session->expected : UPDATE_SIZE_UNKNOWN,
                      session->target)) {
      Serial.printf("Web Update begin failed: %s\n", Update.errorString());
      session->error = "Update.begin failed (see Serial)";
      return;
    }
    session->started = true;
    setUpdatePhase(updateTarget, UpdatePhase::Writing);
    setUpdateActivity(updateTarget, session->target == U_FLASH
        ? UpdateActivity::WritingFirmware : UpdateActivity::WritingFilesystem);
    Serial.printf("Web Update started: %s, %u bytes, limit %u\n",
                  session->target == U_FLASH ? "firmware" : "SPIFFS",
                  static_cast<unsigned>(session->expected),
                  static_cast<unsigned>(session->limit));
  }
  if (!session || session->error || !session->started) return;
  if (!webUpdateChunkFits(session->received, index, len, session->expected,
                          session->limit)) {
    session->error = "Invalid upload offset or image exceeds declared size";
    Update.abort();
    return;
  }
  if (len && Update.write(data, len) != len) {
    Serial.printf("Web Update write failed: %s\n", Update.errorString());
    session->error = "Update.write failed (see Serial)";
    Update.abort();
    return;
  }
  session->received += len;
  const UpdateTarget updateTarget = session->target == U_FLASH
      ? UpdateTarget::VoxOneFirmware : UpdateTarget::Filesystem;
  setUpdateProgress(updateTarget, static_cast<uint32_t>(index + len),
                    static_cast<uint32_t>(session->expected));
  if (final) {
    if (!webUpdateUploadComplete(session->received, session->expected)) {
      session->error = "Incomplete upload: image size differs";
      Update.abort();
    } else {
      setUpdatePhase(updateTarget, UpdatePhase::Verifying);
      setUpdateActivity(updateTarget, UpdateActivity::Verifying);
    }
    if (!session->error && !Update.end(session->expected == 0)) {
      Serial.printf("Web Update end failed: %s\n", Update.errorString());
      session->error = "Update.end failed (see Serial)";
    } else if (!session->error) {
      session->finished = true;
      finishUpdate(updateTarget, UpdatePhase::Success, 0, "Image finalized");
      Serial.printf("##[UPDATE]# upload complete: %u bytes\n", static_cast<unsigned>(index + len));
    }
    if (session->finished) activeUpdateRequest = nullptr;
  }
}

void handleUpload(AsyncWebServerRequest *request, String filename, size_t index, uint8_t *data, size_t len, bool final) {
  if (systemOperationState.blocksRequests() && request->url() != "/update") return;
  if(request->url()=="/update"){
    handleWebUpdateUpload(request, filename, index, data, len, final);
  }
#if VOXONE_BT_UPDATE_UPLOAD
  if (request->url() == "/update/bt")
    handleBtUpload(request, filename, index, data, len, final);
#endif
}

void onWsEvent(AsyncWebSocket *server, AsyncWebSocketClient *client, AwsEventType type, void *arg, uint8_t *data, size_t len) {
  switch (type) {
    case WS_EVT_CONNECT: {
      auto* request = static_cast<AsyncWebServerRequest*>(arg);
      if (voxone::security::securityHttpEnforcementEnabled()) {
        client->_tempObject = request ? request->_tempObject : nullptr;
        if (request) request->_tempObject = nullptr;
      }
      webSocketSessions.fetch_add(1);
      if (config.runtimeSnapshot().audioInfo) Serial.printf("[WEBSOCKET] client #%lu connected from %s\n", client->id(), config.ipToStr(client->remoteIP()));
      if (updateNetworkQuiescing.load()) {
        client->close(1001, "VoxOne restarting");
      } else if (webSocketClientAuthorization(
                     client, false, portMAX_DELAY) !=
                 WebSocketAuthorization::Authorized) {
        client->close(1008, "Unauthorized");
      }
      break;
    }
    case WS_EVT_DISCONNECT:
      if (config.runtimeSnapshot().audioInfo) Serial.printf("[WEBSOCKET] client #%lu disconnected\n", client->id());
      netserver.cancelClientRequests(client->id());
      if (auto* binding = webSocketBinding(client)) {
        voxone::security::SecuritySessionService::clearBinding(*binding);
        std::free(binding);
        client->_tempObject = nullptr;
      }
      webSocketSessions.fetch_sub(1);
      break;
    case WS_EVT_DATA: {
      const WebSocketAuthorization authorization =
          webSocketClientAuthorization(client, true, portMAX_DELAY);
      if (authorization == WebSocketAuthorization::Denied) {
        client->close(1008, "Session expired");
      } else if (authorization == WebSocketAuthorization::Authorized &&
                 !systemOperationState.blocksRequests() &&
                 !updateNetworkQuiescing.load()) {
        const auto* frame = static_cast<const AwsFrameInfo*>(arg);
        if (!frame || !frame->final || frame->index != 0 ||
            frame->len != len || frame->opcode != WS_TEXT) {
          client->close(1003, "Text frames only");
        } else {
          netserver.onWsMessage(arg, data, len, client->id());
        }
      }
      break;
    }
    case WS_EVT_PONG:
    case WS_EVT_ERROR:
      break;
  }
}
void handleNotFound(AsyncWebServerRequest * request) {
  if (systemOperationState.blocksRequests() &&
      !(request->method() == HTTP_POST && request->url() == "/update")) {
    request->send(503, "text/plain", "Update in progress");
    return;
  }
  if (request->method() == HTTP_GET) {
    const auto presentation = network.presentationSnapshot();
    const auto binding = voxone::first_boot::webBindingFor(presentation);
    if (voxone::first_boot::captivePortalRedirectAllowed(
            binding, true, request->url().c_str())) {
      String location = "http://";
      location += presentation.apAddress;
      location += "/";
      AsyncWebServerResponse* response = request->beginResponse(302);
      response->addHeader("Location", location);
      response->addHeader("Cache-Control", "no-store, max-age=0");
      request->send(response);
      return;
    }
  }
#if defined(HTTP_USER) && defined(HTTP_PASS)
  if(network.status == CONNECTED)
    if (request->url() == "/logout") {
      request->send(401);
      return;
    }
    if (!request->authenticate(HTTP_USER, HTTP_PASS)) {
      return request->requestAuthentication();
    }
#endif
  if(request->url()=="/emergency") { request->send_P(200, "text/html", emergency_form); return; }
  if (request->method() == HTTP_GET && request->url() == "/update.html") {
    if (config.currentWwwReady)
      request->redirect("/#update");
    else
      request->send_P(200, "text/html", emergency_form);
    return;
  }
  if (request->method() == HTTP_GET) {
    DBGVB("[%s] client ip=%s request of %s", __func__, config.ipToStr(request->client()->remoteIP()), request->url().c_str());
    if (strcmp(request->url().c_str(), PLAYLIST_PATH) == 0) {
      netserver.chunkedHtmlPage("application/octet-stream", request, request->url().c_str());
      return;
    }
  }// if (request->method() == HTTP_GET)
  
  if (request->method() == HTTP_POST) {
#if VOXONE_BT_UPDATE_UPLOAD
    if (request->url() == "/update/bt") {
      auto* session = static_cast<BtUploadSession*>(request->_tempObject);
      bool staged = session && session->staged && !session->error;
      if (staged) {
        portENTER_CRITICAL(&btUpdateMux);
        if (activeBtUploadRequest == request && !pendingBtImage && !activeBtImage &&
            !systemOperationState.blocksRequests() && !activeUpdateRequest) {
          pendingBtImage = session->image;
          session->image = nullptr;
          activeBtUploadRequest = nullptr;
          btStartError = nullptr;
          btUpdateSnapshot = BtFirmwareSender::Progress{};
        } else {
          staged = false;
          session->error = "Another update is already running";
        }
        portEXIT_CRITICAL(&btUpdateMux);
      }
      if (!staged && session) {
        portENTER_CRITICAL(&btUpdateMux);
        if (activeBtUploadRequest == request) activeBtUploadRequest = nullptr;
        portEXIT_CRITICAL(&btUpdateMux);
        delete session->image;
        session->image = nullptr;
      }
      const char* message = staged ? "STAGED" :
          (session && session->error ? session->error : "No valid VoxOneBT image received");
      AsyncWebServerResponse* response = request->beginResponse(
          staged ? 202 : 400, "text/plain", message);
      response->addHeader("Cache-Control", "no-store");
      request->send(response);
      return;
    }
#endif
    if(request->url()=="/update"){
#if defined(HTTP_USER) && defined(HTTP_PASS)
      if (network.status == CONNECTED && !request->authenticate(HTTP_USER, HTTP_PASS)) {
        cleanupFailedWebUpdate(request, false);
        request->requestAuthentication();
        return;
      }
#endif
      WebUpdateSession* session = static_cast<WebUpdateSession*>(request->_tempObject);
      const bool success = session && session->finished && !session->error;
      if (!success) cleanupFailedWebUpdate(request, false);
      const char* message = success ? "OK" :
          (session && session->error ? session->error : "No valid update image received");
      AsyncWebServerResponse *response = request->beginResponse(
          success ? 200 : 400, "text/plain", message);
      response->addHeader("Connection", "close");
      response->addHeader("Cache-Control", "no-store");
      request->send(response);
      return;
    }
  }// if (request->method() == HTTP_POST)
  
  Serial.print("Not Found: ");
  Serial.println(request->url());
  request->send(404, "text/plain", "Not found");
}

void handleVariablesJs(AsyncWebServerRequest *request) {
  const auto presentation = network.presentationSnapshot();
  const auto webBinding = voxone::first_boot::webBindingFor(presentation);
  const auto runtime = config.runtimeSnapshot();
  snprintf(
      netserver.nsBuf, sizeof(netserver.nsBuf),
      "var voxOneVersion='%s';\nvar voxOneChannel='%s';\n"
      "var voxOneBuild='%s';\nvar voxOneBaseVersion='%s';\n"
      "var voxOneProfile='%s';\n"
      "var voxOneAudioPath='%s';\nvar playMode='%s';\n",
      VOXONE_VERSION, VOXONE_BUILD_CHANNEL, VOXONE_BUILD_SHA, VOXONE_VERSION,
      VOXONE_BUILD_PROFILE,
      voxone::audio_path::apiName(static_cast<AudioPath>(runtime.audioPath)),
      webBinding.normalPanel ? "player" : "ap");
  AsyncWebServerResponse* response = request->beginResponse(
      200, "application/javascript", netserver.nsBuf);
  response->addHeader("Cache-Control", "no-store, max-age=0");
  request->send(response);
}

void handleIndex(AsyncWebServerRequest * request) {
  if (request->method() == HTTP_GET && request->url() == "/" &&
      securityRecoveryLoginRequired()) {
    sendSecurityRecoveryLogin(request);
    return;
  }
  if (systemOperationState.blocksRequests()) {
    request->send(503, "text/plain", "Update in progress");
    return;
  }
  const auto presentation = network.presentationSnapshot();
  const auto webBinding = voxone::first_boot::webBindingFor(presentation);
  if (request->url() == "/" && webBinding.wifiProvisioning) {
    if (request->method() == HTTP_GET) {
      if (webBinding.page == voxone::first_boot::WebPage::FirstBootSetup) {
        AsyncWebServerResponse* response = request->beginResponse_P(
            200, "text/html", first_boot_setup_html, firstBootTemplateValue);
        response->addHeader(
            "Cache-Control", "no-cache, max-age=0, must-revalidate");
        request->send(response);
        return;
      }
      AsyncWebServerResponse* response =
          request->beginResponse_P(200, "text/html", emptyfs_html);
      response->addHeader(
          "Cache-Control", "no-cache, max-age=0, must-revalidate");
      request->send(response);
      return;
    }
    if (request->method() == HTTP_POST) {
      if (webBinding.page == voxone::first_boot::WebPage::WifiRecovery &&
          request->arg("retry") == "saved" &&
          !request->hasArg("ssid") && !request->hasArg("pass")) {
        // Reuse the existing provisioning POST and its Host/Origin checks.
        // This adds no unauthenticated route and never reads or writes a
        // credential; possession of the protected Recovery AP is unchanged.
        request->send(200, "text/plain",
                      "Retrying saved Wi-Fi configuration. Restarting.");
        scheduleSystemRestart("SYSTEM");
        Serial.println(
            "##[BOOT]# Saved Wi-Fi retry requested; restart scheduled");
        return;
      }
      const String ssid = request->arg("ssid");
      const String password = request->arg("pass");
      if (!apWifiCredentialsValid(ssid.c_str(), password.c_str())) {
        request->send(400, "text/plain", "Invalid Wi-Fi credentials");
        return;
      }
      voxone::hardware::RuntimeHardwareConfig requestedHardware =
          voxone::hardware::runtimeHardwareConfig();
      const bool configureHardware =
          webBinding.page == voxone::first_boot::WebPage::FirstBootSetup;
      if (configureHardware) {
        if (!request->hasParam("display", true) ||
            !request->hasParam("input", true) ||
            !request->hasParam("audio", true)) {
          request->send(400, "text/plain", "Missing hardware selection");
          return;
        }
        const String& display = request->getParam("display", true)->value();
        const String& input = request->getParam("input", true)->value();
        const String& audio = request->getParam("audio", true)->value();
        if (!display.length() || display.length() > 31 || !input.length() ||
            input.length() > 15 || !audio.length() || audio.length() > 15) {
          request->send(400, "text/plain", "Invalid hardware selection");
          return;
        }
        const auto validation =
            voxone::hardware::makeRuntimeHardwareWebCandidate(
                voxone::hardware::runtimeHardwareConfig(),
                voxone::hardware::hardwareCapabilities(), display.c_str(),
                input.c_str(), audio.c_str(), requestedHardware);
        if (validation ==
            voxone::hardware::RuntimeHardwareValidation::Invalid) {
          request->send(400, "text/plain", "Invalid hardware selection");
          return;
        }
        if (validation ==
            voxone::hardware::RuntimeHardwareValidation::Unsupported) {
          request->send(422, "text/plain", "Unsupported hardware selection");
          return;
        }
      }

      voxone::configuration_mutation::Lease mutation(
          voxone::configuration_mutation::deviceCoordinator(),
          configureHardware
              ? voxone::configuration_mutation::Owner::FirstBoot
              : voxone::configuration_mutation::Owner::WifiRecovery);
      if (!mutation.acquired()) {
        request->send(409, "text/plain", "Configuration busy");
        return;
      }
      // Keep the global order identical to config-restore: configuration
      // mutation lease is acquired before SECURITY.
      SecurityRuntimeLock securityLock;
      if (!securityLock.locked()) {
        request->send(503, "text/plain", "Security service unavailable");
        return;
      }
      if (configureHardware) {
        const auto transactionResult =
            voxone::first_boot_transaction::commitDeviceFirstBootTransaction(
                requestedHardware, ssid.c_str(), password.c_str(),
                true);
        if (transactionResult !=
            voxone::first_boot_transaction::Result::Applied) {
          Serial.print("##[ERROR]# FIRST BOOT transaction failed result=");
          Serial.println(voxone::first_boot_transaction::resultName(
              transactionResult));
          request->send(
              transactionResult == voxone::first_boot_transaction::Result::
                                       SecurityUnavailable
                  ? 503
                  : 500,
              "text/plain", "Could not commit first-boot configuration");
          return;
        }
      } else {
        if (!config.saveWifiCredentials(ssid.c_str(), password.c_str())) {
          request->send(500, "text/plain", "Could not save Wi-Fi credentials");
          return;
        }
      }
      request->send(200, "text/plain", "Wi-Fi credentials saved. Restarting.");
      scheduleSystemRestart("SYSTEM");
      Serial.println("##[BOOT]# AP Wi-Fi credentials saved; restart scheduled");
      return;
    }
    request->send(405, "text/plain", "Method not allowed");
    return;
  }
  if (request->url() == "/" && !webBinding.normalPanel) {
    AsyncWebServerResponse* response = request->beginResponse(
        503, "text/plain", "Web interface unavailable during network transition");
    response->addHeader("Cache-Control", "no-store, max-age=0");
    response->addHeader("Retry-After", "1");
    request->send(response);
    return;
  }
  if(!config.currentWwwReady){
    Serial.print("Not Found: ");
    Serial.println(request->url());
    request->send(404, "text/plain", "Not found");
    return;
  } // end if(!config.currentWwwReady)
#if defined(HTTP_USER) && defined(HTTP_PASS)
  if(webBinding.normalPanel)
    if (!request->authenticate(HTTP_USER, HTTP_PASS)) {
      return request->requestAuthentication();
    }
#endif
  if (strcmp(request->url().c_str(), "/") == 0 && request->params() == 0) {
    AsyncWebServerResponse* response = request->beginResponse(302);
    response->addHeader("Location", "/voxone.html");
    response->addHeader(
        "Cache-Control", "no-cache, max-age=0, must-revalidate");
    request->send(response);
    return;
  }
  request->send(404, "text/plain", "Not found");
}

namespace {
constexpr uint32_t kWifiScanTimeoutMs = 15000;
constexpr int kWifiScanResultLimit = 32;
uint32_t wifiScanStartedAtMs = 0;

void beginWifiScan() {
  WiFi.scanDelete();
  wifiScanStartedAtMs = millis();
  (void)WiFi.scanNetworks(true, false);
}

void writeJsonString(AsyncResponseStream* response, const String& value) {
  response->print('"');
  for (size_t index = 0; index < value.length(); ++index) {
    const unsigned char ch = static_cast<unsigned char>(value[index]);
    if (ch == '"' || ch == '\\') {
      response->print('\\');
      response->print(static_cast<char>(ch));
    } else if (ch < 0x20) {
      char escaped[7];
      snprintf(escaped, sizeof(escaped), "\\u%04x", ch);
      response->print(escaped);
    } else {
      response->print(static_cast<char>(ch));
    }
  }
  response->print('"');
}
}

void handleWifiScan(AsyncWebServerRequest* request) {
  if (request->hasArg("refresh")) {
    beginWifiScan();
  }
  int result = WiFi.scanComplete();
  if (result == WIFI_SCAN_FAILED) {
    beginWifiScan();
    result = WIFI_SCAN_RUNNING;
  }
  if (result == WIFI_SCAN_RUNNING) {
    if (wifiScanStartedAtMs == 0) wifiScanStartedAtMs = millis();
    if (static_cast<uint32_t>(millis() - wifiScanStartedAtMs) >=
        kWifiScanTimeoutMs) {
      WiFi.scanDelete();
      wifiScanStartedAtMs = 0;
      request->send(504, "application/json; charset=utf-8",
                    "{\"status\":\"error\",\"error\":\"timeout\","
                    "\"networks\":[]}");
      return;
    }
    request->send(202, "application/json; charset=utf-8",
                  "{\"status\":\"scanning\",\"networks\":[]}");
    return;
  }
  wifiScanStartedAtMs = 0;

  AsyncResponseStream* response =
      request->beginResponseStream("application/json; charset=utf-8");
  response->addHeader("Cache-Control", "no-store, max-age=0");
  response->print("{\"status\":\"ready\",\"networks\":[");
  bool first = true;
  const int count = result < 0 ? 0 : result;
  int emitted = 0;
  char emittedSsids[kWifiScanResultLimit][33]{};
  for (int index = 0; index < count; ++index) {
    const String ssid = WiFi.SSID(index);
    if (!ssid.length()) continue;
    bool duplicate = false;
    for (int earlier = 0; earlier < emitted; ++earlier) {
      if (strcmp(emittedSsids[earlier], ssid.c_str()) == 0) {
        duplicate = true;
        break;
      }
    }
    if (duplicate) continue;
    if (emitted >= kWifiScanResultLimit) break;
    if (!first) response->print(',');
    first = false;
    strlcpy(emittedSsids[emitted], ssid.c_str(), sizeof(emittedSsids[emitted]));
    ++emitted;
    response->print("{\"ssid\":");
    writeJsonString(response, ssid);
    response->printf(",\"rssi\":%d,\"secure\":%s}", WiFi.RSSI(index),
                     WiFi.encryptionType(index) == WIFI_AUTH_OPEN
                         ? "false" : "true");
  }
  response->print("]}");
  request->send(response);
}
