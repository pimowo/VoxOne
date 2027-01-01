// Portable HTTP/1.x server on BSD sockets (M2c): the same code runs on the device (lwIP) and on
// the host (test server). It replaces the Arduino WebServer, which parsed and buffered request
// bodies before routing and logged errors for rejected methods.
//
// Per request: the head is buffered up to kMaxHeadBytes and parsed; the handler then accepts the
// head (route, method, auth, Content-Type, size) or answers it at once. Only an accepted body,
// bounded by the handler's limit, is read.
//
// Connections (G2-HTTP, VOX-GEN2-12): HTTP/1.1 connections are persistent (keep-alive). After a
// response the server waits for the next request on the same connection, one at a time, until
// the client sends "Connection: close", closes, stays idle for idleTimeoutMs or reaches
// maxRequestsPerConnection. HTTP/1.0 requests, "Connection: close", every response the server
// generates itself (400/408/413/414/431/501/505/503) and every rejection after the head
// (unread body) close the connection: after the answer the rest of the input is discarded until
// the client closes, for at most drainMs/drainBytes (never stored), then the socket is closed, so
// the client sees the answer instead of a reset. No half-close (see startClose()). A client that
// closes first leaves no TIME_WAIT on the server side.
//
// Limits: at most maxConnections connections are served at once; up to maxQueued further
// accepted connections wait (not read) for a slot for at most queueTimeoutMs, then get 503 with
// Retry-After. A waiting connection first reclaims the longest idle keep-alive connection (idle
// for at least reclaimIdleMs, so an active poller keeps its connection). At
// most maxSockets sockets in total (served, waiting, closing). Every poll accepts all pending
// connections (VOX-GEN2-17: one accept per poll let a burst fill lwIP's listen backlog of 4, and
// lwIP drops further SYNs silently, so the client retried after 1 s, 3 s, ...). When maxSockets
// are in use, up to rejectSockets more connections are accepted only to get an immediate 503 with
// Retry-After (not read, then drained and closed), so an overloaded server answers at once instead
// of leaving the client in the backlog. Beyond that the listen socket is not watched until a socket
// frees (bounded by the timeouts below). With a socket budget (setSocketBudget) nothing is
// accepted while the whole stack has socketReserve or fewer free sockets. Deadlines:
// requestTimeoutMs from the first byte of a request to its complete head and body (408),
// responseTimeoutMs to send the response, idleTimeoutMs for a connection without any request
// byte (silent close). Every socket is non-blocking; a slow client never delays the others.
// The server never logs requests or their contents.
#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include "net/http_message.h"
#include "net/ws_server.h"

namespace voxone::net {

class HttpHandler {
 public:
  virtual ~HttpHandler() = default;
  // After the head. true: read up to maxBody bytes of body, then handle(). false: send err.
  virtual bool accept(const HttpRequest& head, HttpResponse& err, size_t& maxBody) = 0;
  virtual HttpResponse handle(HttpRequest& request) = 0;
  // Responses for errors detected by the server itself (400, 408, 413, 414, 431, 501, 503, 505).
  virtual HttpResponse error(int status) = 0;
};

struct ServerLimits {
  size_t maxConnections = 4;           // served at once (head, body, response)
  size_t maxQueued = 2;                // accepted, waiting for a slot
  size_t maxSockets = 8;               // all sockets incl. waiting and closing ones
  size_t rejectSockets = 1;            // beyond maxSockets: accepted only for an immediate 503
  size_t acceptBurst = 8;              // accepts per poll at most
  int socketReserve = 0;               // free sockets of the whole stack kept for others (budget)
  uint32_t requestTimeoutMs = 5000;    // first request byte -> complete head and body (408)
  uint32_t responseTimeoutMs = 10000;  // response fully sent
  uint32_t idleTimeoutMs = 5000;       // no request byte on a new or kept-alive connection
  uint32_t queueTimeoutMs = 2000;      // waiting for a slot, then 503
  uint32_t reclaimIdleMs = 1000;       // a kept-alive connection idle this long may give its slot
  uint32_t maxRequestsPerConnection = 1000;
  uint32_t drainMs = 500;              // discard input after a closing response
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
  uint32_t reused = 0;       // requests on a kept-alive connection (not its first)
  uint32_t queued = 0;       // connections that had to wait for a slot
  uint32_t busy = 0;         // 503 after queueTimeoutMs
  uint32_t evicted = 0;      // idle keep-alive connections closed to make room
  uint32_t idleClosed = 0;   // closed by idleTimeoutMs or maxRequestsPerConnection
  uint32_t peerClosed = 0;   // the client closed first
  uint32_t openNow = 0;      // sockets held after the last poll (all phases)
  uint32_t servingNow = 0;   // connections in a slot after the last poll
  uint32_t queuedNow = 0;
  uint32_t openMax = 0;
  uint32_t upgrades = 0;  // connections handed to the WebSocket table (M4b)
  uint32_t fullPolls = 0;  // polls that did not watch the listen socket (no socket left)
  uint32_t rejectedFull = 0;  // immediate 503: all maxSockets in use (also counted in busy)
  uint32_t budgetPolls = 0;   // polls that did not watch the listen socket: socketReserve reached
  uint32_t acceptNoSocket = 0;  // accept() failed with ENFILE/EMFILE (the stack's socket table full)
};

// Maxima since the previous takeWindow() (VOX-GEN2-17 diagnostics). The server task writes them,
// another task may take them; every field is one atomic word.
struct WindowStats {
  uint32_t pollMaxMs = 0;       // one poll() after select: every connection advanced once
  uint32_t handleMaxMs = 0;     // one handler call (router, under the API lock)
  uint32_t firstByteMaxMs = 0;  // accept -> first request byte read (includes the queue wait)
  uint32_t firstDoneMaxMs = 0;  // accept -> first response fully sent
  uint32_t queuedMaxMs = 0;     // accepted connection waiting for a slot
};

class HttpServer {
 public:
  HttpServer(HttpHandler& handler, std::function<uint32_t()> clockMs, ServerLimits limits = {});
  ~HttpServer();
  HttpServer(const HttpServer&) = delete;
  HttpServer& operator=(const HttpServer&) = delete;

  // port 0 = any free port (host tests); loopbackOnly binds 127.0.0.1.
  bool begin(uint16_t port, bool loopbackOnly);
  // Bound to one local IPv4 address (host order); host tests run an "AP" and a "LAN" server.
  bool beginAddress(uint32_t address, uint16_t port);
  uint16_t port() const { return port_; }
  // M4b: WebSocket table served in the same poll (same select, same task). Upgraded connections
  // leave the HTTP table: they hold no HTTP slot and do not count against maxSockets.
  void attachWebSocket(WsServer* ws) { ws_ = ws; }
  // VOX-GEN2-17: free sockets of the whole network stack (device: lwIP). A connection is accepted
  // only while more than limits.socketReserve are free; otherwise it stays in the listen backlog
  // (its SYN may be retried by the client) instead of taking a socket the audio stream or the
  // search needs, or failing in accept() with ENFILE (reset). Unset: no global budget.
  void setSocketBudget(std::function<int()> freeSockets) { freeSockets_ = std::move(freeSockets); }
  // Waits up to waitMs for socket activity, then advances every connection.
  void poll(uint32_t waitMs);
  size_t connections() const;
  const ServerStats& stats() const { return stats_; }
  const ServerLimits& limits() const { return limits_; }
  WindowStats takeWindow();

 private:
  // Queued: accepted, not read. Idle: in a slot, no byte of the next request yet. Head/Body:
  // reading a request. Write: sending. Drain: half-closed, discarding input until the client
  // closes or drainMs.
  enum class Phase : uint8_t { Queued, Idle, Head, Body, Write, Drain };
  struct Conn {
    int fd = -1;
    uint32_t peer = 0;
    uint32_t local = 0;  // local address the connection arrived on (AP or LAN interface)
    uint32_t sinceMs = 0;  // start of the current phase (its deadline)
    uint32_t seq = 0;      // accept order (queue fairness)
    uint32_t acceptMs = 0;  // accept time (window statistics)
    Phase phase = Phase::Idle;
    bool keepAlive = false;  // the response being sent keeps the connection
    bool busy = false;       // a 503 to a connection that never got a slot
    uint32_t requests = 0;   // completed responses on this connection
    std::string in;          // head bytes, then bytes of a pipelined next request
    HttpRequest req;
    size_t maxBody = 0;
    std::string out;
    const uint8_t* data = nullptr;
    size_t dataSize = 0;
    size_t sent = 0;
    size_t drained = 0;
  };

  bool acceptOne(uint32_t now);
  bool canAccept() const;  // table and global socket budget
  void schedule(uint32_t now);
  void service(Conn& c, bool readable, bool writable, uint32_t now);
  void readRequest(Conn& c, uint32_t now);
  void onHead(Conn& c, uint32_t now);
  void finishRequest(Conn& c, uint32_t now);
  void upgrade(Conn& c, HttpResponse& r, uint32_t now);
  void respond(Conn& c, const HttpResponse& r, uint32_t now, bool keepAlive);
  void afterResponse(Conn& c, uint32_t now);
  void startClose(Conn& c, uint32_t now);
  void closeConn(Conn& c);
  void resetRequest(Conn& c);
  bool serving(const Conn& c) const;

  HttpHandler& handler_;
  std::function<uint32_t()> clock_;
  ServerLimits limits_;
  int listenFd_ = -1;
  uint16_t port_ = 0;
  uint32_t seq_ = 0;
  std::vector<Conn> conns_;
  ServerStats stats_;
  WsServer* ws_ = nullptr;
  std::function<int()> freeSockets_;
  std::atomic<uint32_t> winPoll_{0}, winHandle_{0}, winFirstByte_{0}, winFirstDone_{0}, winQueued_{0};
};

// Connection decision for a fully read request: HTTP/1.1 keeps unless "Connection: close";
// HTTP/1.0 always closes. Exposed for tests.
bool requestKeepsAlive(const HttpRequest& r);

}  // namespace voxone::net
