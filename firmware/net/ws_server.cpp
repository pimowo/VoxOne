#include "net/ws_server.h"

#include <sys/socket.h>
#include <unistd.h>

#include <cerrno>
#include <climits>
#include <cstdint>
#include <utility>

#ifndef MSG_NOSIGNAL
#define MSG_NOSIGNAL 0
#endif

namespace voxone::net {

namespace {

constexpr size_t kChunk = 512;
constexpr size_t kDrainBytes = 4096;  // read before close() so lwIP sends FIN, not RST

// Time since `since`; 0 when `since` is later than `now` (a timestamp taken after the poll's clock
// read, e.g. adopt() during this poll) instead of a wrapped huge value.
uint32_t elapsed(uint32_t now, uint32_t since) {
  const uint32_t d = now - since;
  return d > 0x80000000u ? 0 : d;
}

bool wouldBlock() { return errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR; }

void wipe(std::string& s) {
  volatile char* p = s.empty() ? nullptr : &s[0];
  for (size_t i = 0; i < s.size(); ++i) p[i] = 0;
  s.clear();
  s.shrink_to_fit();
}

}  // namespace

WsServer::WsServer(WsLimits limits, std::function<uint32_t()> clockMs) : limits_(limits), clock_(std::move(clockMs)) {
  if (limits_.maxClients == 0) limits_.maxClients = 1;
  if (limits_.outLowWater > limits_.outMax) limits_.outLowWater = limits_.outMax;
  conns_.reserve(limits_.maxClients);
}

WsServer::~WsServer() {
  for (Conn& c : conns_) {
    if (c.fd >= 0) ::close(c.fd);
    wipe(c.context);
    c.parser.wipe();
  }
}

size_t WsServer::liveCount() const { return conns_.size(); }

WsServer::Conn* WsServer::find(uint32_t id) {
  for (Conn& c : conns_) {
    if (c.id == id && c.fd >= 0) return &c;
  }
  return nullptr;
}

const WsServer::Conn* WsServer::find(uint32_t id) const {
  for (const Conn& c : conns_) {
    if (c.id == id && c.fd >= 0) return &c;
  }
  return nullptr;
}

std::vector<uint32_t> WsServer::openIds() const {
  std::vector<uint32_t> ids;
  for (const Conn& c : conns_) {
    if (c.fd >= 0 && c.phase == Phase::Open) ids.push_back(c.id);
  }
  return ids;
}

const std::string* WsServer::context(uint32_t id) const {
  const Conn* c = find(id);
  return c != nullptr ? &c->context : nullptr;
}

size_t WsServer::pending(uint32_t id) const {
  const Conn* c = find(id);
  return c != nullptr ? c->out.size() - c->sent : SIZE_MAX;
}

bool WsServer::queue(Conn& c, std::string frame) {
  if (c.sent > 0) {  // keep only the unsent tail
    c.out.erase(0, c.sent);
    c.sent = 0;
  }
  c.out += frame;
  stats_.bytesOut += static_cast<uint32_t>(frame.size());
  const size_t backlog = c.out.size();
  if (backlog > stats_.backlogMax) stats_.backlogMax = static_cast<uint32_t>(backlog);
  return true;
}

bool WsServer::adopt(int fd, uint32_t peer, std::string head, std::string early, std::string context, uint32_t now) {
  if (full()) {
    ++stats_.refusedFull;
    wipe(context);
    wipe(early);
    ::close(fd);  // the HTTP layer checked the limit before answering 101; never reached normally
    return false;
  }
  Conn c;
  c.id = ++nextId_;
  if (c.id == 0) c.id = ++nextId_;
  c.fd = fd;
  c.peer = peer;
  c.openedMs = now;
  c.lastRxMs = now;
  c.lastPingMs = now;
  c.headLeft = head.size();
  c.out = std::move(head);
  c.context = std::move(context);
  c.parser = ws::FrameParser(limits_.maxMessage);
  conns_.push_back(std::move(c));
  Conn& added = conns_.back();
  const uint32_t id = added.id;
  ++stats_.opened;
  stats_.openNow = static_cast<uint32_t>(conns_.size());
  if (stats_.openNow > stats_.openMax) stats_.openMax = stats_.openNow;
  added.notified = true;
  if (app_ != nullptr) app_->onOpen(id, now);
  if (!early.empty()) {
    Conn* c2 = find(id);
    size_t off = 0;
    while (c2 != nullptr && c2->fd >= 0 && off < early.size() && !c2->parser.failed()) {
      ws::ParseEvent ev;
      off += c2->parser.feed(reinterpret_cast<const uint8_t*>(early.data()) + off, early.size() - off, ev);
      if (ev.kind == ws::ParseEvent::Kind::None) break;
      handle(*c2, ev, now);
      c2 = find(id);
    }
    wipe(early);
  }
  return true;
}

bool WsServer::sendText(uint32_t id, const std::string& text) {
  Conn* c = find(id);
  if (c == nullptr || c->phase != Phase::Open || c->closeSent) return false;
  std::string frame = ws::encodeText(text);
  if (c->out.size() - c->sent + frame.size() > limits_.outMax) {
    ++stats_.slowClosed;
    drop(*c, ws::kCloseSlowConsumer, "slow_consumer");
    return false;
  }
  ++stats_.messagesOut;
  return queue(*c, std::move(frame));
}

void WsServer::close(uint32_t id, uint16_t code, const char* reason) {
  Conn* c = find(id);
  if (c != nullptr) beginClose(*c, code, reason, clock_());
}

void WsServer::beginClose(Conn& c, uint16_t code, const char* reason, uint32_t now) {
  if (c.closeSent) return;
  queue(c, ws::encodeClose(code, reason));  // control frame: not bound by outMax (<= 127 B)
  c.closeSent = true;
  c.phase = Phase::Closing;
  c.closingSinceMs = now;
  if (c.closeCode == 0) {
    c.closeCode = code;
    c.closeReason = reason;
  }
}

// Drains unread input (so close() sends FIN, not RST), closes and reports.
void WsServer::drop(Conn& c, uint16_t code, const char* reason) {
  if (c.fd < 0) return;
  char buf[kChunk];
  size_t drained = 0;
  while (drained < kDrainBytes) {
    const ssize_t n = ::recv(c.fd, buf, sizeof(buf), 0);
    if (n <= 0) break;
    drained += static_cast<size_t>(n);
  }
  ::close(c.fd);
  c.fd = -1;
  wipe(c.context);
  wipe(c.in);
  wipe(c.out);
  c.parser.wipe();
  ++stats_.closed;
  const uint16_t reported = c.closeCode != 0 ? c.closeCode : code;
  const char* why = c.closeCode != 0 ? c.closeReason : reason;
  if (c.notified && app_ != nullptr) app_->onClosed(c.id, reported, why);
}

void WsServer::handle(Conn& c, ws::ParseEvent& ev, uint32_t now) {
  if (ev.kind == ws::ParseEvent::Kind::Error) {
    ++stats_.protocolErrors;
    beginClose(c, ev.code, ev.reason, now);
    return;
  }
  if (ev.kind != ws::ParseEvent::Kind::Message) return;
  switch (ev.op) {
    case ws::Opcode::Text:
      if (c.phase == Phase::Open && !c.closeSent) {
        ++stats_.messagesIn;
        const uint32_t id = c.id;
        if (app_ != nullptr) app_->onText(id, ev.payload, now);
      }
      wipe(ev.payload);
      return;
    case ws::Opcode::Ping:
      if (!c.closeSent) queue(c, ws::encodeFrame(ws::Opcode::Pong, ev.payload.data(), ev.payload.size()));
      if (c.phase == Phase::Open && !c.closeSent && app_ != nullptr) app_->onControl(c.id, now);
      return;
    case ws::Opcode::Pong:
      if (c.phase == Phase::Open && !c.closeSent && app_ != nullptr) app_->onControl(c.id, now);
      return;
    case ws::Opcode::Close:
      c.closeReceived = true;
      if (c.closeCode == 0) {
        c.closeCode = ev.closeCode == ws::kCloseNoStatus ? ws::kCloseNormal : ev.closeCode;
        c.closeReason = "client";
      }
      if (!c.closeSent) {
        const uint16_t echo = ev.closeCode == ws::kCloseNoStatus ? ws::kCloseNormal : ev.closeCode;
        queue(c, ws::encodeClose(echo, ""));
        c.closeSent = true;
        c.phase = Phase::Closing;
        c.closingSinceMs = now;
      }
      return;
    default:
      return;
  }
}

void WsServer::readFrom(Conn& c, uint32_t now) {
  uint8_t buf[kChunk];
  const ssize_t n = ::recv(c.fd, buf, sizeof(buf), 0);
  if (n == 0) {
    drop(c, 0, c.closeReceived ? "closed" : "peer_closed");
    return;
  }
  if (n < 0) {
    if (!wouldBlock()) drop(c, 0, "socket_error");
    return;
  }
  c.lastRxMs = now;
  size_t off = 0;
  while (off < static_cast<size_t>(n) && c.fd >= 0 && !c.parser.failed() && !c.closeReceived) {
    ws::ParseEvent ev;
    off += c.parser.feed(buf + off, static_cast<size_t>(n) - off, ev);
    if (ev.kind == ws::ParseEvent::Kind::None) break;
    handle(c, ev, now);
  }
  // After an error or the close handshake the rest is discarded (never stored).
}

void WsServer::writeTo(Conn& c, uint32_t now) {
  while (c.sent < c.out.size()) {
    size_t len = c.out.size() - c.sent;
    if (len > 4 * kChunk) len = 4 * kChunk;
    const ssize_t n = ::send(c.fd, c.out.data() + c.sent, len, MSG_NOSIGNAL);
    if (n < 0 && wouldBlock()) break;
    if (n <= 0) {
      drop(c, 0, "socket_error");
      return;
    }
    c.sent += static_cast<size_t>(n);
    c.headLeft -= c.headLeft < static_cast<size_t>(n) ? c.headLeft : static_cast<size_t>(n);
    c.stalledSinceMs = 0;
  }
  if (c.sent >= c.out.size()) {
    c.out.clear();
    c.sent = 0;
    c.stalledSinceMs = 0;
    if (c.out.capacity() > limits_.outLowWater) c.out.shrink_to_fit();
  } else if (c.stalledSinceMs == 0) {
    c.stalledSinceMs = now == 0 ? 1 : now;
  }
}

void WsServer::fill(fd_set& rd, fd_set& wr, int& maxFd) const {
  for (const Conn& c : conns_) {
    if (c.fd < 0) continue;
    FD_SET(c.fd, &rd);
    if (c.sent < c.out.size()) FD_SET(c.fd, &wr);
    if (c.fd > maxFd) maxFd = c.fd;
  }
}

void WsServer::service(const fd_set* rd, const fd_set* wr, uint32_t now) {
  for (size_t i = 0; i < conns_.size(); ++i) {
    Conn& c = conns_[i];
    if (c.fd < 0) continue;
    if (rd != nullptr && FD_ISSET(c.fd, rd)) readFrom(c, now);
    if (c.fd < 0) continue;
    if (c.sent < c.out.size() && (wr == nullptr || FD_ISSET(c.fd, wr))) writeTo(c, now);
    if (c.fd < 0) continue;
    const bool backlog = c.sent < c.out.size();
    if (c.headLeft > 0 && elapsed(now, c.openedMs) >= limits_.handshakeMs) {
      drop(c, 0, "handshake_timeout");
      continue;
    }
    if (backlog && c.stalledSinceMs != 0 && elapsed(now, c.stalledSinceMs) >= limits_.stallMs) {
      ++stats_.slowClosed;
      drop(c, ws::kCloseSlowConsumer, "slow_consumer");
      continue;
    }
    if (c.phase == Phase::Closing) {
      if ((c.closeReceived && !backlog) || elapsed(now, c.closingSinceMs) >= limits_.closeMs) drop(c, c.closeCode, c.closeReason);
      continue;
    }
    if (elapsed(now, c.lastRxMs) >= limits_.idleMs) {
      ++stats_.idleClosed;
      beginClose(c, ws::kCloseIdle, "idle_timeout", now);
    } else if (elapsed(now, c.lastPingMs) >= limits_.pingMs) {
      c.lastPingMs = now;
      ++stats_.pings;
      queue(c, ws::encodeFrame(ws::Opcode::Ping, "", 0));
    }
  }
  if (app_ != nullptr) app_->tick(now);
  // Frames queued by tick() go out in this poll when the socket has room.
  for (Conn& c : conns_) {
    if (c.fd >= 0 && c.sent < c.out.size()) writeTo(c, now);
  }
  for (size_t i = 0; i < conns_.size();) {
    if (conns_[i].fd < 0) {
      conns_.erase(conns_.begin() + static_cast<long>(i));
    } else {
      ++i;
    }
  }
  stats_.openNow = static_cast<uint32_t>(conns_.size());
}

}  // namespace voxone::net
