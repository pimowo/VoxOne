// Host HTTP server for HTTP, JS and Chromium tests: the firmware socket server (net/http_server),
// router (api/api_v2) and auth service (auth/) with the generated web assets, on 127.0.0.1.
// Usage: host_api_server <data_dir> [--iterations N] [--idle-ms N] [--max-age-ms N]
//                                   [--sessions N] [--setup-valid-ms N] [--request-timeout-ms N]
//                                   [--http-idle-ms N] [--queue-ms N] [--reclaim-idle-ms N] [--max-conns N] [--max-queued N]
//                                   [--max-sockets N] [--reject-sockets N] [--max-requests N]
//                                   [--socket-pool N] [--socket-reserve N]   (HTTP server limits)
//                                   [--last-debounce-ms N] [--source radio|bluetooth|home_assistant|none]
// Prints "LISTENING <port> load=<status> account=<state>" on stdout. The host stand-in for the
// device display: the one-time setup code is written to <data_dir>/display_setup_code (outside
// the emulated LittleFS tree) and never printed. Auth events go to stderr (no secrets).
// M3b-2: stations in <data_dir>/voxone/stations.bin and a simulated audio backend under the real
// Engine + Controller (owner thread, 10 ms steps): any saved URL "plays" (PCM frames advance),
// except hosts ending in ".invalid" (connect fails), so the playback API runs end to end.
// M4a: user settings in <data_dir>/voxone/user.cfg, level_control on the Controller level
// register; --source simulates the active source (selection: unsupported_for_source); the
// backend's applied level and its connect count are written to stderr on change ("SIM ...").
// M4b: the WebSocket state channel (/api/v2/ws, net/ws_server + api/ws_feed) on the same port;
//   [--ws-max N] [--ws-ping-ms N] [--ws-idle-ms N] [--ws-stall-ms N] [--ws-out-max N]
//   [--ws-low-water N] [--ws-close-ms N] [--ws-meter-ms N] [--ws-system-ms N] [--ws-static-ms N]
// The simulated VU follows the PCM frames while "playing" (meter section changes). WS events go
// to stderr ("WS event=..."), the counters at exit ("WS stats ...").
// M4d: station search (search/search_service + search_client) in a worker thread, over plain TCP
// to local test upstreams (support/host_search.h, host only: the device uses verified HTTPS):
//   [--search-upstream PORT[,PORT[,PORT]]] (mirrors a, b, c on 127.0.0.1; none = a closed port;
//                                           "tls" = a mirror whose certificate is refused)
//   [--search-connect-ms N] [--search-attempt-ms N] [--search-total-ms N] [--search-body-max N]
//   [--search-interval-ms N] [--search-ttl-ms N]
// "SEARCH ..." lines go to stderr (ids, timings and counters, never the query or URLs).
#include <chrono>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <random>
#include <atomic>
#include <condition_variable>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "api/api_v2.h"
#include "audio/audio_control.h"
#include "audio/audio_engine.h"
#include "audio/level_control.h"
#include "config/user_settings.h"
#include "core/power_state.h"
#include "core/selection_session.h"
#include "radio/radio_player.h"
#include "radio/station_store.h"
#include "api/web_assets.h"
#include "app/mechanisms.h"
#include "auth/auth_service.h"
#include "board/board.h"
#include "config/settings_store.h"
#include "api/ws_feed.h"
#include "net/http_server.h"
#include "net/ws_server.h"
#include "support/pbkdf2_ref.h"
#include "support/host_search.h"
#include "support/posix_fs.h"
#include "search/search_service.h"

#ifndef VOXONE_VERSION
#error "VOXONE_VERSION (from VERSION) is passed by scripts/gen2_tests.py"
#endif

namespace {

uint32_t nowUs() {
  using namespace std::chrono;
  static const steady_clock::time_point t0 = steady_clock::now();
  return static_cast<uint32_t>(duration_cast<microseconds>(steady_clock::now() - t0).count());
}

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

const char* argText(int argc, char** argv, const char* name, const char* def) {
  for (int i = 2; i + 1 < argc; ++i) {
    if (std::strcmp(argv[i], name) == 0) return argv[i + 1];
  }
  return def;
}

volatile std::sig_atomic_t gStop = 0;

// Stand-in for the decoder library: no network, no sound; only the signals the engine reads.
struct SimBackend final : voxone::audio::AudioBackend {
  voxone::audio::BackendStatus st;
  bool connect(const char* url) override {
    const std::string u = url;
    const size_t end = u.find_first_of("/?#:", u.find("//") + 2);
    const std::string host = u.substr(u.find("//") + 2, end == std::string::npos ? std::string::npos : end - u.find("//") - 2);
    const bool fail = host.size() >= 8 && host.compare(host.size() - 8, 8, ".invalid") == 0;
    st.httpStatus = 0;
    st.running = !fail;
    ++connects;
    std::fprintf(stderr, "SIM connect n=%d ok=%d\n", connects, fail ? 0 : 1);
    return !fail;
  }
  void stop() override { st.running = false; }
  void setVolume(uint8_t percent) override {
    // Changes only: the boot level is set asynchronously by the engine and visible in GET /api/v2/audio.
    if (volume >= 0 && percent != volume) std::fprintf(stderr, "SIM level=%u\n", static_cast<unsigned>(percent));
    volume = percent;
  }
  int connects = 0;
  int volume = -1;
  void status(voxone::audio::BackendStatus& out) override {
    if (st.running) {
      st.pcmFrames += 1152;
      st.bitrate = 128000;
      st.sampleRate = 44100;
      st.channels = 2;
      st.bitsPerSample = 16;
      std::snprintf(st.codec, sizeof(st.codec), "%s", "MP3");
      st.vuLeft = static_cast<uint8_t>(40 + (st.pcmFrames / 1152) % 150);
      st.vuRight = static_cast<uint8_t>(30 + (st.pcmFrames / 1152) % 140);
    } else {
      st.vuLeft = 0;
      st.vuRight = 0;
    }
    out = st;
  }
};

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

  voxone::radio::StationStore stations(&fs, "/voxone");
  stations.load();
  voxone::config::UserSettingsStore userSettings(&fs, "/voxone");
  userSettings.load();
  SimBackend backend;
  voxone::audio::Engine engine(backend, voxone::audio::WatchdogConfig{}, [] { return true; },
                               [](const char* line) { std::fprintf(stderr, "AUDIO %s\n", line); });
  voxone::audio::LevelPort* noPort = nullptr;
  voxone::audio::LevelControl boot(userSettings, noPort);  // the startup level, as on the device
  boot.begin(nowMs(), false);
  engine.setVolume(boot.view().output);
  voxone::audio::Controller controller(engine);
  voxone::radio::ControllerPort port(controller);
  voxone::radio::RadioPlayer player(stations, &port);
  voxone::audio::ControllerLevelPort levelPort(controller);
  voxone::audio::LevelControl levels(userSettings, &levelPort,
                                     argValue(argc, argv, "--last-debounce-ms", voxone::audio::LevelControl::kLastSaveDebounceMs));
  levels.begin(nowMs(), false);
  const std::string sourceArg = argText(argc, argv, "--source", "radio");
  const voxone::core::Source source = sourceArg == "bluetooth"        ? voxone::core::Source::Bluetooth
                                      : sourceArg == "home_assistant" ? voxone::core::Source::HomeAssistant
                                      : sourceArg == "none"           ? voxone::core::Source::None
                                                                      : voxone::core::Source::Radio;
  std::atomic<bool> audioStop{false};
  std::thread audioOwner([&] {  // the host "audioCtl" task
    uint32_t lastTick = nowMs();
    while (!audioStop.load()) {
      const uint32_t now = nowMs();
      controller.step(now, false);
      if (now - lastTick >= 50) {
        lastTick = now;
        controller.step(now, true);
      }
      std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
  });

  voxone::net::WsLimits wsLimits;
  wsLimits.maxClients = argValue(argc, argv, "--ws-max", static_cast<uint32_t>(wsLimits.maxClients));
  wsLimits.pingMs = argValue(argc, argv, "--ws-ping-ms", wsLimits.pingMs);
  wsLimits.idleMs = argValue(argc, argv, "--ws-idle-ms", wsLimits.idleMs);
  wsLimits.stallMs = argValue(argc, argv, "--ws-stall-ms", wsLimits.stallMs);
  wsLimits.outMax = argValue(argc, argv, "--ws-out-max", static_cast<uint32_t>(wsLimits.outMax));
  wsLimits.outLowWater = argValue(argc, argv, "--ws-low-water", static_cast<uint32_t>(wsLimits.outLowWater));
  wsLimits.closeMs = argValue(argc, argv, "--ws-close-ms", wsLimits.closeMs);
  voxone::net::WsServer ws(wsLimits, nowMs);

  // Station search: mirrors on 127.0.0.1 (test upstreams), one worker thread.
  std::vector<std::string> connects;
  {
    const std::string ports = argText(argc, argv, "--search-upstream", "1");
    size_t b = 0;
    while (b <= ports.size() && connects.size() < 3) {
      size_t e = ports.find(',', b);
      if (e == std::string::npos) e = ports.size();
      connects.push_back("127.0.0.1:" + ports.substr(b, e - b));
      b = e + 1;
    }
  }
  static const char* const kNames[] = {"mirror-a.test", "mirror-b.test", "mirror-c.test"};
  static const char* const kLabels[] = {"a", "b", "c"};
  std::vector<voxone::search::Mirror> mirrors;
  for (size_t i = 0; i < connects.size(); ++i) mirrors.push_back({kNames[i], 443, kLabels[i], connects[i].c_str()});
  voxone::search::ClientConfig scfg;
  scfg.mirrors = mirrors.data();
  scfg.mirrorCount = mirrors.size();
  scfg.connectTimeoutMs = argValue(argc, argv, "--search-connect-ms", scfg.connectTimeoutMs);
  scfg.attemptMs = argValue(argc, argv, "--search-attempt-ms", scfg.attemptMs);
  scfg.totalMs = argValue(argc, argv, "--search-total-ms", scfg.totalMs);
  scfg.bodyMax = argValue(argc, argv, "--search-body-max", static_cast<uint32_t>(scfg.bodyMax));
  scfg.userAgent = std::string("VoxOne/") + VOXONE_VERSION;
  voxone::search::ServiceConfig svcCfg;
  svcCfg.minIntervalMs = argValue(argc, argv, "--search-interval-ms", svcCfg.minIntervalMs);
  svcCfg.resultTtlMs = argValue(argc, argv, "--search-ttl-ms", svcCfg.resultTtlMs);
  std::mutex wakeLock;
  std::condition_variable wakeCv;
  bool wakePending = false;
  bool workerStop = false;
  voxone::search::SearchService search(svcCfg, [&] {
    std::lock_guard<std::mutex> g(wakeLock);
    wakePending = true;
    wakeCv.notify_one();
    return true;
  });
  std::thread searchWorker([&] {
    voxone::test::TcpTransport transport;
    for (;;) {
      {
        std::unique_lock<std::mutex> g(wakeLock);
        wakeCv.wait(g, [&] { return wakePending || workerStop; });
        if (workerStop) return;
        wakePending = false;
      }
      uint32_t id = 0;
      voxone::search::Query q;
      while (search.takeJob(id, q)) {
        voxone::search::SearchOutcome o = voxone::search::runSearch(transport, q, scfg, nowMs);
        std::fprintf(stderr, "%s\n%s\n", voxone::search::summaryLine(id, o).c_str(),
                     voxone::search::parseLine(id, o).c_str());
        search.finish(id, std::move(o), nowMs());
      }
    }
  });
  // SOFT_STANDBY (M5b) with the device's hooks: entering saves last volume and stops the player.
  voxone::core::PowerState power({[&](uint32_t now) {
                                    levels.standby(now);
                                    player.stop();
                                    std::fprintf(stderr, "POWER state=standby\n");
                                  },
                                  [&](uint32_t now) {
                                    levels.wake(now);
                                    std::fprintf(stderr, "POWER state=on\n");
                                  }});
  const voxone::api::ServiceStates services{"absent", "ready", "absent", "absent"};
  const voxone::api::Sources src{ctx,
                                 settings,
                                 board.name,
                                 services,
                                 [] {
                                   voxone::api::SystemInfo i;
                                   i.firmware = VOXONE_VERSION;
                                   i.build = "host";
                                   i.chip = "host";
                                   i.storageState = "host_dir";
                                   i.networkState = "host";
                                   i.ip = "127.0.0.1";
                                   return i;
                                 },
                                 voxone::api::findWebAsset,
                                 [&controller] { return controller.snapshot(); },
                                 &auth,
                                 nowMs,
                                 [](const std::string& line) { std::fprintf(stderr, "%s\n", line.c_str()); },
                                 &stations,
                                 &player,
                                 &levels,
                                 [source] { return source; },
                                 &ws,
                                 &search,
                                 &power};
  voxone::api::FeedConfig feedCfg;
  feedCfg.meterMs = argValue(argc, argv, "--ws-meter-ms", feedCfg.meterMs);
  feedCfg.systemMs = argValue(argc, argv, "--ws-system-ms", feedCfg.systemMs);
  feedCfg.staticCheckMs = argValue(argc, argv, "--ws-static-ms", feedCfg.staticCheckMs);
  voxone::api::StateFeed feed(src, ws, feedCfg, nullptr, nowUs);  // one thread: no lock needed
  ws.attach(&feed);

  voxone::api::Router router(src);
  voxone::net::ServerLimits limits;
  limits.requestTimeoutMs = argValue(argc, argv, "--request-timeout-ms", limits.requestTimeoutMs);
  limits.idleTimeoutMs = argValue(argc, argv, "--http-idle-ms", limits.idleTimeoutMs);
  limits.queueTimeoutMs = argValue(argc, argv, "--queue-ms", limits.queueTimeoutMs);
  limits.reclaimIdleMs = argValue(argc, argv, "--reclaim-idle-ms", limits.reclaimIdleMs);
  limits.maxConnections = argValue(argc, argv, "--max-conns", static_cast<uint32_t>(limits.maxConnections));
  limits.maxQueued = argValue(argc, argv, "--max-queued", static_cast<uint32_t>(limits.maxQueued));
  limits.maxSockets = argValue(argc, argv, "--max-sockets", static_cast<uint32_t>(limits.maxSockets));
  limits.rejectSockets = argValue(argc, argv, "--reject-sockets", static_cast<uint32_t>(limits.rejectSockets));
  limits.socketReserve = static_cast<int>(argValue(argc, argv, "--socket-reserve", 0u));
  limits.maxRequestsPerConnection = argValue(argc, argv, "--max-requests", limits.maxRequestsPerConnection);
  voxone::net::HttpServer server(router, nowMs, limits);
  server.attachWebSocket(&ws);
  // --socket-pool N (VOX-GEN2-17): emulate a stack with N sockets shared by the listener, the
  // HTTP table and the WebSockets, so the socketReserve budget can be tested on the host.
  const uint32_t pool = argValue(argc, argv, "--socket-pool", 0u);
  if (pool > 0) {
    server.setSocketBudget([&server, &ws, pool] {
      return static_cast<int>(pool) - 1 - static_cast<int>(server.connections()) - static_cast<int>(ws.stats().openNow);
    });
  }
  // --port N: a fixed port (a panel test restarts the "device" on the same address); 0 = any.
  if (!server.begin(static_cast<uint16_t>(argValue(argc, argv, "--port", 0u)), true)) {
    std::perror("listen");
    return 1;
  }
  std::printf("LISTENING %u load=%s account=%s settings=%s\n", server.port(),
              voxone::config::loadStatusId(settings.loadStatus()), voxone::auth::accountStateId(auth.account()),
              voxone::config::userLoadId(userSettings.loadStatus()));
  std::fflush(stdout);
  std::signal(SIGTERM, [](int) { gStop = 1; });
  std::signal(SIGPIPE, SIG_IGN);
  // The HTTP thread is the owner of the stores (as the device's API lock): level and selection
  // housekeeping runs here between polls.
  while (!gStop) {
    server.poll(20);
    const uint32_t now = nowMs();
    levels.tick(now);
    voxone::core::CloseReason why = voxone::core::CloseReason::None;
    if (player.tick(source, now, levels.returnTimeoutMs(), &why)) {
      std::fprintf(stderr, "RADIO selection closed reason=%s\n", voxone::core::closeReasonId(why));
    }
    search.tick(now);
  }
  audioStop = true;
  audioOwner.join();
  {
    std::lock_guard<std::mutex> g(wakeLock);
    workerStop = true;
    wakeCv.notify_one();
  }
  searchWorker.join();
  const voxone::net::ServerStats& st = server.stats();
  std::fprintf(stderr,
               "HTTP stats accepted=%u served=%u rejected=%u timeouts=%u malformed=%u reused=%u queued=%u busy=%u "
               "evicted=%u idle_closed=%u peer_closed=%u conns_max=%u rejected_full=%u full_polls=%u accept_err=%u "
               "budget_polls=%u\n",
               st.accepted, st.served, st.rejected, st.timeouts, st.malformed, st.reused, st.queued, st.busy,
               st.evicted, st.idleClosed, st.peerClosed, st.openMax, st.rejectedFull, st.fullPolls, st.acceptErrors,
               st.budgetPolls);
  const voxone::net::WsStats& w = ws.stats();
  const voxone::api::FeedStats& f = feed.stats();
  std::fprintf(stderr,
               "WS stats opened=%u closed=%u refused_full=%u in=%u out=%u bytes_out=%u pings=%u proto_err=%u "
               "slow=%u idle=%u open_max=%u backlog_max=%u snapshots=%u updates=%u pongs=%u keepalives=%u session_closed=%u "
               "policy_closed=%u refreshes=%u refresh_us_max=%u upgrades=%u\n",
               w.opened, w.closed, w.refusedFull, w.messagesIn, w.messagesOut, w.bytesOut, w.pings, w.protocolErrors,
               w.slowClosed, w.idleClosed, w.openMax, w.backlogMax, f.snapshots, f.updates, f.pongs, f.keepAlives, f.sessionClosed,
               f.policyClosed, f.refreshes, f.refreshUsMax, st.upgrades);
  return 0;
}
