// Device port of the Wi-Fi manager (VOX-GEN2-24, M4e): ESP-IDF station + configuration AP with
// the driver's NVS storage disabled (nvs_enable=0, WIFI_STORAGE_RAM): credentials are never read
// from or written to NVS (nvs.net80211 untouched; only the PHY calibration phy/cal_data may
// change). The AP runs as AP+STA with a DHCP server that offers itself as DNS and the captive
// DNS responder (net/captive_dns) bound to the AP address only - never on the LAN.
//
// Threads: driver events arrive on the event task and are queued; the owner drains them with
// drainEvents() under the same lock as every other WifiManager call (loop task, API lock). The
// link state for the audio and search tasks is lock-free (linkUp, linkIp).
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>

#include "net/wifi_manager.h"

namespace voxone::net::esp {

class EspWifiPort final : public WifiPort {
 public:
  bool start() override;
  bool connect(const WifiCredentials& c) override;
  void disconnect() override;
  bool startAp(const ApCredentials& ap, uint8_t channel) override;
  void stopAp() override;
  size_t apClients() override;
  bool startScan() override;
  void random(uint8_t* out, size_t n) override;
};

EspWifiPort& port();

// Delivers the queued driver events (and the scan records) to the manager.
void drainEvents(WifiManager& m, uint32_t nowMs);

bool linkUp();      // station has an IPv4 address (any task)
uint32_t linkIp();  // host order, 0 = none
int rssi();         // dBm of the associated AP, 0 = not associated
std::string ipText(uint32_t ip);  // dotted quad, "" for 0

struct DnsStats {
  uint32_t queries = 0;
  uint32_t answered = 0;
  bool running = false;
};
DnsStats dnsStats();

}  // namespace voxone::net::esp
