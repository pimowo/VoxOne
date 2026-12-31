#include "net/wifi_sta.h"

#include <esp_event.h>
#include <esp_netif.h>
#include <esp_timer.h>
#include <esp_wifi.h>

#include <atomic>
#include <cstdio>
#include <cstring>

namespace voxone::net {

namespace {

std::atomic<WifiState> gState{WifiState::Off};
std::atomic<uint32_t> gIp{0};
std::atomic<bool> gStarted{false};
std::atomic<bool> gHold{false};  // VXNET1 drop in progress: do not reconnect
esp_timer_handle_t gHoldTimer = nullptr;

void endHold(void*) {
  gHold = false;
  esp_wifi_connect();
}

void onEvent(void*, esp_event_base_t base, int32_t id, void* data) {
  if (base == WIFI_EVENT && (id == WIFI_EVENT_STA_START || id == WIFI_EVENT_STA_DISCONNECTED)) {
    gIp = 0;
    gState = WifiState::Connecting;
    if (!gHold) esp_wifi_connect();  // the driver retries on its own schedule; keep it simple on the bench
  } else if (base == IP_EVENT && id == IP_EVENT_STA_GOT_IP) {
    gIp = static_cast<const ip_event_got_ip_t*>(data)->ip_info.ip.addr;
    gState = WifiState::Connected;
  }
}

void wipe(void* p, size_t n) {
  volatile uint8_t* v = static_cast<volatile uint8_t*>(p);
  while (n--) *v++ = 0;
}

}  // namespace

const char* wifiStateId(WifiState s) {
  switch (s) {
    case WifiState::Off:
      return "off";
    case WifiState::Connecting:
      return "connecting";
    case WifiState::Connected:
      return "connected";
    case WifiState::Failed:
      return "failed";
  }
  return "unknown";
}

bool startWifi(const uint8_t* ssid, size_t ssidLen, const uint8_t* password, size_t passwordLen) {
  wifi_config_t sta = {};
  // ssid: 32 bytes without terminator allowed; password: 64 = raw hex PSK, no terminator needed.
  if (ssidLen == 0 || ssidLen > sizeof(sta.sta.ssid) || passwordLen > sizeof(sta.sta.password)) {
    gState = WifiState::Failed;
    return false;
  }
  std::memcpy(sta.sta.ssid, ssid, ssidLen);
  std::memcpy(sta.sta.password, password, passwordLen);

  wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
  cfg.nvs_enable = 0;  // never touch the (GEN1) Wi-Fi settings in NVS
  const esp_err_t loop = esp_event_loop_create_default();
  const bool ok = esp_netif_init() == ESP_OK && (loop == ESP_OK || loop == ESP_ERR_INVALID_STATE) &&
                  esp_netif_create_default_wifi_sta() != nullptr && esp_wifi_init(&cfg) == ESP_OK &&
                  esp_wifi_set_storage(WIFI_STORAGE_RAM) == ESP_OK &&
                  esp_event_handler_register(WIFI_EVENT, ESP_EVENT_ANY_ID, onEvent, nullptr) == ESP_OK &&
                  esp_event_handler_register(IP_EVENT, IP_EVENT_STA_GOT_IP, onEvent, nullptr) == ESP_OK &&
                  esp_wifi_set_mode(WIFI_MODE_STA) == ESP_OK &&
                  esp_wifi_set_config(WIFI_IF_STA, &sta) == ESP_OK && esp_wifi_start() == ESP_OK;
  wipe(&sta, sizeof(sta));  // the driver keeps its own RAM copy
  gState = ok ? WifiState::Connecting : WifiState::Failed;
  gStarted = ok;
  return ok;
}

bool dropWifi(uint32_t ms) {
  if (!gStarted || gHold || ms == 0) return false;
  if (gHoldTimer == nullptr) {
    esp_timer_create_args_t args = {};
    args.callback = endHold;
    args.name = "wifiDrop";
    if (esp_timer_create(&args, &gHoldTimer) != ESP_OK) return false;
  }
  gHold = true;
  gIp = 0;
  gState = WifiState::Connecting;
  esp_wifi_disconnect();
  if (esp_timer_start_once(gHoldTimer, static_cast<uint64_t>(ms) * 1000u) != ESP_OK) {
    endHold(nullptr);
    return false;
  }
  return true;
}

WifiState wifiState() { return gState; }

std::string wifiIp() {
  const uint32_t ip = gIp;
  if (ip == 0) return {};
  char buf[16];
  std::snprintf(buf, sizeof(buf), "%u.%u.%u.%u", static_cast<unsigned>(ip & 0xFF),
                static_cast<unsigned>((ip >> 8) & 0xFF), static_cast<unsigned>((ip >> 16) & 0xFF),
                static_cast<unsigned>(ip >> 24));
  return buf;
}

int wifiRssi() {
  if (wifiState() != WifiState::Connected) return 0;
  wifi_ap_record_t ap{};
  if (esp_wifi_sta_get_ap_info(&ap) != ESP_OK) return 0;
  return ap.rssi;
}

std::string wifiSsid() {
  if (wifiState() != WifiState::Connected) return {};
  wifi_ap_record_t ap{};
  if (esp_wifi_sta_get_ap_info(&ap) != ESP_OK) return {};
  const size_t n = strnlen(reinterpret_cast<const char*>(ap.ssid), sizeof(ap.ssid));
  return std::string(reinterpret_cast<const char*>(ap.ssid), n);
}

}  // namespace voxone::net
