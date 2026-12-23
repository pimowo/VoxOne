// Wi-Fi station for the lab bench. Uses ESP-IDF directly with the driver's NVS storage
// disabled, so neither credentials nor GEN1 Wi-Fi settings are read from or written to NVS.
#pragma once

#include <string>

namespace voxone::net {

enum class WifiState { Off, Connecting, Connected, Failed };

const char* wifiStateId(WifiState s);

// Starts connecting in the background; false if the driver could not be started.
bool startWifi(const char* ssid, const char* psk);
WifiState wifiState();
std::string wifiIp();  // empty when not connected

}  // namespace voxone::net
