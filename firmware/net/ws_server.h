// WebSocket connections of the HTTP server (M4b, VOX-GEN2-14). Portable BSD sockets, the same
// code on the device (lwIP) and the host test server.
//
// A connection arrives here only after the HTTP layer answered the handshake: HttpServer hands
// over the socket together with the 101 response head (WsServer sends it) and any bytes the
// client already sent after its head. From then on the connection is no longer an HTTP
// connection: it never occupies one of the HTTP slots (ServerLimits::maxConnections) nor its
// socket budget (maxSockets). WebSockets have their own, small table (WsLimits::maxClients);
// a handshake beyond it is refused with 503 before the upgrade.
//
// Everything runs in the HTTP task, inside HttpServer::poll() (one select() for both): every
// socket is non-blocking, frames are parsed incrementally (ws_frame.h) with hard limits, nothing
// is allocated from a length announced by the client. Output per connection is bounded
// (outMax); the application sends only when the backlog is small (pending() <= outLowWater) and
// coalesces state instead of queueing it, so a client that does not read never grows memory:
// when its backlog cannot drain for stallMs, or would exceed outMax, the connection is closed
// with 4003. Keep-alive: a ping every pingMs; nothing received for idleMs closes with 4002.
//
// Closing: close() queues a close frame, then the server reads and discards input until the
// client's close frame or its TCP close (at most closeMs), then close(). No shutdown() and no
// SO_LINGER/RST (see the half-close note in http_server.cpp, VOX-GEN2-12). A client's close
// frame is answered with the same code. Unread input is always drained before close(), so lwIP
// sends FIN, not RST.
#pragma once

#include <sys/select.h>

#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include "net/ws_frame.h"

namespace voxone::net {

struct WsLimits {
  size_t maxClients = 4;        // open WebSockets (separate from the HTTP slots)
  size_t maxMessage = 512;      // client text message (all fragments)
  size_t outMax = 16384;        // bytes waiting to be sent per connection
  size_t outLowWater = 2048;    // the application sends updates only below this backlog
  uint32_t pingMs = 20000;      // server ping period
  uint32_t idleMs = 60000;      // no frame from the client (pong included) -> 4002
  uint32_t stallMs = 10000;     // backlog not drained for this long -> 4003
  uint32_t closeMs = 2000;      // closing handshake / drain, then close()
  uint32_t handshakeMs = 10000; // 101 head not sent within this -> drop
};

struct WsStats {
  uint32_t opened = 0;
  uint32_t closed = 0;
  uint32_t refusedFull = 0;  // adopt() while the table was full
  uint32_t messagesIn = 0;
  uint32_t messagesOut = 0;
  uint32_t bytesOut = 0;     // frames queued (payload + header)
  uint32_t pings = 0;
  uint32_t protocolErrors = 0;
  uint32_t slowClosed = 0;
  uint32_t idleClosed = 0;
  uint32_t openNow = 0;
  uint32_t openMax = 0;
  uint32_t backlogMax = 0;   // largest per-connection backlog seen (bytes)
};

class WsApp {
 public:
  virtual ~WsApp() = default;
  // A connection became open (101 queued). context = what the handshake attached (the session
  // id); it stays in WsServer for context().
  virtual void onOpen(uint32_t id, uint32_t nowMs) = 0;
  virtual void onText(uint32_t id, const std::string& text, uint32_t nowMs) = 0;
  // A valid ping or pong frame from the client of an open connection (M4c: session keep-alive).
  virtual void onControl(uint32_t id, uint32_t nowMs) {
    (void)id;
    (void)nowMs;
  }
  // Gone (any reason). code: the close code sent or received (0 = dropped without a frame).
  virtual void onClosed(uint32_t id, uint16_t code, const char* reason) = 0;
  // After every poll (sockets serviced): push state, check sessions.
  virtual void tick(uint32_t nowMs) = 0;
};

class WsServer {
 public:
  WsServer(WsLimits limits, std::function<uint32_t()> clockMs);
  ~WsServer();
  WsServer(const WsServer&) = delete;
  WsServer& operator=(const WsServer&) = delete;

  void attach(WsApp* app) { app_ = app; }
  bool full() const { return liveCount() >= limits_.maxClients; }
  size_t clients() const { return liveCount(); }
  size_t sockets() const { return conns_.size(); }
  const WsLimits& limits() const { return limits_; }
  const WsStats& stats() const { return stats_; }

  // Takes ownership of fd (also when it returns false: then fd is closed). head = the 101
  // response; early = bytes the client sent after its handshake head.
  bool adopt(int fd, uint32_t peer, std::string head, std::string early, std::string context, uint32_t nowMs);

  // Queues a text message. false: the connection is not open or the backlog would exceed outMax
  // (the connection is then closed with 4003).
  bool sendText(uint32_t id, const std::string& text);
  size_t pending(uint32_t id) const;  // bytes not yet sent (SIZE_MAX when unknown)
  void close(uint32_t id, uint16_t code, const char* reason);
  const std::string* context(uint32_t id) const;
  std::vector<uint32_t> openIds() const;

  // select() integration (called by HttpServer::poll).
  void fill(fd_set& rd, fd_set& wr, int& maxFd) const;
  void service(const fd_set* rd, const fd_set* wr, uint32_t now);

 private:
  enum class Phase : uint8_t { Open, Closing };
  struct Conn {
    uint32_t id = 0;
    int fd = -1;
    uint32_t peer = 0;
    Phase phase = Phase::Open;
    bool notified = false;     // onOpen called
    bool closeSent = false;    // our close frame queued
    bool closeReceived = false;
    uint16_t closeCode = 0;
    const char* closeReason = "";
    uint32_t openedMs = 0;
    uint32_t lastRxMs = 0;
    uint32_t lastPingMs = 0;
    uint32_t stalledSinceMs = 0;  // backlog > 0 and nothing sent since
    uint32_t closingSinceMs = 0;
    size_t headLeft = 0;  // bytes of the 101 head not yet sent
    std::string out;
    size_t sent = 0;
    std::string in;  // early bytes, then nothing (parsed as they arrive)
    std::string context;
    ws::FrameParser parser{512};
  };

  size_t liveCount() const;
  Conn* find(uint32_t id);
  const Conn* find(uint32_t id) const;
  bool queue(Conn& c, std::string frame);
  void beginClose(Conn& c, uint16_t code, const char* reason, uint32_t now);
  void drop(Conn& c, uint16_t code, const char* reason);
  void readFrom(Conn& c, uint32_t now);
  void handle(Conn& c, ws::ParseEvent& ev, uint32_t now);
  void writeTo(Conn& c, uint32_t now);

  WsLimits limits_;
  std::function<uint32_t()> clock_;
  WsApp* app_ = nullptr;
  uint32_t nextId_ = 0;
  std::vector<Conn> conns_;
  WsStats stats_;
};

}  // namespace voxone::net
