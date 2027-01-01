// WebSocket state channel of API v2 (M4b, VOX-GEN2-14): GET /api/v2/ws, read-only.
//
// Protocol "voxone.v2" version 1 (docs/GEN2_API.md, section "WebSocket"). After the handshake the
// server sends `hello`, then a full `snapshot` of every section; afterwards one `update` per
// changed section, each with the section's complete new content. Every message on a connection
// carries `seq`, consecutive from 1 (a gap means a broken client; it sends `resync` or
// reconnects). Each section also has `rev`, monotonic per boot, the same for every client.
//
// Sections and their sources (the same objects REST uses; no second copy of the state):
//   audio      AudioService snapshot (state, errors, retries, session, codec, metadata, saved
//              station id/name, requests, active source, last station) - no URL
//   meter      bitrate and VU, at most once per meterMs
//   level      LevelControl view + the level the service applied
//   selection  station selection (RadioPlayer)
//   settings   = GET /api/v2/settings      config = GET /api/v2/config
//   stations   count/limit/load/changes only (names and URLs: GET /api/v2/stations)
//   system     firmware, build, board, uptime, heap, network state and RSSI (no IP, no MAC);
//              uptime/heap/RSSI at most once per systemMs
//   sources    = GET /api/v2/sources without the link/stream counters (M4f: active source,
//              available ones, VoxOneBT state, metadata and route; no MAC, no names)
// Coalescing instead of queues: a section that changes several times before a client can take
// more data (backlog > outLowWater) is sent once, with its latest content. Nothing is built while
// no client is connected.
//
// Sessions: the handshake needs the administrator session (cookie) like any admin GET; the feed
// re-checks it on every tick (without refreshing it) and closes with 4001 when it is gone
// (logout, idle/absolute expiry, password change, eviction by a 5th login). M4c: every valid
// client frame (pong to the server's ping, ping, accepted message) refreshes the session idle
// timer, never its absolute age; a server ping nobody answers refreshes nothing. The console factory
// reset holds the API lock until ESP.restart(), so its streams end with the restart (no close).
// Client messages: {"type":"ping"} -> pong, {"type":"resync"} -> new snapshot, {"type":"hello"}
// ignored; anything else closes with 1008 (no commands: state changes stay in REST + CSRF).
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include "api/api_v2.h"
#include "net/ws_server.h"

namespace voxone::api {

constexpr const char* kWsPath = "/api/v2/ws";
constexpr const char* kWsSubprotocol = "voxone.v2";
constexpr uint32_t kWsProtocolVersion = 1;

struct FeedConfig {
  uint32_t tickMs = 100;          // sections re-read at most this often
  uint32_t meterMs = 1000;        // bitrate + VU
  uint32_t systemMs = 10000;      // uptime, heap, RSSI
  uint32_t staticCheckMs = 5000;  // settings/config/stations re-read without a counter change
  uint32_t windowMs = 10000;      // FeedStats window (CPU cost)
};

struct FeedStats {
  uint32_t clients = 0;
  uint32_t snapshots = 0;
  uint32_t updates = 0;
  uint32_t pongs = 0;
  uint32_t keepAlives = 0;  // valid client frames that refreshed the session idle timer
  uint32_t sessionClosed = 0;
  uint32_t policyClosed = 0;
  uint32_t refreshes = 0;
  uint32_t refreshUsMax = 0;     // one refresh of the due sections (reading + JSON)
  uint32_t tickUsMax = 0;        // one feed tick: sessions, refresh, updates queued
  uint32_t snapshotBytesMax = 0;
  // Last complete window of FeedConfig::windowMs (32-bit values: safe to read from another task):
  // time spent in tick() + onOpen/resync snapshots, and the number of ticks.
  uint32_t windowUs = 0;
  uint32_t windowTicks = 0;
  uint32_t windowMs = 0;
};

// Serialises access to Sources (the device's API mutex); never held while the WebSocket table
// is called back.
class FeedLock {
 public:
  virtual ~FeedLock() = default;
  virtual void lock() = 0;
  virtual void unlock() = 0;
};

class StateFeed final : public net::WsApp {
 public:
  enum Section : uint8_t { Audio, Meter, Level, Selection, Settings, Config, Stations, System, SourceList, kSectionCount };
  static const char* sectionName(Section s);

  StateFeed(const Sources& src, net::WsServer& ws, FeedConfig cfg = {}, FeedLock* lock = nullptr,
            std::function<uint32_t()> clockUs = nullptr);

  void onOpen(uint32_t id, uint32_t nowMs) override;
  void onText(uint32_t id, const std::string& text, uint32_t nowMs) override;
  void onControl(uint32_t id, uint32_t nowMs) override;
  void onClosed(uint32_t id, uint16_t code, const char* reason) override;
  void tick(uint32_t nowMs) override;

  const FeedStats& stats() const { return stats_; }
  uint32_t revision(Section s) const { return states_[s].rev; }

 private:
  struct State {
    uint32_t rev = 0;
    bool built = false;
    std::string key;   // content without volatile fields (retry countdown, selection time left)
    std::string data;  // content sent
    uint32_t builtMs = 0;
    uint32_t publishedMs = 0;
    uint32_t source = 0;  // change counter of the source when last built
  };
  struct Client {
    uint32_t id = 0;
    uint32_t serial = 0;  // session serial (logs only)
    uint32_t seq = 0;
    std::array<uint32_t, kSectionCount> sent{};
    uint32_t updates = 0;
    uint32_t lastSnapshotMs = 0;
    bool resyncWanted = false;
  };

  void refresh(uint32_t now, bool force);
  void build(Section s, uint32_t now, std::string& key, std::string& data);
  uint32_t sourceCounter(Section s) const;
  void sendHello(Client& c);
  void sendSnapshot(Client& c, uint32_t now);
  void sendUpdates(Client& c);
  bool send(Client& c, const std::string& text);
  Client* client(uint32_t id);
  void checkSessions(uint32_t now);
  bool keepAlive(Client& c, uint32_t now);  // false: session gone, stream closed
  void log(const std::string& line) const;
  uint32_t us() const;
  uint32_t sourceNow(uint32_t pollNow) const;

  const Sources& src_;
  net::WsServer& ws_;
  FeedConfig cfg_;
  FeedLock* lock_;
  std::function<uint32_t()> clockUs_;
  std::array<State, kSectionCount> states_{};
  std::vector<Client> clients_;
  uint32_t lastRefreshMs_ = 0;
  bool refreshedOnce_ = false;
  uint32_t windowStartMs_ = 0;
  bool windowStarted_ = false;
  uint32_t windowUs_ = 0;
  uint32_t windowTicks_ = 0;
  void account(uint32_t now, uint32_t dtUs, bool countTick);
  FeedStats stats_;
};

}  // namespace voxone::api
