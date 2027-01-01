// Network resources of API v2 (VOX-GEN2-24, M4e), on top of net::WifiManager:
//
// Configuration portal - only for a client on the configuration AP (the request arrived on the
// AP address while the AP is up). Everything else of the API and the panel is unreachable there:
//   GET  /                          portal page (web/portal/), its files by name
//   GET  /api/v2/onboarding         state, scan list, the portal CSRF token (per AP session)
//   POST /api/v2/onboarding/scan    start a scan (rate limited)
//   POST /api/v2/onboarding/connect {"ssid","password"}: try the network; saved only once it
//                                   gave an address (the password is never stored before)
//   POST /api/v2/onboarding/finish  close the AP soon after a success
// Any other path on the AP: GET/HEAD -> 302 to http://192.168.4.1/ (captive portal), else 404.
// A portal request needs Host = the AP address (no DNS rebinding); a POST also the portal token
// (x-csrf-token), Origin http://<AP address> when sent, Sec-Fetch-Site same-origin/none.
//
// Administrator (session; POST/PUT also CSRF + Origin, as every admin route):
//   GET  /api/v2/network            state, address, RSSI, SSID in use, last change, scan list
//   GET  /api/v2/network/scan       the scan list alone;  POST: start a scan
//   PUT  /api/v2/network/wifi       {"ssid","password"?,"open"?}: change the network with rollback
// No answer ever contains a password (saved, typed or of the AP).
#pragma once

#include <cstdint>
#include <functional>
#include <string>
#include <utility>

#include "api/api_v2.h"
#include "auth/crypto.h"
#include "net/http_message.h"
#include "net/wifi_manager.h"

namespace voxone::api {

constexpr size_t kNetworkBodyMax = 512;

class NetworkApi {
 public:
  // portalAddress: local address of the AP interface (host order); portalHost: the Host header
  // the portal answers ("192.168.4.1" on the device).
  NetworkApi(net::WifiManager& wifi, auth::RandomFill rng, uint32_t portalAddress, std::string portalHost);

  net::WifiManager& wifi() { return wifi_; }
  bool portalRequest(const net::HttpRequest& q) const;
  bool portalAccept(const net::HttpRequest& q, Response& err, size_t& maxBody);
  Response portalHandle(net::HttpRequest& q, uint32_t nowMs, const std::function<bool(const std::string&, Asset&)>& asset);

  std::string networkJson(uint32_t nowMs, int rssi) const;  // GET /api/v2/network
  std::string scanJson(uint32_t nowMs) const;
  Response scanStart(uint32_t nowMs);
  Response change(const class JsonObject& o, uint32_t nowMs);  // PUT /api/v2/network/wifi
  // Device: current RSSI (the manager has no driver access); host: 0.
  std::function<int()> rssi;
  // Non-secret events ("NET change ..."): the router passes Sources::event.
  std::function<void(const std::string&)> event;

  const std::string& portalHost() const { return host_; }
  // Host test server only: the portal listens on an ephemeral port known after bind.
  void setPortalHost(std::string host) { host_ = std::move(host); }

 private:
  const std::string& token();
  bool portalOrigin(const net::HttpRequest& q) const;

  net::WifiManager& wifi_;
  auth::RandomFill rng_;
  uint32_t address_;
  std::string host_;
  std::string token_;
  uint32_t tokenSession_ = 0;
};

// Shared response helpers of api_v2.cpp.
Response jsonResponse(int status, std::string body);
Response failResponse(int status, const char* code, const char* message, const char* reason = nullptr,
                      const char* field = nullptr);

}  // namespace voxone::api
