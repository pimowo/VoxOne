// HTTP API v2 and static WWW routing, independent of the socket server (net/http_server).
// M2c: public reads; the only writes are the local administrator's auth endpoints and
// PUT/PATCH /api/v2/config/hardware (audio_out), each behind a session, a CSRF token and an
// Origin check. M3b-2: the station list (GET needs the session, writes also CSRF) and
// POST /api/v2/playback (play a saved station by id, next, previous, stop, volume). Route,
// method, auth, Content-Type and size are decided from the head alone (Router::accept), so a
// rejected request body is never read. Station URLs appear only in the administrator's
// /api/v2/stations answers, never in public JSON or logs. VOX-GEN2-13 (M4a): user settings
// (GET /api/v2/settings public, PATCH with session + CSRF), playback volume/MUTE through
// audio/level_control (limit, LINE: unsupported_in_output_mode), the station selection
// (browse/next/previous/select/confirm/cancel: only confirm plays) and PLAY without a station
// (no_media). VOX-GEN2-16 (M4d): station search GET /api/v2/stations/search (administrator,
// search/search_service: one search at a time in a worker, results in RAM), playing a result
// without saving it (playback "play" with searchId + result: a temporary station, radio_player)
// and adding a result (POST /api/v2/stations with searchId + result). See docs/GEN2_API.md.
#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>
#include <utility>
#include <vector>

#include "audio/audio_engine.h"
#include "audio/level_control.h"
#include "auth/auth_service.h"
#include "bt/bt_control.h"
#include "config/capabilities.h"
#include "config/settings_store.h"
#include "core/power_state.h"
#include "core/selection_session.h"
#include "core/source_manager.h"
#include "ha/ha_source.h"
#include "net/http_message.h"
#include "net/http_server.h"
#include "radio/radio_player.h"
#include "radio/station_store.h"
#include "search/search_service.h"

namespace voxone::api {

class NetworkApi;  // api/network_api.h (M4e)

// Runtime facts for /api/v2/system. Must never contain credentials.
struct SystemInfo {
  std::string firmware;
  std::string build;
  std::string chip;
  uint32_t psramBytes = 0;
  uint32_t flashBytes = 0;
  uint32_t uptimeS = 0;
  uint32_t heapFree = 0;
  uint32_t heapMin = 0;
  std::string storageState;
  uint32_t storageTotal = 0;
  uint32_t storageUsed = 0;
  std::string networkState;
  std::string ip;
  int rssi = 0;  // dBm, 0 = unknown / not connected (M4b)
};

// State of the service behind each slot this boot: "ready", "failed" or "absent".
using ServiceStates = std::array<const char*, config::kSlotCount>;

struct Asset {
  const char* type;
  const uint8_t* data;
  size_t size;
};

struct Sources {
  const config::BuildContext& ctx;
  config::SettingsStore& settings;
  const char* boardName;
  const ServiceStates& services;
  std::function<SystemInfo()> system;
  std::function<bool(const std::string& path, Asset& out)> asset;  // "/", "/app.mjs", ...
  // Audio service state for /api/v2/audio (read-only); empty = no audio service in this image.
  std::function<audio::Snapshot()> audio;
  // Local administrator; nullptr = no write API at all (every write answers 503).
  auth::AuthService* auth = nullptr;
  std::function<uint32_t()> nowMs;  // monotonic milliseconds (sessions, limiter)
  // Non-secret write events for the console log ("CONFIG write ...", "RADIO ..."); may be empty.
  std::function<void(const std::string& line)> event;
  // Station list (nullptr = no station routes) and player (nullptr = no audio service: playback
  // answers 503 audio_unavailable; the list can still be edited).
  radio::StationStore* stations = nullptr;
  radio::RadioPlayer* radio = nullptr;
  // User settings and the output level (nullptr = no /api/v2/settings; playback volume/mute
  // answer 503 audio_unavailable).
  audio::LevelControl* levels = nullptr;
  // Active source (empty = radio, the only source of this image). Selection actions for a
  // source without a list answer 409 unsupported_for_source.
  std::function<core::Source()> source = nullptr;
  // M4b: WebSocket table of the HTTP server (nullptr = no /api/v2/ws). The router checks its
  // limit before answering 101; the state itself comes from api/ws_feed (StateFeed).
  net::WsServer* ws = nullptr;
  // M4d: station search (nullptr = no /api/v2/stations/search; playback / add by result answer
  // 404 search_not_found).
  search::SearchService* search = nullptr;
  // M5b: SOFT_STANDBY (nullptr = no standby in this image). playback "standby" enters it; an
  // accepted explicit play (play, play by station or result, confirm) wakes it (UX-PWR-004).
  core::PowerState* power = nullptr;
  // M4e: Wi-Fi (nullptr = no /api/v2/network and no portal). A request that arrived on the
  // configuration AP sees only the portal (portalAsset files + /api/v2/onboarding*).
  NetworkApi* network = nullptr;
  std::function<bool(const std::string& path, Asset& out)> portalAsset = nullptr;
  // M4f: the source manager (nullptr = radio only: no PUT /api/v2/sources) and VoxOneBT
  // (nullptr = no module link in this image: BT is never listed).
  core::SourceManager* sourceManager = nullptr;
  bt::Control* bt = nullptr;
  // GEN2-26: the Home Assistant source (nullptr = not in this image: no /api/v2/ha/media, the
  // source is never listed). Media only while it is the active source (409 source_not_active).
  ha::HaSource* ha = nullptr;
};

using Response = net::HttpResponse;

constexpr size_t kAuthBodyMax = 1024;    // setup, login, logout, password
constexpr size_t kConfigBodyMax = 4096;  // config/hardware
constexpr size_t kStationBodyMax = 2048;  // stations: name (64 B) + URL (256 B), escapes included
constexpr size_t kPlaybackBodyMax = 1024;
constexpr size_t kSettingsBodyMax = 1024;
constexpr size_t kSourcesBodyMax = 256;
constexpr size_t kHaMediaBodyMax = 4096;  // GEN2-26: URL (768 B) + metadata (3 x 128 B), escapes included
constexpr const char* kSessionCookie = "vx_session";

class Router final : public net::HttpHandler {
 public:
  explicit Router(const Sources& src) : src_(src) {}
  bool accept(const net::HttpRequest& head, Response& err, size_t& maxBody) override;
  Response handle(net::HttpRequest& request) override;
  Response error(int status) override;

 private:
  const Sources& src_;
};

// Convenience for tests: a body-less request without cookies (reads, 404/405 checks).
Response handle(const Sources& src, const std::string& method, const std::string& path);

// Individual documents (also used to dump the API in test evidence).
std::string catalogJson(const Sources& src);
std::string configJson(const Sources& src);
std::string sessionJson(const Sources& src, const auth::SessionView& v);
std::string systemJson(const Sources& src);
// Optional parts of GET /api/v2/audio (M4a): output level and station selection.
struct AudioExtras {
  const audio::LevelView* level = nullptr;
  const radio::SelectionView* selection = nullptr;
  const char* selectionName = nullptr;  // saved name of selection->stationId
  core::Source source = core::Source::Radio;
  uint32_t lastStationId = 0;  // station played last (resume target), 0 = none
  // M4d: the station of the stream (saved id + name, or a temporary search result's name);
  // nullptr = derived from s.sourceTag and stationName.
  const radio::NowPlaying* now = nullptr;
  bool resumable = false;  // PLAY without a station has a target (also a temporary one)
};
// Never contains the source URL; stationName = saved name of s.sourceTag (nullptr = unknown).
std::string audioJson(const audio::Snapshot& s, const char* stationName = nullptr, const AudioExtras* extra = nullptr);
// GET /api/v2/settings (no secrets).
std::string settingsJson(const Sources& src);
// GET /api/v2/sources (M4f): active source, the available ones in UX-SRC-005 order and VoxOneBT
// (state, metadata, route; counters only with `counters`, the WebSocket section leaves them out).
// No MAC, no module or phone name.
// admin: the HA media host is included (WebSocket feed); the public GET never carries it.
std::string sourcesJson(const Sources& src, bool counters = true, bool admin = false);
core::BtFacts btFacts(const Sources& src);
// Shared by GET /api/v2/audio and the WebSocket state (one writer per object, M4b).
class JsonWriter;
void writeLevel(JsonWriter& w, const audio::LevelView& l, bool transition, const uint8_t* applied);
void writeSelection(JsonWriter& w, const radio::SelectionView& v, const char* name);
// Administrator only (contains the URLs).
std::string stationsJson(const Sources& src);
// M4d: a search as the poll answers it (administrator only: result URLs).
std::string searchJson(const Sources& src, const search::SearchSnapshot& s);

}  // namespace voxone::api
