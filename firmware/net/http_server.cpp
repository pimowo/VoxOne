#include "net/http_server.h"

#include <arpa/inet.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <unistd.h>

#include <cerrno>
#include <utility>

#include "net/http_parser.h"

#ifndef MSG_NOSIGNAL
#define MSG_NOSIGNAL 0
#endif

namespace voxone::net {

namespace {

constexpr size_t kChunk = 512;

bool wouldBlock() { return errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR; }

uint32_t elapsed(uint32_t now, uint32_t then) { return now - then; }

void raise(std::atomic<uint32_t>& a, uint32_t v) {
  uint32_t cur = a.load(std::memory_order_relaxed);
  while (v > cur && !a.compare_exchange_weak(cur, v, std::memory_order_relaxed)) {
  }
}

// Request bytes may hold a password or a session cookie: zero buffers before they are released
// or reused.
void wipe(void* p, size_t n) {
  volatile char* v = static_cast<volatile char*>(p);
  while (n--) *v++ = 0;
}
void wipe(std::string& s) {
  if (!s.empty()) wipe(&s[0], s.size());
  s.clear();
}

struct ScratchBuffer {
  char data[kChunk];
  ~ScratchBuffer() { wipe(data, sizeof(data)); }
};

void setNonBlocking(int fd) {
  const int flags = ::fcntl(fd, F_GETFL, 0);
  ::fcntl(fd, F_SETFL, (flags < 0 ? 0 : flags) | O_NONBLOCK);
}

char lowerAscii(char c) { return (c >= 'A' && c <= 'Z') ? static_cast<char>(c - 'A' + 'a') : c; }

// Comma-separated tokens of a Connection header value contain `token` (case-insensitive).
bool hasToken(const std::string& value, const char* token) {
  size_t i = 0;
  while (i <= value.size()) {
    size_t j = value.find(',', i);
    if (j == std::string::npos) j = value.size();
    size_t a = i, b = j;
    while (a < b && (value[a] == ' ' || value[a] == '\t')) ++a;
    while (b > a && (value[b - 1] == ' ' || value[b - 1] == '\t')) --b;
    size_t k = 0;
    while (a + k < b && token[k] != '\0' && lowerAscii(value[a + k]) == token[k]) ++k;
    if (a + k == b && token[k] == '\0') return true;
    i = j + 1;
  }
  return false;
}

}  // namespace

bool requestKeepsAlive(const HttpRequest& r) {
  if (r.http10) return false;
  for (const auto& h : r.headers) {
    if (h.first == "connection" && hasToken(h.second, "close")) return false;
  }
  return true;
}

HttpServer::HttpServer(HttpHandler& handler, std::function<uint32_t()> clockMs, ServerLimits limits)
    : handler_(handler), clock_(std::move(clockMs)), limits_(limits) {
  if (limits_.maxConnections == 0) limits_.maxConnections = 1;
  if (limits_.maxSockets < limits_.maxConnections) limits_.maxSockets = limits_.maxConnections;
  if (limits_.maxRequestsPerConnection == 0) limits_.maxRequestsPerConnection = 1;
  conns_.reserve(limits_.maxSockets + limits_.rejectSockets);
}

HttpServer::~HttpServer() {
  for (Conn& c : conns_) closeConn(c);
  if (listenFd_ >= 0) ::close(listenFd_);
}

bool HttpServer::begin(uint16_t port, bool loopbackOnly) {
  return beginAddress(loopbackOnly ? INADDR_LOOPBACK : INADDR_ANY, port);
}

bool HttpServer::beginAddress(uint32_t address, uint16_t port) {
  listenFd_ = ::socket(AF_INET, SOCK_STREAM, 0);
  if (listenFd_ < 0) return false;
  const int one = 1;
  ::setsockopt(listenFd_, SOL_SOCKET, SO_REUSEADDR, &one, sizeof(one));
  sockaddr_in addr{};
  addr.sin_family = AF_INET;
  addr.sin_addr.s_addr = htonl(address);
  addr.sin_port = htons(port);
  socklen_t alen = sizeof(addr);
  if (::bind(listenFd_, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) != 0 || ::listen(listenFd_, 4) != 0 ||
      ::getsockname(listenFd_, reinterpret_cast<sockaddr*>(&addr), &alen) != 0) {
    ::close(listenFd_);
    listenFd_ = -1;
    return false;
  }
  setNonBlocking(listenFd_);
  port_ = ntohs(addr.sin_port);
  return true;
}

size_t HttpServer::connections() const { return conns_.size(); }

WindowStats HttpServer::takeWindow() {
  WindowStats w;
  w.pollMaxMs = winPoll_.exchange(0);
  w.handleMaxMs = winHandle_.exchange(0);
  w.firstByteMaxMs = winFirstByte_.exchange(0);
  w.firstDoneMaxMs = winFirstDone_.exchange(0);
  w.queuedMaxMs = winQueued_.exchange(0);
  return w;
}

bool HttpServer::serving(const Conn& c) const {
  return c.fd >= 0 && c.phase != Phase::Queued && c.phase != Phase::Drain && !(c.phase == Phase::Write && c.busy);
}

bool HttpServer::canAccept() const {
  if (conns_.size() >= limits_.maxSockets + limits_.rejectSockets) return false;
  return !freeSockets_ || freeSockets_() > limits_.socketReserve;
}

bool HttpServer::acceptOne(uint32_t now) {
  sockaddr_in peer{};
  socklen_t plen = sizeof(peer);
  const int fd = ::accept(listenFd_, reinterpret_cast<sockaddr*>(&peer), &plen);
  if (fd < 0) {
    if (!wouldBlock()) {
      ++stats_.acceptErrors;
      stats_.lastAcceptErrno = errno;
      if (errno == ENFILE || errno == EMFILE) ++stats_.acceptNoSocket;
    }
    return false;
  }
  setNonBlocking(fd);
  size_t inSlots = 0;
  bool waiting = false;
  for (const Conn& o : conns_) {
    if (serving(o)) ++inSlots;
    if (o.fd >= 0 && o.phase == Phase::Queued) waiting = true;
  }
  const bool full = conns_.size() >= limits_.maxSockets;  // only a reject socket is left
  Conn c;
  c.fd = fd;
  c.peer = ntohl(peer.sin_addr.s_addr);
  sockaddr_in local{};
  socklen_t llen = sizeof(local);
  if (::getsockname(fd, reinterpret_cast<sockaddr*>(&local), &llen) == 0) c.local = ntohl(local.sin_addr.s_addr);
  c.sinceMs = now;  // the poll's time: deadlines compare against it
  c.acceptMs = now;
  c.seq = ++seq_;
  c.phase = (inSlots < limits_.maxConnections && !waiting) ? Phase::Idle : Phase::Queued;
  if (c.phase == Phase::Queued && !full) ++stats_.queued;
  conns_.push_back(std::move(c));
  ++stats_.accepted;
  if (full) {
    Conn& r = conns_.back();
    ++stats_.busy;
    ++stats_.rejectedFull;
    HttpResponse busy = handler_.error(503);
    busy.headers.emplace_back("Retry-After", "1");
    respond(r, busy, now, false);
    r.busy = true;  // answered outside the slots
  }
  return true;
}

void HttpServer::closeConn(Conn& c) {
  if (c.fd >= 0) ::close(c.fd);
  c.fd = -1;
  resetRequest(c);
  wipe(c.in);
  c.out.clear();
}

void HttpServer::resetRequest(Conn& c) {
  wipe(c.req.body);
  for (auto& h : c.req.headers) wipe(h.second);  // cookie, CSRF token
  c.req = HttpRequest{};
  c.maxBody = 0;
}

// No shutdown(SHUT_WR) here (VOX-GEN2-12): a half-closed socket whose PCB then gets the client's
// FIN sits in TIME_WAIT while still attached, and lwIP's tcp_alloc() may free such a PCB for a new
// connection (pool full) without telling the socket. Its next recv()/close() then hit the new
// connection (closed without an answer) or freed memory (panic on L0). Without the half-close an
// attached PCB is only ESTABLISHED or CLOSE_WAIT, which tcp_alloc() never reclaims; the FIN goes
// out with close(), after which the PCB is no longer the socket's.
void HttpServer::startClose(Conn& c, uint32_t now) {
  resetRequest(c);
  wipe(c.in);
  c.in.shrink_to_fit();
  c.out.clear();
  c.out.shrink_to_fit();
  c.data = nullptr;
  c.dataSize = 0;
  c.phase = Phase::Drain;
  c.sinceMs = now;
  c.drained = 0;
}

void HttpServer::respond(Conn& c, const HttpResponse& r, uint32_t now, bool keepAlive) {
  const size_t size = r.data != nullptr ? r.size : r.body.size();
  std::string& o = c.out;
  o = "HTTP/1.1 " + std::to_string(r.status) + " " + reasonPhrase(r.status) + "\r\n";
  if (!r.contentType.empty()) o += "Content-Type: " + r.contentType + "\r\n";
  o += "Content-Length: " + std::to_string(size) + "\r\n";
  for (const auto& h : r.headers) o += h.first + ": " + h.second + "\r\n";
  if (keepAlive) {
    const uint32_t idleS = limits_.idleTimeoutMs / 1000 > 0 ? limits_.idleTimeoutMs / 1000 : 1;
    o += "Connection: keep-alive\r\nKeep-Alive: timeout=" + std::to_string(idleS) +
         ", max=" + std::to_string(limits_.maxRequestsPerConnection - c.requests - 1) + "\r\n\r\n";
  } else {
    o += "Connection: close\r\n\r\n";
  }
  if (r.data != nullptr) {
    c.data = r.data;
    c.dataSize = r.size;
  } else {
    o += r.body;
  }
  c.keepAlive = keepAlive;
  c.sent = 0;
  c.phase = Phase::Write;
  c.sinceMs = now;
  resetRequest(c);
  if (!keepAlive) wipe(c.in);  // nothing after this response is read as a request
}

void HttpServer::finishRequest(Conn& c, uint32_t now) {
  (void)now;
  ++stats_.served;
  if (c.requests > 0) ++stats_.reused;
  const bool keep = requestKeepsAlive(c.req) && c.requests + 1 < limits_.maxRequestsPerConnection;
  if (!keep && requestKeepsAlive(c.req)) ++stats_.idleClosed;  // limit of requests reached
  const uint32_t t0 = clock_();
  HttpResponse r = handler_.handle(c.req);
  raise(winHandle_, elapsed(clock_(), t0));
  if (r.upgrade) {
    upgrade(c, r, clock_());
    return;
  }
  respond(c, r, clock_(), keep);
}

// The router accepted a WebSocket handshake (it checked the WebSocket limit before): the 101
// head and the socket go to the WebSocket table; this HTTP connection ends without a close.
void HttpServer::upgrade(Conn& c, HttpResponse& r, uint32_t now) {
  if (ws_ == nullptr || r.status != 101 || c.req.http10) {
    wipe(r.upgradeContext);
    HttpResponse busy = handler_.error(503);
    busy.headers.emplace_back("Retry-After", "5");
    respond(c, busy, now, false);
    return;
  }
  std::string head = "HTTP/1.1 101 Switching Protocols\r\n";
  for (const auto& h : r.headers) head += h.first + ": " + h.second + "\r\n";
  head += "\r\n";
  std::string early = std::move(c.in);  // frames the client sent right after its head
  c.in.clear();
  const int fd = c.fd;
  c.fd = -1;  // ownership moves; the entry is erased at the end of poll()
  resetRequest(c);
  ++stats_.upgrades;
  ws_->adopt(fd, c.peer, std::move(head), std::move(early), std::move(r.upgradeContext), now);
  wipe(r.upgradeContext);
}

void HttpServer::onHead(Conn& c, uint32_t now) {
  const size_t end = headEnd(c.in.data(), c.in.size());
  resetRequest(c);
  const int status = parseHead(c.in.data(), end, c.req);
  if (status != 0) {
    ++stats_.malformed;
    respond(c, handler_.error(status), now, false);
    return;
  }
  c.req.peer = c.peer;
  c.req.local = c.local;
  HttpResponse err;
  size_t maxBody = 0;
  if (!handler_.accept(c.req, err, maxBody)) {
    ++stats_.rejected;
    respond(c, err, now, false);  // the body (if any) stays unread: the connection must close
    return;
  }
  if (c.req.contentLength > maxBody) {  // the handler should have answered 413 itself
    ++stats_.rejected;
    respond(c, handler_.error(413), now, false);
    return;
  }
  c.maxBody = maxBody;
  const size_t have = c.in.size() - end;
  const size_t take = have < c.req.contentLength ? have : c.req.contentLength;
  c.req.body.reserve(c.req.contentLength);  // no reallocation: no stray copies of the body
  c.req.body.assign(c.in, end, take);
  std::string rest;
  if (have > take) rest.assign(c.in, end + take, std::string::npos);  // a pipelined next request
  wipe(c.in);
  c.in = std::move(rest);
  if (c.in.empty()) c.in.shrink_to_fit();
  if (c.req.body.size() < c.req.contentLength) {
    c.phase = Phase::Body;
    return;
  }
  finishRequest(c, now);
}

void HttpServer::readRequest(Conn& c, uint32_t now) {
  ScratchBuffer scratch;
  char* buf = scratch.data;
  size_t want = kChunk;
  if (c.phase == Phase::Body) {
    const size_t left = c.req.contentLength - c.req.body.size();
    want = left < kChunk ? left : kChunk;
  } else {
    const size_t room = kMaxHeadBytes - c.in.size();
    want = room < kChunk ? room : kChunk;
  }
  if (want > 0) {
    const ssize_t n = ::recv(c.fd, buf, want, 0);
    if (n == 0 || (n < 0 && !wouldBlock())) {
      if (c.phase == Phase::Idle && n == 0) ++stats_.peerClosed;
      closeConn(c);  // the client closed (between requests: no TIME_WAIT here) or went away
      return;
    }
    if (n > 0) {
      if (c.phase == Phase::Idle) {  // first byte of a request: its deadline starts now
        if (c.requests == 0) raise(winFirstByte_, elapsed(now, c.acceptMs));
        c.phase = Phase::Head;
        c.sinceMs = now;
      }
      if (c.phase == Phase::Head) {
        c.in.append(buf, static_cast<size_t>(n));
        if (headEnd(c.in.data(), c.in.size()) != 0) {
          onHead(c, now);
          return;
        }
      } else {
        c.req.body.append(buf, static_cast<size_t>(n));
        if (c.req.body.size() == c.req.contentLength) {
          finishRequest(c, now);
          return;
        }
      }
    }
  }
  if (c.phase == Phase::Head && c.in.size() >= kMaxHeadBytes) {
    ++stats_.malformed;
    respond(c, handler_.error(431), now, false);
  }
}

void HttpServer::afterResponse(Conn& c, uint32_t now) {
  c.out.clear();
  c.out.shrink_to_fit();
  c.data = nullptr;
  c.dataSize = 0;
  c.sent = 0;
  if (c.requests == 0) raise(winFirstDone_, elapsed(now, c.acceptMs));
  ++c.requests;
  if (!c.keepAlive) {
    startClose(c, now);
    return;
  }
  c.phase = Phase::Idle;
  c.sinceMs = now;
  if (!c.in.empty()) {  // the client already sent (part of) the next request
    c.phase = Phase::Head;
    if (headEnd(c.in.data(), c.in.size()) != 0) onHead(c, now);
  }
}

void HttpServer::service(Conn& c, bool readable, bool writable, uint32_t now) {
  switch (c.phase) {
    case Phase::Queued:
      return;  // scheduled in schedule()
    case Phase::Idle:
    case Phase::Head:
    case Phase::Body: {
      if (readable) {
        readRequest(c, now);
        if (c.fd < 0 || c.phase == Phase::Write || c.phase == Phase::Drain) return;
      }
      if (c.phase == Phase::Idle) {
        if (elapsed(now, c.sinceMs) >= limits_.idleTimeoutMs) {
          ++stats_.idleClosed;
          startClose(c, now);  // no request byte: close without an answer
        }
      } else if (elapsed(now, c.sinceMs) >= limits_.requestTimeoutMs) {
        ++stats_.timeouts;
        respond(c, handler_.error(408), now, false);
      }
      return;
    }
    case Phase::Write: {
      if (writable) {
        const size_t total = c.out.size() + c.dataSize;
        while (c.sent < total) {
          const char* p;
          size_t len;
          if (c.sent < c.out.size()) {
            p = c.out.data() + c.sent;
            len = c.out.size() - c.sent;
          } else {
            p = reinterpret_cast<const char*>(c.data) + (c.sent - c.out.size());
            len = total - c.sent;
          }
          if (len > 4 * kChunk) len = 4 * kChunk;
          const ssize_t n = ::send(c.fd, p, len, MSG_NOSIGNAL);
          if (n < 0 && wouldBlock()) break;
          if (n <= 0) {
            closeConn(c);
            return;
          }
          c.sent += static_cast<size_t>(n);
        }
        if (c.sent >= total) {
          afterResponse(c, now);
          return;
        }
      }
      if (elapsed(now, c.sinceMs) >= limits_.responseTimeoutMs) {
        ++stats_.timeouts;
        closeConn(c);
      }
      return;
    }
    case Phase::Drain: {
      if (readable) {
        ScratchBuffer scratch;
        const ssize_t n = ::recv(c.fd, scratch.data, kChunk, 0);  // discarded, never stored
        if (n == 0 || (n < 0 && !wouldBlock())) {
          closeConn(c);
          return;
        }
        if (n > 0) c.drained += static_cast<size_t>(n);
      }
      if (c.drained >= limits_.drainBytes || elapsed(now, c.sinceMs) >= limits_.drainMs) closeConn(c);
      return;
    }
  }
}

void HttpServer::schedule(uint32_t now) {
  size_t inSlots = 0;
  for (const Conn& c : conns_) {
    if (serving(c)) ++inSlots;
  }
  for (;;) {
    Conn* next = nullptr;
    for (Conn& c : conns_) {
      if (c.fd >= 0 && c.phase == Phase::Queued && (next == nullptr || c.seq < next->seq)) next = &c;
    }
    if (next == nullptr) break;
    if (inSlots >= limits_.maxConnections) {
      // Reclaim the longest idle kept-alive connection for the oldest waiting one.
      Conn* idle = nullptr;
      for (Conn& c : conns_) {
        if (c.fd >= 0 && c.phase == Phase::Idle && c.requests > 0 && c.in.empty() &&
            elapsed(now, c.sinceMs) >= limits_.reclaimIdleMs &&
            (idle == nullptr || elapsed(now, c.sinceMs) > elapsed(now, idle->sinceMs))) {
          idle = &c;
        }
      }
      if (idle == nullptr) break;
      ++stats_.evicted;
      startClose(*idle, now);
      --inSlots;
    }
    raise(winQueued_, elapsed(now, next->sinceMs));
    next->phase = Phase::Idle;
    next->sinceMs = now;
    ++inSlots;
  }
  for (Conn& c : conns_) {
    if (c.fd >= 0 && c.phase == Phase::Queued && elapsed(now, c.sinceMs) >= limits_.queueTimeoutMs) {
      ++stats_.busy;
      HttpResponse r = handler_.error(503);
      r.headers.emplace_back("Retry-After", "1");
      respond(c, r, now, false);
      c.busy = true;  // answered outside the slots
    }
  }
}

void HttpServer::poll(uint32_t waitMs) {
  if (listenFd_ < 0) return;
  fd_set rd, wr;
  FD_ZERO(&rd);
  FD_ZERO(&wr);
  int maxFd = -1;
  const bool listening = canAccept();
  if (listening) {
    FD_SET(listenFd_, &rd);
    maxFd = listenFd_;
  } else if (conns_.size() >= limits_.maxSockets + limits_.rejectSockets) {
    ++stats_.fullPolls;
  } else {
    ++stats_.budgetPolls;
  }
  if (ws_ != nullptr) ws_->fill(rd, wr, maxFd);
  for (const Conn& c : conns_) {
    if (c.phase == Phase::Queued) continue;  // not read until it has a slot
    if (c.phase == Phase::Write) {
      FD_SET(c.fd, &wr);
    } else {
      FD_SET(c.fd, &rd);
    }
    if (c.fd > maxFd) maxFd = c.fd;
  }
  timeval tv{};
  tv.tv_sec = static_cast<long>(waitMs / 1000);
  tv.tv_usec = static_cast<long>((waitMs % 1000) * 1000);
  const int ready = maxFd >= 0 ? ::select(maxFd + 1, &rd, &wr, nullptr, &tv) : 0;
  if (ready < 0) ++stats_.selectErrors;
  const uint32_t now = clock_();
  if (ready > 0 && listening && FD_ISSET(listenFd_, &rd)) {
    for (size_t k = 0; k < limits_.acceptBurst && (k == 0 || canAccept()); ++k) {
      if (!acceptOne(now)) break;  // EWOULDBLOCK: the backlog is empty
    }
  }
  for (Conn& c : conns_) {
    if (c.fd < 0) continue;
    const bool r = ready > 0 && c.phase != Phase::Queued && FD_ISSET(c.fd, &rd);
    const bool w = ready > 0 && c.phase == Phase::Write && FD_ISSET(c.fd, &wr);
    service(c, r, w, now);
  }
  schedule(now);
  if (ws_ != nullptr) ws_->service(ready >= 0 ? &rd : nullptr, ready >= 0 ? &wr : nullptr, now);
  for (size_t i = 0; i < conns_.size();) {
    if (conns_[i].fd < 0) {
      conns_.erase(conns_.begin() + static_cast<long>(i));
    } else {
      ++i;
    }
  }
  uint32_t inSlots = 0, waiting = 0;
  for (const Conn& c : conns_) {
    if (serving(c)) ++inSlots;
    if (c.phase == Phase::Queued) ++waiting;
  }
  stats_.openNow = static_cast<uint32_t>(conns_.size());
  stats_.servingNow = inSlots;
  stats_.queuedNow = waiting;
  if (stats_.openNow > stats_.openMax) stats_.openMax = stats_.openNow;
  raise(winPoll_, elapsed(clock_(), now));
}

}  // namespace voxone::net
