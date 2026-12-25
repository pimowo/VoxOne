// Portable HTTP/1.x server on BSD sockets (M2c): the same code runs on the device (lwIP) and on
// the host (test server). It replaces the Arduino WebServer, which parsed and buffered request
// bodies before routing and logged errors for rejected methods.
//
// Per connection: the head is buffered up to kMaxHeadBytes and parsed; the handler then accepts
// the head (route, method, auth, Content-Type, size) or answers it at once. Only an accepted body,
// bounded by the handler's limit, is read. Every response is "Connection: close"; afterwards the
// rest of the input is discarded for a short time (never stored) so the client sees the answer
// instead of a reset. Slow clients: an absolute deadline for head + body and for the response, and
// at most maxConnections at once (further connections wait in the listen backlog).
// The server never logs requests or their contents.
#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include "net/http_message.h"

namespace voxone::net {

class HttpHandler {
 public:
  virtual ~HttpHandler() = default;
  // After the head. true: read up to maxBody bytes of body, then handle(). false: send err.
  virtual bool accept(const HttpRequest& head, HttpResponse& err, size_t& maxBody) = 0;
  virtual HttpResponse handle(HttpRequest& request) = 0;
  // Responses for errors detected by the server itself (400, 408, 413, 414, 431, 501, 505).
  virtual HttpResponse error(int status) = 0;
};

struct ServerLimits {
  size_t maxConnections = 4;
  uint32_t requestTimeoutMs = 5000;   // accept -> complete head and body
  uint32_t responseTimeoutMs = 10000; // response fully sent
  uint32_t drainMs = 500;             // discard input after the response
  size_t drainBytes = 64 * 1024;
};

struct ServerStats {
  uint32_t accepted = 0;
  uint32_t served = 0;     // handle() calls
  uint32_t rejected = 0;   // answered after the head without reading the body
  uint32_t timeouts = 0;   // 408 or response deadline
  uint32_t malformed = 0;  // parser errors
  uint32_t acceptErrors = 0;  // accept() failed although the listen socket was readable
  int lastAcceptErrno = 0;
  uint32_t selectErrors = 0;
};

class HttpServer {
 public:
  HttpServer(HttpHandler& handler, std::function<uint32_t()> clockMs, ServerLimits limits = {});
  ~HttpServer();
  HttpServer(const HttpServer&) = delete;
  HttpServer& operator=(const HttpServer&) = delete;

  // port 0 = any free port (host tests); loopbackOnly binds 127.0.0.1.
  bool begin(uint16_t port, bool loopbackOnly);
  uint16_t port() const { return port_; }
  // Waits up to waitMs for socket activity, then advances every connection.
  void poll(uint32_t waitMs);
  size_t connections() const;
  const ServerStats& stats() const { return stats_; }

 private:
  enum class Phase : uint8_t { Head, Body, Write, Drain };
  struct Conn {
    int fd = -1;
    uint32_t peer = 0;
    uint32_t startMs = 0;
    Phase phase = Phase::Head;
    std::string in;
    HttpRequest req;
    size_t maxBody = 0;
    std::string out;
    const uint8_t* data = nullptr;
    size_t dataSize = 0;
    size_t sent = 0;
    size_t drained = 0;
  };

  void acceptOne(uint32_t now);
  void service(Conn& c, bool readable, bool writable, uint32_t now);
  void onHead(Conn& c, uint32_t now);
  void respond(Conn& c, const HttpResponse& r, uint32_t now);
  void closeConn(Conn& c);

  HttpHandler& handler_;
  std::function<uint32_t()> clock_;
  ServerLimits limits_;
  int listenFd_ = -1;
  uint16_t port_ = 0;
  std::vector<Conn> conns_;
  ServerStats stats_;
};

}  // namespace voxone::net
