#include "net/http_server.h"

#include <WebServer.h>

namespace voxone::net {

namespace {

WebServer* gServer = nullptr;
const api::Sources* gSources = nullptr;

void serve() {
  const std::string method = gServer->method() == HTTP_GET ? "GET" : "OTHER";
  const api::Response r = api::handle(*gSources, method, gServer->uri().c_str());
  for (const auto& h : r.headers) gServer->sendHeader(h.first.c_str(), h.second.c_str());
  if (r.data != nullptr) {
    gServer->send_P(r.status, r.contentType.c_str(), reinterpret_cast<const char*>(r.data), r.size);
  } else {
    gServer->send(r.status, r.contentType.c_str(), String(r.body.c_str()));
  }
}

}  // namespace

void startHttp(const api::Sources& sources) {
  gSources = &sources;
  static WebServer server(80);
  gServer = &server;
  server.onNotFound(serve);  // no per-path handlers: the router owns all paths and methods
  server.begin();
}

void pollHttp() {
  if (gServer != nullptr) gServer->handleClient();
}

}  // namespace voxone::net
