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

// Request bytes may hold a password: zero buffers before they are released or reused.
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

}  // namespace

HttpServer::HttpServer(HttpHandler& handler, std::function<uint32_t()> clockMs, ServerLimits limits)
    : handler_(handler), clock_(std::move(clockMs)), limits_(limits) {
  if (limits_.maxConnections == 0) limits_.maxConnections = 1;
  conns_.reserve(limits_.maxConnections);
}

HttpServer::~HttpServer() {
  for (Conn& c : conns_) {
    if (c.fd >= 0) ::close(c.fd);
  }
  if (listenFd_ >= 0) ::close(listenFd_);
}

bool HttpServer::begin(uint16_t port, bool loopbackOnly) {
  listenFd_ = ::socket(AF_INET, SOCK_STREAM, 0);
  if (listenFd_ < 0) return false;
  const int one = 1;
  ::setsockopt(listenFd_, SOL_SOCKET, SO_REUSEADDR, &one, sizeof(one));
  sockaddr_in addr{};
  addr.sin_family = AF_INET;
  addr.sin_addr.s_addr = htonl(loopbackOnly ? INADDR_LOOPBACK : INADDR_ANY);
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

void HttpServer::acceptOne(uint32_t now) {
  sockaddr_in peer{};
  socklen_t plen = sizeof(peer);
  const int fd = ::accept(listenFd_, reinterpret_cast<sockaddr*>(&peer), &plen);
  if (fd < 0) {
    if (!wouldBlock()) {
      ++stats_.acceptErrors;
      stats_.lastAcceptErrno = errno;
    }
    return;
  }
  setNonBlocking(fd);
  Conn c;
  c.fd = fd;
  c.peer = ntohl(peer.sin_addr.s_addr);
  c.startMs = now;  // the poll's time: deadlines compare against it
  conns_.push_back(std::move(c));
  ++stats_.accepted;
}

void HttpServer::closeConn(Conn& c) {
  if (c.fd >= 0) ::close(c.fd);
  c.fd = -1;
  wipe(c.in);
  wipe(c.req.body);
}

void HttpServer::respond(Conn& c, const HttpResponse& r, uint32_t now) {
  const size_t size = r.data != nullptr ? r.size : r.body.size();
  std::string& o = c.out;
  o = "HTTP/1.1 " + std::to_string(r.status) + " " + reasonPhrase(r.status) + "\r\n";
  if (!r.contentType.empty()) o += "Content-Type: " + r.contentType + "\r\n";
  o += "Content-Length: " + std::to_string(size) + "\r\n";
  for (const auto& h : r.headers) o += h.first + ": " + h.second + "\r\n";
  o += "Connection: close\r\n\r\n";
  if (r.data != nullptr) {
    c.data = r.data;
    c.dataSize = r.size;
  } else {
    o += r.body;
  }
  c.sent = 0;
  c.phase = Phase::Write;
  c.startMs = now;
  wipe(c.in);
  c.in.shrink_to_fit();
  wipe(c.req.body);
}

void HttpServer::onHead(Conn& c, uint32_t now) {
  const size_t end = headEnd(c.in.data(), c.in.size());
  const int status = parseHead(c.in.data(), end, c.req);
  if (status != 0) {
    ++stats_.malformed;
    respond(c, handler_.error(status), now);
    return;
  }
  c.req.peer = c.peer;
  HttpResponse err;
  size_t maxBody = 0;
  if (!handler_.accept(c.req, err, maxBody)) {
    ++stats_.rejected;
    respond(c, err, now);
    return;
  }
  if (c.req.contentLength > maxBody) {  // the handler should have answered 413 itself
    ++stats_.rejected;
    respond(c, handler_.error(413), now);
    return;
  }
  c.maxBody = maxBody;
  const size_t have = c.in.size() - end;
  c.req.body.reserve(c.req.contentLength);  // no reallocation: no stray copies of the body
  c.req.body.assign(c.in, end, have < c.req.contentLength ? have : c.req.contentLength);
  wipe(c.in);
  if (c.req.body.size() < c.req.contentLength) {
    c.phase = Phase::Body;
    return;
  }
  ++stats_.served;
  respond(c, handler_.handle(c.req), clock_());
}

void HttpServer::service(Conn& c, bool readable, bool writable, uint32_t now) {
  ScratchBuffer scratch;
  char* buf = scratch.data;
  switch (c.phase) {
    case Phase::Head:
    case Phase::Body: {
      if (readable) {
        size_t want = kChunk;
        if (c.phase == Phase::Head) {
          const size_t room = kMaxHeadBytes - c.in.size();
          want = room < kChunk ? room : kChunk;
        } else {
          const size_t left = c.req.contentLength - c.req.body.size();
          want = left < kChunk ? left : kChunk;
        }
        if (want > 0) {
          const ssize_t n = ::recv(c.fd, buf, want, 0);
          if (n == 0 || (n < 0 && !wouldBlock())) {
            closeConn(c);  // client went away before completing the request
            return;
          }
          if (n > 0) {
            if (c.phase == Phase::Head) {
              c.in.append(buf, static_cast<size_t>(n));
              if (headEnd(c.in.data(), c.in.size()) != 0) {
                onHead(c, now);
                return;
              }
            } else {
              c.req.body.append(buf, static_cast<size_t>(n));
              if (c.req.body.size() == c.req.contentLength) {
                ++stats_.served;
                respond(c, handler_.handle(c.req), clock_());
                return;
              }
            }
          }
        }
        if (c.phase == Phase::Head && c.in.size() >= kMaxHeadBytes) {
          ++stats_.malformed;
          respond(c, handler_.error(431), now);
          return;
        }
      }
      if (elapsed(now, c.startMs) >= limits_.requestTimeoutMs) {
        ++stats_.timeouts;
        respond(c, handler_.error(408), now);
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
          ::shutdown(c.fd, SHUT_WR);
          c.out.clear();
          c.out.shrink_to_fit();
          c.phase = Phase::Drain;
          c.startMs = now;
          c.drained = 0;
          return;
        }
      }
      if (elapsed(now, c.startMs) >= limits_.responseTimeoutMs) {
        ++stats_.timeouts;
        closeConn(c);
      }
      return;
    }
    case Phase::Drain: {
      if (readable) {
        const ssize_t n = ::recv(c.fd, buf, kChunk, 0);  // discarded, never stored
        if (n == 0 || (n < 0 && !wouldBlock())) {
          closeConn(c);
          return;
        }
        if (n > 0) c.drained += static_cast<size_t>(n);
      }
      if (c.drained >= limits_.drainBytes || elapsed(now, c.startMs) >= limits_.drainMs) closeConn(c);
      return;
    }
  }
}

void HttpServer::poll(uint32_t waitMs) {
  if (listenFd_ < 0) return;
  fd_set rd, wr;
  FD_ZERO(&rd);
  FD_ZERO(&wr);
  int maxFd = -1;
  if (conns_.size() < limits_.maxConnections) {
    FD_SET(listenFd_, &rd);
    maxFd = listenFd_;
  }
  for (const Conn& c : conns_) {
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
  if (ready > 0 && conns_.size() < limits_.maxConnections && FD_ISSET(listenFd_, &rd)) acceptOne(now);
  for (Conn& c : conns_) {
    if (c.fd < 0) continue;
    const bool r = ready > 0 && FD_ISSET(c.fd, &rd);
    const bool w = ready > 0 && FD_ISSET(c.fd, &wr);
    service(c, r, w, now);
  }
  for (size_t i = 0; i < conns_.size();) {
    if (conns_[i].fd < 0) {
      conns_.erase(conns_.begin() + static_cast<long>(i));
    } else {
      ++i;
    }
  }
}

}  // namespace voxone::net
