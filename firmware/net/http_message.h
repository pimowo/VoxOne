// HTTP/1.x request and response as seen by the API router (M2c). Pure data: shared by the
// portable socket server (net/http_server), the head parser and host tests.
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace voxone::net {

struct HttpRequest {
  std::string method;  // upper-case token as received
  std::string path;    // target without the query string
  std::string query;   // after '?', without it ("" if none)
  bool http10 = false;  // HTTP/1.0 request line (the connection closes after the response)
  std::vector<std::pair<std::string, std::string>> headers;  // names lower-cased, values trimmed
  bool hasContentLength = false;
  size_t contentLength = 0;
  std::string body;   // filled only after the route accepted the head (preflight)
  uint32_t peer = 0;  // IPv4 address of the client, host byte order (rate limiting)
  uint32_t local = 0;  // local IPv4 address it arrived on (M4e: configuration AP vs LAN)

  // First header with this (lower-case) name, or nullptr.
  const std::string* header(const char* name) const {
    for (const auto& h : headers) {
      if (h.first == name) return &h.second;
    }
    return nullptr;
  }
};

struct HttpResponse {
  int status = 200;
  std::string contentType;
  std::string body;               // generated content, or
  const uint8_t* data = nullptr;  // static content (asset)
  size_t size = 0;
  std::vector<std::pair<std::string, std::string>> headers;
  // M4b: status 101 + upgrade hands the connection to the server's WebSocket table (headers
  // become the 101 head, no Content-Length); upgradeContext travels with it (session id: secret,
  // wiped by the server).
  bool upgrade = false;
  std::string upgradeContext;
};

const char* reasonPhrase(int status);

}  // namespace voxone::net
