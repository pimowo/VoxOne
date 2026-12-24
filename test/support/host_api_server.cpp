// Host HTTP server around the firmware API v2 router and the generated web assets, for HTTP,
// JS and Chromium tests. Usage: host_api_server <data_dir>   (prints "LISTENING <port>")
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>

#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <string>

#include "api/api_v2.h"
#include "api/web_assets.h"
#include "app/mechanisms.h"
#include "board/board.h"
#include "config/settings_store.h"
#include "support/posix_fs.h"

namespace {

const char* reason(int status) {
  switch (status) {
    case 200:
      return "OK";
    case 404:
      return "Not Found";
    case 405:
      return "Method Not Allowed";
    default:
      return "Error";
  }
}

// Reads one HTTP/1.x request head (and discards a Content-Length body).
bool readRequest(int fd, std::string& method, std::string& path) {
  std::string head;
  char buf[1024];
  while (head.find("\r\n\r\n") == std::string::npos) {
    const ssize_t n = ::recv(fd, buf, sizeof(buf), 0);
    if (n <= 0 || head.size() > 16384) return false;
    head.append(buf, static_cast<size_t>(n));
  }
  const size_t sp1 = head.find(' ');
  const size_t sp2 = head.find(' ', sp1 + 1);
  if (sp1 == std::string::npos || sp2 == std::string::npos) return false;
  method = head.substr(0, sp1);
  path = head.substr(sp1 + 1, sp2 - sp1 - 1);
  const size_t q = path.find('?');
  if (q != std::string::npos) path.resize(q);
  const size_t cl = head.find("Content-Length: ");
  if (cl != std::string::npos) {
    size_t left = std::strtoul(head.c_str() + cl + 16, nullptr, 10);
    size_t have = head.size() - (head.find("\r\n\r\n") + 4);
    while (have < left) {
      const ssize_t n = ::recv(fd, buf, sizeof(buf), 0);
      if (n <= 0) break;
      have += static_cast<size_t>(n);
    }
  }
  return true;
}

void sendAll(int fd, const char* data, size_t len) {
  while (len > 0) {
    const ssize_t n = ::send(fd, data, len, MSG_NOSIGNAL);
    if (n <= 0) return;
    data += n;
    len -= static_cast<size_t>(n);
  }
}

}  // namespace

int main(int argc, char** argv) {
  if (argc != 2) {
    std::fprintf(stderr, "usage: %s <data_dir>\n", argv[0]);
    return 2;
  }
  const voxone::BoardDescriptor& board = voxone::board();
  const voxone::config::BuildContext ctx{voxone::config::catalog(), voxone::builtMechanisms(),
                                         {board.fitted, board.fittedCount}};
  voxone::test::PosixFs fs(argv[1]);
  voxone::config::SettingsStore settings(ctx, &fs, "/voxone");
  settings.load();
  const voxone::api::ServiceStates services{"absent", "absent", "absent", "absent"};
  const voxone::api::Sources src{ctx, settings, board.name, services,
                                 [] {
                                   voxone::api::SystemInfo i;
                                   i.firmware = "gen2-dev";
                                   i.build = "host";
                                   i.chip = "host";
                                   i.storageState = "host_dir";
                                   i.networkState = "host";
                                   i.ip = "127.0.0.1";
                                   return i;
                                 },
                                 voxone::api::findWebAsset,
                                 [] {  // the host has no audio device: an idle service
                                   voxone::audio::Snapshot s;
                                   s.volume = 30;
                                   return s;
                                 }};

  const int ls = ::socket(AF_INET, SOCK_STREAM, 0);
  const int one = 1;
  ::setsockopt(ls, SOL_SOCKET, SO_REUSEADDR, &one, sizeof(one));
  sockaddr_in addr{};
  addr.sin_family = AF_INET;
  addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
  addr.sin_port = 0;
  socklen_t alen = sizeof(addr);
  if (::bind(ls, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) != 0 || ::listen(ls, 16) != 0 ||
      ::getsockname(ls, reinterpret_cast<sockaddr*>(&addr), &alen) != 0) {
    std::perror("listen");
    return 1;
  }
  std::printf("LISTENING %u load=%s\n", ntohs(addr.sin_port), voxone::config::loadStatusId(settings.loadStatus()));
  std::fflush(stdout);
  std::signal(SIGTERM, [](int) { std::_Exit(0); });

  while (true) {
    const int fd = ::accept(ls, nullptr, nullptr);
    if (fd < 0) continue;
    std::string method, path;
    if (readRequest(fd, method, path)) {
      const voxone::api::Response r = voxone::api::handle(src, method, path);
      const size_t size = r.data != nullptr ? r.size : r.body.size();
      std::string head = "HTTP/1.1 " + std::to_string(r.status) + " " + reason(r.status) + "\r\n";
      head += "Content-Type: " + r.contentType + "\r\nContent-Length: " + std::to_string(size) + "\r\n";
      for (const auto& h : r.headers) head += h.first + ": " + h.second + "\r\n";
      head += "Connection: close\r\n\r\n";
      sendAll(fd, head.data(), head.size());
      if (method != "HEAD") {
        sendAll(fd, r.data != nullptr ? reinterpret_cast<const char*>(r.data) : r.body.data(), size);
      }
    }
    ::close(fd);
  }
}
