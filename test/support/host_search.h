// Host stand-in for the device search transport (M4d): plain TCP to a local test upstream on
// 127.0.0.1 (test/http/test_search_http.py, the panel tests). Host tests only - the device
// transport is search/search_esp (esp-tls, CA-verified HTTPS, no plain fallback); this file is
// never part of a firmware build. The mirror "connect" field holds the port ("127.0.0.1:<port>");
// the pseudo port "tls" answers Failure::Tls (the panel's TLS refusal state; the real
// certificate checks are on the device: search_esp + the L0 HIL).
#pragma once

#include <arpa/inet.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>

#include <cerrno>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <string>

#include "search/search_client.h"

namespace voxone::test {

class TcpConnection final : public search::Connection {
 public:
  explicit TcpConnection(int fd) : fd_(fd) {}
  ~TcpConnection() override { ::close(fd_); }
  bool write(const char* data, size_t len) override {
    while (len > 0) {
      const ssize_t n = ::send(fd_, data, len, MSG_NOSIGNAL);
      if (n <= 0) return false;
      data += n;
      len -= static_cast<size_t>(n);
    }
    return true;
  }
  int read(char* buf, size_t len) override {
    pollfd p{fd_, POLLIN, 0};
    const int r = ::poll(&p, 1, 100);
    if (r == 0) return kReadWait;
    if (r < 0) return kReadError;
    const ssize_t n = ::recv(fd_, buf, len, 0);
    return n < 0 ? kReadError : static_cast<int>(n);
  }

 private:
  int fd_;
};

class TcpTransport final : public search::Transport {
 public:
  search::Failure open(const search::Mirror& m, uint32_t timeoutMs, std::unique_ptr<search::Connection>& out) override {
    const char* c = m.connect != nullptr ? std::strchr(m.connect, ':') : nullptr;
    if (c == nullptr) return search::Failure::Dns;
    if (std::strcmp(c + 1, "tls") == 0) return search::Failure::Tls;  // stands for a refused certificate
    const int port = std::atoi(c + 1);
    const int fd = ::socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0) return search::Failure::Connect;
    ::fcntl(fd, F_SETFL, ::fcntl(fd, F_GETFL) | O_NONBLOCK);
    sockaddr_in a{};
    a.sin_family = AF_INET;
    a.sin_port = htons(static_cast<uint16_t>(port));
    a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    int r = ::connect(fd, reinterpret_cast<sockaddr*>(&a), sizeof(a));
    if (r != 0 && errno == EINPROGRESS) {
      pollfd p{fd, POLLOUT, 0};
      r = ::poll(&p, 1, static_cast<int>(timeoutMs));
      if (r == 0) {
        ::close(fd);
        return search::Failure::Timeout;
      }
      int err = 0;
      socklen_t len = sizeof(err);
      ::getsockopt(fd, SOL_SOCKET, SO_ERROR, &err, &len);
      r = err == 0 ? 0 : -1;
    }
    if (r != 0) {
      ::close(fd);
      return search::Failure::Connect;
    }
    ::fcntl(fd, F_SETFL, ::fcntl(fd, F_GETFL) & ~O_NONBLOCK);
    out = std::make_unique<TcpConnection>(fd);
    return search::Failure::None;
  }
};

}  // namespace voxone::test
