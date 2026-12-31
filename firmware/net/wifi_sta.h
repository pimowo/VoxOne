// Wi-Fi station for the lab bench. Uses ESP-IDF directly with the driver's NVS storage
// disabled, so neither credentials nor GEN1 Wi-Fi settings are read from or written to NVS.
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>

namespace voxone::net {

enum class WifiState { Off, Connecting, Connected, Failed };

const char* wifiStateId(WifiState s);

// Starts connecting in the background with credentials kept only in driver RAM
// (WIFI_STORAGE_RAM); false if they do not fit or the driver could not be started. The caller's
// buffers are not retained; the local copy is wiped. Call once per boot.
bool startWifi(const uint8_t* ssid, size_t ssidLen, const uint8_t* password, size_t passwordLen);
WifiState wifiState();
// Lab fault injection (VXNET1 drop): disconnects now, suppresses the automatic reconnect for
// `ms`, then reconnects with the RAM credentials. False when Wi-Fi was never started or a drop
// is already in progress.
bool dropWifi(uint32_t ms);
std::string wifiIp();  // empty when not connected
int wifiRssi();        // dBm of the associated AP, 0 when not connected
std::string wifiSsid();  // network name for the local INFORMACJE screen only (never logged)

}  // namespace voxone::net
