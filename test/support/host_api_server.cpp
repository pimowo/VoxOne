// Host HTTP server for HTTP, JS and Chromium tests: the firmware socket server (net/http_server),
// router (api/api_v2) and auth service (auth/) with the generated web assets, on 127.0.0.1.
// Usage: host_api_server <data_dir> [--iterations N] [--idle-ms N] [--max-age-ms N]
//                                   [--sessions N] [--setup-valid-ms N] [--request-timeout-ms N]
// Prints "LISTENING <port> load=<status> account=<state>" on stdout. The host stand-in for the
// device display: the one-time setup code is written to <data_dir>/display_setup_code (outside
// the emulated LittleFS tree) and never printed. Auth events go to stderr (no secrets).
#include <chrono>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <random>
#include <string>

#include "api/api_v2.h"
#include "api/web_assets.h"
#include "app/mechanisms.h"
#include "auth/auth_service.h"
#include "board/board.h"
#include "config/settings_store.h"
#include "net/http_server.h"
#include "support/pbkdf2_ref.h"
#include "support/posix_fs.h"

namespace {

uint32_t nowMs() {
  using namespace std::chrono;
  static const steady_clock::time_point t0 = steady_clock::now();
  return static_cast<uint32_t>(duration_cast<milliseconds>(steady_clock::now() - t0).count());
}

void randomFill(uint8_t* p, size_t n) {
  static std::random_device rd;  // host only; the device uses esp_fill_random
  for (size_t i = 0; i < n; ++i) p[i] = static_cast<uint8_t>(rd());
}

uint32_t argValue(int argc, char** argv, const char* name, uint32_t def) {
  for (int i = 2; i + 1 < argc; ++i) {
    if (std::strcmp(argv[i], name) == 0) return static_cast<uint32_t>(std::strtoul(argv[i + 1], nullptr, 10));
  }
  return def;
}

volatile std::sig_atomic_t gStop = 0;

}  // namespace

int main(int argc, char** argv) {
  if (argc < 2) {
    std::fprintf(stderr, "usage: %s <data_dir> [options]\n", argv[0]);
    return 2;
  }
  const std::string dataDir = argv[1];
  const voxone::BoardDescriptor& board = voxone::board();
  const voxone::config::BuildContext ctx{voxone::config::catalog(), voxone::builtMechanisms(),
                                         {board.fitted, board.fittedCount}};
  voxone::test::PosixFs fs(dataDir);
  voxone::config::SettingsStore settings(ctx, &fs, "/voxone");
  settings.load();

  voxone::auth::AuthConfig acfg;
  acfg.iterations = argValue(argc, argv, "--iterations", voxone::auth::kMinIterations);
  acfg.clock = nowMs;
  acfg.sessions.idleMs = argValue(argc, argv, "--idle-ms", acfg.sessions.idleMs);
  acfg.sessions.maxAgeMs = argValue(argc, argv, "--max-age-ms", acfg.sessions.maxAgeMs);
  acfg.sessions.capacity = argValue(argc, argv, "--sessions", static_cast<uint32_t>(acfg.sessions.capacity));
  acfg.setup.validMs = argValue(argc, argv, "--setup-valid-ms", acfg.setup.validMs);
  voxone::auth::AuthService auth(
      &fs, "/voxone", voxone::test::pbkdf2Sha256, randomFill, acfg, [](const char* e, const std::string& d) {
        std::fprintf(stderr, "AUTH event=%s%s%s\n", e, d.empty() ? "" : " ", d.c_str());
      });
  auth.begin();
  if (auth.issueSetupCode(nowMs())) {
    std::ofstream(dataDir + "/display_setup_code") << auth.setupCodeDisplay(nowMs()) << "\n";
  }

  const voxone::api::ServiceStates services{"absent", "absent", "absent", "absent"};
  const voxone::api::Sources src{ctx,
                                 settings,
                                 board.name,
                                 services,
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
                                 },
                                 &auth,
                                 nowMs,
                                 [](const std::string& line) { std::fprintf(stderr, "%s\n", line.c_str()); }};

  voxone::api::Router router(src);
  voxone::net::ServerLimits limits;
  limits.requestTimeoutMs = argValue(argc, argv, "--request-timeout-ms", limits.requestTimeoutMs);
  voxone::net::HttpServer server(router, nowMs, limits);
  if (!server.begin(0, true)) {
    std::perror("listen");
    return 1;
  }
  std::printf("LISTENING %u load=%s account=%s\n", server.port(),
              voxone::config::loadStatusId(settings.loadStatus()), voxone::auth::accountStateId(auth.account()));
  std::fflush(stdout);
  std::signal(SIGTERM, [](int) { gStop = 1; });
  std::signal(SIGPIPE, SIG_IGN);
  while (!gStop) server.poll(50);
  const voxone::net::ServerStats& st = server.stats();
  std::fprintf(stderr, "HTTP stats accepted=%u served=%u rejected=%u timeouts=%u malformed=%u\n", st.accepted,
               st.served, st.rejected, st.timeouts, st.malformed);
  return 0;
}
