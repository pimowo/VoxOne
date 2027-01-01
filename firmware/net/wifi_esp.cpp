#include "net/wifi_esp.h"

#include <esp_event.h>
#include <esp_netif.h>
#include <esp_random.h>
#include <esp_wifi.h>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>
#include <freertos/task.h>
#include <lwip/sockets.h>

#include <atomic>
#include <cstdio>
#include <cstring>
#include <vector>

#include "auth/crypto.h"
#include "net/captive_dns.h"

namespace voxone::net::esp {

namespace {

enum class Ev : uint8_t { Associated, GotIp, LostIp, Disconnected, ScanDone };

struct Event {
  Ev type;
  uint16_t reason16;  // disconnect reason (wifi_err_reason_t)
  uint32_t ip;     // host order
  bool scanOk;
};

QueueHandle_t gQueue = nullptr;
esp_netif_t* gSta = nullptr;
esp_netif_t* gAp = nullptr;
std::atomic<uint32_t> gIp{0};
std::atomic<bool> gAssociated{false};
std::atomic<bool> gApUp{false};
bool gStarted = false;

// captive DNS
std::atomic<bool> gDnsRun{false};
std::atomic<bool> gDnsAlive{false};
std::atomic<uint32_t> gDnsQueries{0};
std::atomic<uint32_t> gDnsAnswered{0};
constexpr uint32_t kDnsStack = 3072;
constexpr uint32_t kApIp = WifiManager::kApAddress;
constexpr const char* kPortalUri = "http://192.168.4.1/";

void post(const Event& e) {
  if (gQueue != nullptr) xQueueSend(gQueue, &e, 0);  // full queue: the attempt window times out
}

void onEvent(void*, esp_event_base_t base, int32_t id, void* data) {
  Event e{};
  if (base == WIFI_EVENT) {
    switch (id) {
      case WIFI_EVENT_STA_CONNECTED:
        gAssociated = true;
        e.type = Ev::Associated;
        post(e);
        return;
      case WIFI_EVENT_STA_DISCONNECTED: {
        gAssociated = false;
        gIp = 0;
        e.type = Ev::Disconnected;
        e.reason16 = static_cast<const wifi_event_sta_disconnected_t*>(data)->reason;
        post(e);
        return;
      }
      case WIFI_EVENT_SCAN_DONE:
        e.type = Ev::ScanDone;
        e.scanOk = static_cast<const wifi_event_sta_scan_done_t*>(data)->status == 0;
        post(e);
        return;
      default:
        return;
    }
  }
  if (base == IP_EVENT && id == IP_EVENT_STA_GOT_IP) {
    const uint32_t ip = lwip_ntohl(static_cast<const ip_event_got_ip_t*>(data)->ip_info.ip.addr);
    gIp = ip;
    e.type = Ev::GotIp;
    e.ip = ip;
    post(e);
  } else if (base == IP_EVENT && id == IP_EVENT_STA_LOST_IP) {
    gIp = 0;
    e.type = Ev::LostIp;
    post(e);
  }
}

Disconnect classify(uint16_t r) {
  switch (r) {
    case WIFI_REASON_ASSOC_LEAVE:
      return Disconnect::Local;
    case WIFI_REASON_4WAY_HANDSHAKE_TIMEOUT:
    case WIFI_REASON_HANDSHAKE_TIMEOUT:
    case WIFI_REASON_AUTH_FAIL:
    case WIFI_REASON_MIC_FAILURE:
      return Disconnect::WrongPassword;
    case WIFI_REASON_NO_AP_FOUND:
    case WIFI_REASON_NO_AP_FOUND_W_COMPATIBLE_SECURITY:
    case WIFI_REASON_NO_AP_FOUND_IN_AUTHMODE_THRESHOLD:
    case WIFI_REASON_NO_AP_FOUND_IN_RSSI_THRESHOLD:
      return Disconnect::NotFound;
    default:
      return Disconnect::Other;
  }
}

Security security(wifi_auth_mode_t m, bool& wpa3) {
  wpa3 = false;
  switch (m) {
    case WIFI_AUTH_OPEN:
    case WIFI_AUTH_OWE:
      return Security::Open;
    case WIFI_AUTH_WEP:
      return Security::Wep;
    case WIFI_AUTH_WPA_PSK:
    case WIFI_AUTH_WPA2_PSK:
    case WIFI_AUTH_WPA_WPA2_PSK:
      return Security::Personal;
    case WIFI_AUTH_WPA3_PSK:
    case WIFI_AUTH_WPA2_WPA3_PSK:
      wpa3 = true;
      return Security::Personal;
    case WIFI_AUTH_WPA2_ENTERPRISE:
    case WIFI_AUTH_WPA3_ENTERPRISE:
    case WIFI_AUTH_WPA2_WPA3_ENTERPRISE:
    case WIFI_AUTH_WPA3_ENT_192:
      return Security::Enterprise;
    default:
      return Security::Unknown;
  }
}

void readScan(WifiManager& m, bool ok, uint32_t now) {
  uint16_t n = 0;
  if (!ok || esp_wifi_scan_get_ap_num(&n) != ESP_OK) {
    esp_wifi_clear_ap_list();
    m.onScanFailed(now);
    return;
  }
  if (n > 32) n = 32;
  std::vector<wifi_ap_record_t> recs(n);
  if (n > 0 && esp_wifi_scan_get_ap_records(&n, recs.data()) != ESP_OK) {
    esp_wifi_clear_ap_list();
    m.onScanFailed(now);
    return;
  }
  std::vector<ScanEntry> out;
  out.reserve(n);
  for (uint16_t i = 0; i < n; ++i) {
    ScanEntry e;
    const size_t len = strnlen(reinterpret_cast<const char*>(recs[i].ssid), sizeof(recs[i].ssid));
    e.ssid.assign(reinterpret_cast<const char*>(recs[i].ssid), len);
    e.rssi = recs[i].rssi;
    e.channel = recs[i].primary;
    e.security = security(recs[i].authmode, e.wpa3);
    out.push_back(std::move(e));
  }
  m.onScanDone(std::move(out), now);
}

void dnsTask(void*) {
  const int fd = lwip_socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
  if (fd >= 0) {
    sockaddr_in a{};
    a.sin_family = AF_INET;
    a.sin_port = lwip_htons(53);
    a.sin_addr.s_addr = lwip_htonl(kApIp);  // the AP address only, never the LAN interface
    timeval tv{0, 250000};
    lwip_setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
    if (lwip_bind(fd, reinterpret_cast<sockaddr*>(&a), sizeof(a)) == 0) {
      uint8_t in[dns::kMaxPacket];
      uint8_t out[dns::kMaxPacket];
      while (gDnsRun) {
        sockaddr_in from{};
        socklen_t fl = sizeof(from);
        const int n = lwip_recvfrom(fd, in, sizeof(in), 0, reinterpret_cast<sockaddr*>(&from), &fl);
        if (n <= 0) continue;
        ++gDnsQueries;
        const size_t r = dns::answer(in, static_cast<size_t>(n), kApIp, out, sizeof(out));
        if (r > 0 && lwip_sendto(fd, out, r, 0, reinterpret_cast<sockaddr*>(&from), fl) > 0) ++gDnsAnswered;
      }
    }
    lwip_close(fd);
  }
  gDnsAlive = false;
  vTaskDelete(nullptr);
}

void dnsStart() {
  if (gDnsAlive && gDnsRun) return;
  for (int i = 0; i < 40 && gDnsAlive; ++i) vTaskDelay(pdMS_TO_TICKS(10));  // a stop still finishing
  if (gDnsAlive) return;
  gDnsRun = true;
  gDnsAlive = true;
  if (xTaskCreatePinnedToCore(dnsTask, "dns", kDnsStack, nullptr, 1, nullptr, 0) != pdPASS) {
    gDnsAlive = false;
    gDnsRun = false;
  }
}

void dnsStop() { gDnsRun = false; }  // the task leaves within its 250 ms receive timeout

void configureApDhcp() {
  // DHCP offers the AP address as DNS (captive DNS) and the RFC 8910 captive portal URI.
  esp_netif_dhcps_stop(gAp);
  esp_netif_dns_info_t dnsInfo = {};
  dnsInfo.ip.type = ESP_IPADDR_TYPE_V4;
  dnsInfo.ip.u_addr.ip4.addr = lwip_htonl(kApIp);
  esp_netif_set_dns_info(gAp, ESP_NETIF_DNS_MAIN, &dnsInfo);
  uint8_t offer = 0x02;  // OFFER_DNS (lwip dhcpserver)
  esp_netif_dhcps_option(gAp, ESP_NETIF_OP_SET, ESP_NETIF_DOMAIN_NAME_SERVER, &offer, sizeof(offer));
  esp_netif_dhcps_option(gAp, ESP_NETIF_OP_SET, ESP_NETIF_CAPTIVEPORTAL_URI, const_cast<char*>(kPortalUri),
                         std::strlen(kPortalUri));
  esp_netif_dhcps_start(gAp);
}

}  // namespace

bool EspWifiPort::start() {
  if (gStarted) return true;
  if (gQueue == nullptr) gQueue = xQueueCreate(16, sizeof(Event));
  if (gQueue == nullptr) return false;
  wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
  cfg.nvs_enable = 0;  // never read or write Wi-Fi settings / credentials in NVS
  const esp_err_t loop = esp_event_loop_create_default();
  if (esp_netif_init() != ESP_OK || !(loop == ESP_OK || loop == ESP_ERR_INVALID_STATE)) return false;
  if (gSta == nullptr) gSta = esp_netif_create_default_wifi_sta();
  if (gAp == nullptr) gAp = esp_netif_create_default_wifi_ap();
  const bool ok = gSta != nullptr && gAp != nullptr && esp_wifi_init(&cfg) == ESP_OK &&
                  esp_wifi_set_storage(WIFI_STORAGE_RAM) == ESP_OK &&
                  esp_event_handler_register(WIFI_EVENT, ESP_EVENT_ANY_ID, onEvent, nullptr) == ESP_OK &&
                  esp_event_handler_register(IP_EVENT, IP_EVENT_STA_GOT_IP, onEvent, nullptr) == ESP_OK &&
                  esp_event_handler_register(IP_EVENT, IP_EVENT_STA_LOST_IP, onEvent, nullptr) == ESP_OK &&
                  esp_wifi_set_mode(WIFI_MODE_STA) == ESP_OK && esp_wifi_start() == ESP_OK;
  gStarted = ok;
  return ok;
}

bool EspWifiPort::connect(const WifiCredentials& c) {
  wifi_config_t sta = {};
  if (c.ssid.empty() || c.ssid.size() > sizeof(sta.sta.ssid) || c.password.size() > sizeof(sta.sta.password)) {
    return false;
  }
  std::memcpy(sta.sta.ssid, c.ssid.data(), c.ssid.size());
  std::memcpy(sta.sta.password, c.password.data(), c.password.size());
  // A network with a password is never joined below WPA2 (no WEP/WPA-TKIP downgrade); WPA3-SAE
  // and PMF are used when the AP offers them.
  sta.sta.threshold.authmode = c.password.empty() ? WIFI_AUTH_OPEN : WIFI_AUTH_WPA2_PSK;
  sta.sta.pmf_cfg.capable = true;
  sta.sta.pmf_cfg.required = false;
  sta.sta.sae_pwe_h2e = WPA3_SAE_PWE_BOTH;
  esp_wifi_disconnect();  // a running attempt / association ends first (reason ASSOC_LEAVE)
  const bool ok = esp_wifi_set_config(WIFI_IF_STA, &sta) == ESP_OK && esp_wifi_connect() == ESP_OK;
  auth::secureWipe(&sta, sizeof(sta));  // the driver keeps its own RAM copy
  return ok;
}

void EspWifiPort::disconnect() {
  esp_wifi_disconnect();
  gIp = 0;
}

bool EspWifiPort::startAp(const ApCredentials& ap, uint8_t channel) {
  wifi_config_t cfg = {};
  if (ap.ssid.size() > sizeof(cfg.ap.ssid) || ap.password.size() < 8 || ap.password.size() > 63) return false;
  std::memcpy(cfg.ap.ssid, ap.ssid.data(), ap.ssid.size());
  cfg.ap.ssid_len = static_cast<uint8_t>(ap.ssid.size());
  std::memcpy(cfg.ap.password, ap.password.data(), ap.password.size());
  cfg.ap.channel = channel;
  cfg.ap.authmode = WIFI_AUTH_WPA2_PSK;
  cfg.ap.pairwise_cipher = WIFI_CIPHER_TYPE_CCMP;
  cfg.ap.max_connection = 2;
  cfg.ap.beacon_interval = 100;
  cfg.ap.pmf_cfg.required = false;
  const bool ok = esp_wifi_set_mode(WIFI_MODE_APSTA) == ESP_OK && esp_wifi_set_config(WIFI_IF_AP, &cfg) == ESP_OK;
  auth::secureWipe(&cfg, sizeof(cfg));
  if (!ok) {
    esp_wifi_set_mode(WIFI_MODE_STA);
    return false;
  }
  configureApDhcp();
  gApUp = true;
  dnsStart();
  return true;
}

void EspWifiPort::stopAp() {
  dnsStop();
  gApUp = false;
  esp_wifi_set_mode(WIFI_MODE_STA);  // the AP and its clients go; the station stays as it is
}

size_t EspWifiPort::apClients() {
  if (!gApUp) return 0;
  wifi_sta_list_t list = {};
  if (esp_wifi_ap_get_sta_list(&list) != ESP_OK) return 0;
  return static_cast<size_t>(list.num);
}

bool EspWifiPort::startScan() {
  wifi_scan_config_t sc = {};
  sc.show_hidden = false;
  sc.scan_type = WIFI_SCAN_TYPE_ACTIVE;
  sc.scan_time.active.min = 60;
  sc.scan_time.active.max = 120;  // per channel; short so an AP client keeps its link
  return esp_wifi_scan_start(&sc, false) == ESP_OK;
}

void EspWifiPort::random(uint8_t* out, size_t n) { esp_fill_random(out, n); }

EspWifiPort& port() {
  static EspWifiPort p;
  return p;
}

void drainEvents(WifiManager& m, uint32_t nowMs) {
  if (gQueue == nullptr) return;
  Event e;
  int n = 0;
  while (n++ < 16 && xQueueReceive(gQueue, &e, 0) == pdTRUE) {
    switch (e.type) {
      case Ev::Associated:
        m.onAssociated(nowMs);
        break;
      case Ev::GotIp:
        m.onGotIp(e.ip, nowMs);
        break;
      case Ev::LostIp:
        break;  // a disconnect follows (or DHCP renews): the manager acts on that
      case Ev::Disconnected:
        m.onDisconnected(classify(e.reason16), nowMs);
        break;
      case Ev::ScanDone:
        readScan(m, e.scanOk, nowMs);
        break;
    }
  }
}

bool linkUp() { return gIp != 0; }
uint32_t linkIp() { return gIp; }

int rssi() {
  if (!gAssociated || gIp == 0) return 0;
  wifi_ap_record_t ap{};
  if (esp_wifi_sta_get_ap_info(&ap) != ESP_OK) return 0;
  return ap.rssi;
}

std::string ipText(uint32_t ip) {
  if (ip == 0) return {};
  char buf[16];
  std::snprintf(buf, sizeof(buf), "%u.%u.%u.%u", static_cast<unsigned>(ip >> 24), static_cast<unsigned>((ip >> 16) & 0xFF),
                static_cast<unsigned>((ip >> 8) & 0xFF), static_cast<unsigned>(ip & 0xFF));
  return buf;
}

DnsStats dnsStats() { return DnsStats{gDnsQueries, gDnsAnswered, gDnsAlive}; }

}  // namespace voxone::net::esp
