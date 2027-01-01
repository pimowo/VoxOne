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
// M4e: [--wifi 1] simulated Wi-Fi + configuration portal on 127.0.0.2 (see SimWifi), timings
//   [--wifi-delay-ms N] [--wifi-attempt-ms N] [--wifi-dhcp-ms N] [--wifi-boot-attempts N]
//   [--wifi-boot-retry-ms N] [--wifi-ap-retry-ms N] [--wifi-handover-ms N] [--wifi-finish-ms N]
//   [--wifi-scan-min-ms N] [--wifi-scan-ap-wait-ms N] [--wifi-change-delay-ms N] [--wifi-attempts N]
// M4f: [--bt 1] the real SourceManager with a simulated VoxOneBT (SimBt: an identified 0.7.0
//   module, unity PCM, the PCM route applied at once); [--bt-connect-ms N] a phone connects N ms
//   after the start (0 = never), [--bt-disconnect-ms N] ... and disconnects N ms after the start
//   (0 = never), [--bt-absent 1] no module answers (VoxOneBT not offered). The phone plays after
//   PLAY and pauses after PAUSE; metadata and 44,1 kHz only while connected. "BT ..." on stderr.
//   Without --bt, --source fixes the active source as before.
// GEN2-26: [--ha 1] the Home Assistant source (ha::HaSource) in the real SourceManager (also
//   without --bt). Simulated media: a URL with "simframes=N" ends naturally after N decoded
//   frames (finite media, EOF); "simhttp=N" fails with HTTP status N; a host ending in ".invalid"
//   cannot connect (as for stations).
#include <algorithm>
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
#include "api/network_api.h"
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
#include "bt/bt_control.h"
#include "core/source_manager.h"
#include "config/settings_store.h"
#include "ha/ha_source.h"
#include "api/ws_feed.h"
#include "net/http_server.h"
#include "net/ws_server.h"
#include "net/wifi_config.h"
#include "net/wifi_manager.h"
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

// Simulated VoxOneBT module + phone (M4f). Owned by the HTTP thread (the API lock of the device).
class SimBt final : public voxone::bt::Control {
 public:
  bool absent = false;
  uint32_t connectAt = 0;     // ms since start, 0 = never
  uint32_t disconnectAt = 0;  // ms since start, 0 = never
  voxone::core::Route route;

  void tick(uint32_t now) {
    const bool want = !absent && connectAt != 0 && now >= connectAt && (disconnectAt == 0 || now < disconnectAt);
    if (want != connected_) {
      connected_ = want;
      playing_ = false;
      ++connectionSeq_;
      ++metaSeq_;
      std::fprintf(stderr, "BT sim connected=%d\n", connected_ ? 1 : 0);
    }
  }
  voxone::bt::LinkView view() const override {
    voxone::bt::LinkView v;
    if (absent) {
      v.state = voxone::bt::ModuleState::Absent;
      return v;
    }
    v.everSeen = v.compatible = v.pcmUnity = true;
    v.proto = 2;
    v.firmware = "0.7.0";
    v.connected = connected_;
    v.playing = connected_ && playing_;
    v.state = !connected_ ? voxone::bt::ModuleState::Ready
              : playing_  ? voxone::bt::ModuleState::Playing
                          : voxone::bt::ModuleState::Paused;
    if (connected_) {
      v.sampleRate = 44100;
      v.artist = "Zespół Przykładowy";
      v.title = "Utwór z telefonu";
      v.album = "Album przykładowy";
    }
    v.metaSeq = metaSeq_;
    v.connectionSeq = connectionSeq_;
    v.volumeSession = connected_;
    return v;
  }
  voxone::bt::StreamView stream() const override {
    voxone::bt::StreamView s;
    s.route = route.on;
    s.applied = true;
    s.sampleRate = route.sampleRate;
    return s;
  }
  bool usable() const override { return !absent; }
  voxone::bt::CommandResult play() override { return transport(true); }
  voxone::bt::CommandResult pause() override { return transport(false); }
  voxone::bt::CommandResult setVolume(uint8_t absolute) override {
    if (absent) return voxone::bt::CommandResult::NotReady;
    if (!connected_) return voxone::bt::CommandResult::NotConnected;
    std::fprintf(stderr, "BT sim volume=%u\n", static_cast<unsigned>(absolute));
    return voxone::bt::CommandResult::Sent;
  }
  bool takePeerVolume(uint8_t&) override { return false; }
  bool takeSessionStart() override { return false; }

 private:
  voxone::bt::CommandResult transport(bool play) {
    if (absent) return voxone::bt::CommandResult::NotReady;
    if (!connected_) return voxone::bt::CommandResult::NotConnected;
    playing_ = play;
    std::fprintf(stderr, "BT sim playing=%d\n", play ? 1 : 0);
    return voxone::bt::CommandResult::Sent;
  }
  bool connected_ = false;
  bool playing_ = false;
  uint32_t connectionSeq_ = 0;
  uint32_t metaSeq_ = 0;
};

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
    endAt = 0;
    const size_t f = u.find("simframes=");
    if (f != std::string::npos) endAt = st.pcmFrames + std::strtoul(u.c_str() + f + 10, nullptr, 10);
    const size_t h = u.find("simhttp=");
    if (h != std::string::npos) {
      st.httpStatus = static_cast<int>(std::strtoul(u.c_str() + h + 8, nullptr, 10));
      st.running = false;
    }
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
  uint32_t endAt = 0;  // finite media: frames at which the file ends (0 = a stream)
  void status(voxone::audio::BackendStatus& out) override {
    if (st.running && endAt != 0 && st.pcmFrames >= endAt) {
      st.running = false;  // natural end of the file (no failure hint)
      std::fprintf(stderr, "SIM eof\n");
    }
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

// M4e (--wifi): simulated Wi-Fi driver. Fixed test networks (fixture passwords, not secrets):
//   "VoxLab"       WPA2, password "lab-fixture-1"   -> IP 10.0.0.23
//   "VoxLab-2"     WPA2, password "lab-fixture-2"   -> IP 10.0.1.42
//   "Kawiarnia"    open                             -> IP 10.0.2.7
//   "Firma"        WPA2-Enterprise (unsupported)
//   "NoDhcp"       WPA2, password "lab-fixture-3"   -> associates, never an address
//   "<img src=x onerror=alert(1)>"  WPA2, SSID with markup (XSS probe)
// The configuration AP is emulated by a second listener on 127.0.0.2 (same port): requests on it
// carry local = 127.0.0.2 = the portal address. Events are delivered from the owner loop.
struct SimNet {
  const char* ssid;
  const char* password;  // nullptr = open
  voxone::net::Security security;
  int rssi;
  uint8_t channel;
  uint32_t ip;  // 0 = no DHCP
};
const SimNet kSimNets[] = {
    {"VoxLab", "lab-fixture-1", voxone::net::Security::Personal, -48, 6, 0x0A000017},
    {"VoxLab-2", "lab-fixture-2", voxone::net::Security::Personal, -61, 11, 0x0A00012A},
    {"Kawiarnia", nullptr, voxone::net::Security::Open, -70, 1, 0x0A000207},
    {"Firma", nullptr, voxone::net::Security::Enterprise, -66, 6, 0},
    {"NoDhcp", "lab-fixture-3", voxone::net::Security::Personal, -75, 3, 0},
    {"<img src=x onerror=alert(1)>", "lab-fixture-4", voxone::net::Security::Personal, -80, 9, 0x0A000309},
};

struct SimWifi final : voxone::net::WifiPort {
  enum class Ev { Associated, GotIp, Disconnected, ScanDone };
  struct Pending {
    uint32_t at;
    Ev ev;
    voxone::net::Disconnect reason;
    uint32_t ip;
  };
  std::vector<Pending> queue;
  uint32_t (*clock)() = nullptr;
  bool associated = false;
  bool apUp = false;
  uint32_t delayMs = 300;
  bool start() override { return true; }
  bool connect(const voxone::net::WifiCredentials& c) override {
    queue.erase(std::remove_if(queue.begin(), queue.end(), [](const Pending& p) { return p.ev != Ev::ScanDone; }),
                queue.end());
    const uint32_t t = clock() + delayMs;
    for (const SimNet& n : kSimNets) {
      if (c.ssid != n.ssid) continue;
      if (n.security == voxone::net::Security::Enterprise ||
          (n.password == nullptr ? !c.password.empty() : c.password != n.password)) {
        queue.push_back({t, Ev::Disconnected, voxone::net::Disconnect::WrongPassword, 0});
        return true;
      }
      queue.push_back({t, Ev::Associated, voxone::net::Disconnect::Other, 0});
      if (n.ip != 0) queue.push_back({t + 100, Ev::GotIp, voxone::net::Disconnect::Other, n.ip});
      return true;
    }
    queue.push_back({t, Ev::Disconnected, voxone::net::Disconnect::NotFound, 0});
    return true;
  }
  void disconnect() override {
    queue.erase(std::remove_if(queue.begin(), queue.end(), [](const Pending& p) { return p.ev != Ev::ScanDone; }),
                queue.end());
    if (associated) queue.push_back({clock(), Ev::Disconnected, voxone::net::Disconnect::Local, 0});
  }
  bool startAp(const voxone::net::ApCredentials& ap, uint8_t channel) override {
    apUp = true;
    std::fprintf(stderr, "SIM wifi ap=up ssid_len=%u channel=%u\n", static_cast<unsigned>(ap.ssid.size()),
                 static_cast<unsigned>(channel));
    return true;
  }
  void stopAp() override {
    apUp = false;
    std::fprintf(stderr, "SIM wifi ap=down\n");
  }
  size_t apClients() override { return 0; }
  bool startScan() override {
    queue.push_back({clock() + delayMs, Ev::ScanDone, voxone::net::Disconnect::Other, 0});
    return true;
  }
  void random(uint8_t* out, size_t n) override { randomFill(out, n); }

  void drain(voxone::net::WifiManager& m, uint32_t now) {
    std::vector<Pending> due;
    for (auto it = queue.begin(); it != queue.end();) {
      if (static_cast<int32_t>(now - it->at) >= 0) {
        due.push_back(*it);
        it = queue.erase(it);
      } else {
        ++it;
      }
    }
    for (const Pending& p : due) {
      switch (p.ev) {
        case Ev::Associated:
          associated = true;
          m.onAssociated(now);
          break;
        case Ev::GotIp:
          m.onGotIp(p.ip, now);
          break;
        case Ev::Disconnected:
          associated = false;
          m.onDisconnected(p.reason, now);
          break;
        case Ev::ScanDone: {
          std::vector<voxone::net::ScanEntry> list;
          for (const SimNet& n : kSimNets) list.push_back({n.ssid, n.rssi, n.channel, n.security, false});
          m.onScanDone(std::move(list), now);
          break;
        }
      }
    }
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
  const bool btSim = argValue(argc, argv, "--bt", 0u) != 0;
  SimBt simBt;
  simBt.absent = argValue(argc, argv, "--bt-absent", 0u) != 0;
  simBt.connectAt = argValue(argc, argv, "--bt-connect-ms", 0u);
  simBt.disconnectAt = argValue(argc, argv, "--bt-disconnect-ms", 0u);
  voxone::core::SourcePorts sourcePorts;
  sourcePorts.radioActive = [&controller] {
    const voxone::audio::State st = controller.snapshot().state;
    return st == voxone::audio::State::Playing || st == voxone::audio::State::Connecting ||
           st == voxone::audio::State::Retrying || st == voxone::audio::State::WaitingNetwork;
  };
  sourcePorts.radioStop = [&player] { player.stop(); };
  sourcePorts.radioResume = [&player] { player.resume(); };
  sourcePorts.route = [&simBt](const voxone::core::Route& r) {
    simBt.route = r;
    std::fprintf(stderr, "BT route=%s rate=%u gen=%u\n", r.on ? "on" : "off", r.sampleRate, r.generation);
  };
  sourcePorts.routeApplied = [](uint32_t) { return true; };
  const bool haSim = argValue(argc, argv, "--ha", 0u) != 0;
  voxone::ha::HaSource haSource(&port);
  sourcePorts.homeAssistant = haSim;
  sourcePorts.haStop = [&haSource] { haSource.leave(); };
  voxone::core::SourceManager sourceManager(std::move(sourcePorts));
  const bool managed = btSim || haSim;
  auto activeSource = [&sourceManager, managed, source] { return managed ? sourceManager.active() : source; };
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
  // M4e: --wifi 1 = simulated Wi-Fi with wifi.cfg in <data_dir>/voxone (no file: portal mode).
  const bool wifiSim = argValue(argc, argv, "--wifi", 0u) != 0;
  SimWifi simWifi;
  simWifi.clock = nowMs;
  simWifi.delayMs = argValue(argc, argv, "--wifi-delay-ms", simWifi.delayMs);
  voxone::net::WifiConfigStore wifiStore(&fs, "/voxone");
  voxone::net::WifiTiming wifiTiming;
  wifiTiming.attemptMs = argValue(argc, argv, "--wifi-attempt-ms", wifiTiming.attemptMs);
  wifiTiming.dhcpMs = argValue(argc, argv, "--wifi-dhcp-ms", wifiTiming.dhcpMs);
  wifiTiming.bootAttempts = static_cast<uint8_t>(argValue(argc, argv, "--wifi-boot-attempts", wifiTiming.bootAttempts));
  wifiTiming.bootRetryMs = argValue(argc, argv, "--wifi-boot-retry-ms", wifiTiming.bootRetryMs);
  wifiTiming.apRetryMs = argValue(argc, argv, "--wifi-ap-retry-ms", wifiTiming.apRetryMs);
  wifiTiming.handoverMs = argValue(argc, argv, "--wifi-handover-ms", wifiTiming.handoverMs);
  wifiTiming.finishMs = argValue(argc, argv, "--wifi-finish-ms", wifiTiming.finishMs);
  wifiTiming.scanMinMs = argValue(argc, argv, "--wifi-scan-min-ms", wifiTiming.scanMinMs);
  wifiTiming.scanApWaitMs = argValue(argc, argv, "--wifi-scan-ap-wait-ms", wifiTiming.scanApWaitMs);
  wifiTiming.changeDelayMs = argValue(argc, argv, "--wifi-change-delay-ms", wifiTiming.changeDelayMs);
  wifiTiming.attemptsPerWindow =
      static_cast<uint8_t>(argValue(argc, argv, "--wifi-attempts", wifiTiming.attemptsPerWindow));
  voxone::net::WifiManager wifi(simWifi, wifiStore, wifiTiming,
                                [](const std::string& l) { std::fprintf(stderr, "%s\n", l.c_str()); });
  constexpr uint32_t kSimApAddress = 0x7F000002;  // 127.0.0.2
  voxone::api::NetworkApi netApi(wifi, randomFill, kSimApAddress, "127.0.0.2");
  const voxone::api::ServiceStates services{"absent", "ready", "absent", "absent"};
  const voxone::api::Sources src{ctx,
                                 settings,
                                 board.name,
                                 services,
                                 [&wifi, wifiSim] {
                                   voxone::api::SystemInfo i;
                                   i.firmware = VOXONE_VERSION;
                                   i.build = "host";
                                   i.chip = "host";
                                   i.storageState = "host_dir";
                                   i.networkState = wifiSim ? voxone::net::netStateId(wifi.status().state) : "host";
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
                                 activeSource,
                                 &ws,
                                 &search,
                                 &power,
                                 wifiSim ? &netApi : nullptr,
                                 voxone::api::findPortalAsset,
                                 managed ? &sourceManager : nullptr,
                                 btSim ? &simBt : nullptr,
                                 haSim ? &haSource : nullptr};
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
  voxone::net::HttpServer apServer(router, nowMs, limits);  // the configuration AP (--wifi)
  if (wifiSim) {
    if (!apServer.beginAddress(kSimApAddress, server.port())) {
      std::perror("listen ap");
      return 1;
    }
    netApi.setPortalHost("127.0.0.2:" + std::to_string(server.port()));
    wifi.begin(nowMs());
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
    server.poll(wifiSim ? 10 : 20);
    if (wifiSim) apServer.poll(10);
    const uint32_t now = nowMs();
    if (wifiSim) {
      simWifi.drain(wifi, now);
      wifi.tick(now);
    }
    levels.tick(now);
    if (btSim) {
      simBt.tick(now);
      sourceManager.tick(voxone::bt::facts(simBt.view(), simBt.usable(), true), now);
    } else if (haSim) {
      sourceManager.tick(voxone::core::BtFacts{}, now);
    }
    voxone::core::CloseReason why = voxone::core::CloseReason::None;
    if (player.tick(activeSource(), now, levels.returnTimeoutMs(), &why)) {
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
