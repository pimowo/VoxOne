#include "api/ws_feed.h"

#include <climits>
#include <utility>

#include "api/json_reader.h"
#include "api/json_writer.h"
#include "radio/station_list.h"

namespace voxone::api {

namespace {

constexpr uint32_t kResyncMinMs = 1000;  // a client's resync builds a snapshot at most this often

class Guard {
 public:
  explicit Guard(FeedLock* l) : l_(l) {
    if (l_ != nullptr) l_->lock();
  }
  ~Guard() {
    if (l_ != nullptr) l_->unlock();
  }
  Guard(const Guard&) = delete;
  Guard& operator=(const Guard&) = delete;

 private:
  FeedLock* l_;
};

// Removes the value of "name": from a writer output (a number written by this firmware).
std::string withoutNumber(const std::string& json, const char* name) {
  const std::string k = std::string("\"") + name + "\":";
  const size_t at = json.find(k);
  if (at == std::string::npos) return json;
  size_t end = at + k.size();
  while (end < json.size() && json[end] >= '0' && json[end] <= '9') ++end;
  return json.substr(0, at + k.size()) + json.substr(end);
}

uint32_t elapsed(uint32_t now, uint32_t since) {
  const uint32_t d = now - since;
  return d > 0x80000000u ? 0 : d;
}

const char* stationNameOf(const Sources& src, uint32_t id) {
  if (src.stations == nullptr || id == 0) return nullptr;
  const radio::Station* st = src.stations->list().find(id);
  return st != nullptr ? st->name.c_str() : nullptr;
}

core::Source activeSourceOf(const Sources& src) { return src.source ? src.source() : core::Source::Radio; }

uint32_t returnTimeoutOf(const Sources& src) {
  return src.levels != nullptr ? src.levels->returnTimeoutMs() : uint32_t{config::UserSettings{}.returnTimeoutS} * 1000u;
}

}  // namespace

const char* StateFeed::sectionName(Section s) {
  switch (s) {
    case Audio:
      return "audio";
    case Meter:
      return "meter";
    case Level:
      return "level";
    case Selection:
      return "selection";
    case Settings:
      return "settings";
    case Config:
      return "config";
    case Stations:
      return "stations";
    case System:
      return "system";
    case SourceList:
      return "sources";
    default:
      return "unknown";
  }
}

StateFeed::StateFeed(const Sources& src, net::WsServer& ws, FeedConfig cfg, FeedLock* lock,
                     std::function<uint32_t()> clockUs)
    : src_(src), ws_(ws), cfg_(cfg), lock_(lock), clockUs_(std::move(clockUs)) {
  clients_.reserve(ws_.limits().maxClients);
}

uint32_t StateFeed::us() const { return clockUs_ ? clockUs_() : 0; }

// The sources' own clock, read with the lock held: never older than a timestamp an HTTP request
// (same lock) left in a session or the selection. The poll's `now` can be older: passing it to
// the session table used to expire, and purge, a session just used by a request.
uint32_t StateFeed::sourceNow(uint32_t pollNow) const { return src_.nowMs ? src_.nowMs() : pollNow; }

void StateFeed::log(const std::string& line) const {
  if (src_.event) src_.event(line);
}

StateFeed::Client* StateFeed::client(uint32_t id) {
  for (Client& c : clients_) {
    if (c.id == id) return &c;
  }
  return nullptr;
}

// Change counter of the source of a section; 0 = no counter (re-read on every tick).
uint32_t StateFeed::sourceCounter(Section s) const {
  switch (s) {
    case Settings:
      return src_.levels != nullptr ? src_.levels->writes() : 0;
    case Config:
      return src_.settings.writes();
    case Stations:
      return src_.stations != nullptr ? src_.stations->writes() : 0;
    default:
      return 0;
  }
}

// One section. key: the content minus fields that change on their own (countdowns), so a change of
// the key is a change of state; data: what is sent.
void StateFeed::build(Section s, uint32_t now, std::string& key, std::string& data) {
  JsonWriter w;
  switch (s) {
    case Audio: {
      if (!src_.audio) {
        w.null();
        break;
      }
      const audio::Snapshot snap = src_.audio();
      const audio::BackendStatus& m = snap.media;
      w.beginObject()
          .field("state", audio::stateId(snap.state))
          .field("error", audio::errorId(snap.error))
          .field("cause", audio::errorId(snap.cause))
          .field("errorClass", audio::errorClassId(snap.errorClass))
          .field("httpStatus", static_cast<uint32_t>(m.httpStatus > 0 ? m.httpStatus : 0))
          .field("tls", net::tlsFailureId(m.tls))
          .field("retries", static_cast<uint32_t>(snap.retries))
          .field("maxRetries", static_cast<uint32_t>(snap.maxRetries))
          .field("session", snap.session)
          .field("attempts", snap.attempts)
          .field("recoveries", snap.recoveries)
          .field("netStalls", snap.netStalls)
          .field("source", snap.hasSource)
          .field("hls", snap.hls)
          .field("codec", m.codec[0] ? m.codec : nullptr)
          .field("sampleRate", m.sampleRate)
          .field("channels", static_cast<uint32_t>(m.channels))
          .field("bitsPerSample", static_cast<uint32_t>(m.bitsPerSample))
          .field("streamStation", m.station[0] ? m.station : nullptr)
          .field("title", m.title[0] ? m.title : nullptr);
      w.field("activeSource", core::sourceId(activeSourceOf(src_)));
      // M4d: a temporary station (search result) has no id; its name only, never a URL.
      radio::NowPlaying np;
      if (src_.radio != nullptr && src_.stations != nullptr) {
        np = src_.radio->nowPlaying(snap, src_.stations->list());
      } else if (snap.sourceTag != radio::kTemporaryTag) {
        np.stationId = snap.sourceTag;
        const char* name = stationNameOf(src_, snap.sourceTag);
        if (name != nullptr) np.name = name;
      }
      w.key("stationId");
      if (np.stationId != 0) {
        w.value(np.stationId);
      } else {
        w.null();
      }
      w.field("stationName", np.name.empty() ? nullptr : np.name.c_str());
      w.field("temporary", np.temporary);
      const uint32_t last = src_.radio != nullptr ? src_.radio->cursor() : 0;
      w.key("lastStationId");
      if (last != 0) {
        w.value(last);
      } else {
        w.null();
      }
      w.field("resumable", src_.radio != nullptr && src_.radio->resumable());
      w.key("requests").beginObject().field("accepted", snap.requestsAccepted).field("applied", snap.requestsApplied);
      w.endObject();
      // Last: excluded from the key (a countdown, valid at the moment of the change).
      w.field("retryInMs", snap.retryInMs).endObject();
      data = w.str();
      key = withoutNumber(data, "retryInMs");
      return;
    }
    case Meter: {
      if (!src_.audio) {
        w.null();
        break;
      }
      const audio::Snapshot snap = src_.audio();
      w.beginObject().field("bitrate", snap.media.bitrate);
      w.key("vu").beginObject().field("left", static_cast<uint32_t>(snap.media.vuLeft));
      w.field("right", static_cast<uint32_t>(snap.media.vuRight)).endObject().endObject();
      data = w.str();
      key.clear();  // only periodic
      return;
    }
    case Level: {
      if (src_.levels == nullptr) {
        w.null();
        break;
      }
      const audio::LevelView v = src_.levels->view();
      uint8_t applied = 0;
      bool transition = false;
      if (src_.audio) {
        const audio::Snapshot snap = src_.audio();
        applied = snap.volume;
        transition = snap.levelTransition;
      }
      writeLevel(w, v, transition, src_.audio ? &applied : nullptr);
      break;
    }
    case Selection: {
      if (src_.radio == nullptr || src_.stations == nullptr) {
        w.null();
        break;
      }
      const radio::SelectionView v = src_.radio->selection(activeSourceOf(src_), now, returnTimeoutOf(src_));
      writeSelection(w, v, stationNameOf(src_, v.stationId));
      data = w.str();
      // leftMs counts down; a new browse/next restarts it (lastEventMs) and must be an update.
      key = withoutNumber(data, "leftMs") + "#" + std::to_string(v.lastEventMs);
      return;
    }
    case Settings:
      if (src_.levels == nullptr) {
        w.null();
        break;
      }
      data = settingsJson(src_);
      key = data;
      return;
    case Config:
      data = configJson(src_);
      key = data;
      return;
    case SourceList:
      data = sourcesJson(src_, false, true);  // admin feed: the HA media host
      key = data;
      return;
    case Stations: {
      if (src_.stations == nullptr) {
        w.null();
        break;
      }
      const radio::StationStore& st = *src_.stations;
      w.beginObject()
          .field("count", static_cast<uint32_t>(st.list().size()))
          .field("max", static_cast<uint32_t>(radio::kMaxStations))
          .field("load", radio::storeLoadId(st.loadStatus()))
          .field("changes", st.writes())
          .field("list", "/api/v2/stations")
          .endObject();
      break;
    }
    case System: {
      const SystemInfo i = src_.system ? src_.system() : SystemInfo{};
      w.beginObject()
          .field("firmware", i.firmware)
          .field("build", i.build)
          .field("board", src_.boardName)
          .field("uptimeS", i.uptimeS);
      w.key("heap").beginObject().field("free", i.heapFree).field("min", i.heapMin).endObject();
      w.key("network").beginObject().field("state", i.networkState).key("rssi");
      if (i.rssi != 0) {
        w.value(static_cast<int64_t>(i.rssi));
      } else {
        w.null();
      }
      w.endObject().endObject();
      data = w.str();
      key = i.firmware + "#" + i.build + "#" + i.networkState;
      return;
    }
    default:
      w.null();
      break;
  }
  data = w.str();
  key = data;
}

// Re-reads the sections that are due. A section gets a new rev when its key changes, or - for
// the periodic ones (meter, system) - when its content changed and the period has passed.
void StateFeed::refresh(uint32_t now, bool force) {
  const uint32_t t0 = us();
  {
    Guard g(lock_);
    const uint32_t t = sourceNow(now);  // for the sources; `now` paces the sections
    for (uint8_t i = 0; i < kSectionCount; ++i) {
      const Section s = static_cast<Section>(i);
      State& st = states_[i];
      uint32_t period = 0;
      bool due = force || !st.built;
      switch (s) {
        case Meter:
          period = cfg_.meterMs;
          due = due || elapsed(now, st.builtMs) >= cfg_.meterMs;
          break;
        case System:
          period = cfg_.systemMs;
          due = due || elapsed(now, st.builtMs) >= cfg_.systemMs;
          break;
        case Settings:
        case Config:
        case Stations:
          due = due || sourceCounter(s) != st.source || elapsed(now, st.builtMs) >= cfg_.staticCheckMs;
          break;
        default:
          due = true;  // audio, level, selection: cheap, every tick
          break;
      }
      if (!due) continue;
      std::string key;
      std::string data;
      st.source = sourceCounter(s);
      build(s, t, key, data);
      st.builtMs = now;
      const bool first = !st.built;
      const bool keyChanged = first || key != st.key;
      const bool dataChanged = data != st.data;
      const bool periodic = period != 0 && (force || elapsed(now, st.publishedMs) >= period);
      if (keyChanged || (dataChanged && (periodic || force))) {
        st.built = true;
        st.key = std::move(key);
        st.data = std::move(data);
        st.publishedMs = now;
        ++st.rev;
      }
    }
  }
  const uint32_t dt = us() - t0;
  ++stats_.refreshes;
  if (dt > stats_.refreshUsMax) stats_.refreshUsMax = dt;
  lastRefreshMs_ = now;
  refreshedOnce_ = true;
}

bool StateFeed::send(Client& c, const std::string& text) { return ws_.sendText(c.id, text); }

void StateFeed::sendHello(Client& c) {
  const net::WsLimits& lim = ws_.limits();
  JsonWriter w;
  w.beginObject()
      .field("type", "hello")
      .field("seq", ++c.seq)
      .field("protocol", kWsProtocolVersion)
      .field("api", "voxone.v2");
  w.key("sections").beginArray();
  for (uint8_t i = 0; i < kSectionCount; ++i) w.value(sectionName(static_cast<Section>(i)));
  w.endArray();
  w.key("limits").beginObject()
      .field("maxMessage", static_cast<uint32_t>(lim.maxMessage))
      .field("pingS", lim.pingMs / 1000)
      .field("idleS", lim.idleMs / 1000)
      .endObject();
  w.key("readOnly").value(true);
  w.endObject();
  send(c, w.str());
}

void StateFeed::sendSnapshot(Client& c, uint32_t now) {
  refresh(now, true);
  JsonWriter w;
  w.beginObject().field("type", "snapshot").field("seq", ++c.seq);
  w.key("revs").beginObject();
  for (uint8_t i = 0; i < kSectionCount; ++i) w.field(sectionName(static_cast<Section>(i)), states_[i].rev);
  w.endObject();
  w.key("state").beginObject();
  for (uint8_t i = 0; i < kSectionCount; ++i) {
    w.key(sectionName(static_cast<Section>(i))).raw(states_[i].data);
    c.sent[i] = states_[i].rev;
  }
  w.endObject().endObject();
  const std::string& text = w.str();
  if (text.size() > stats_.snapshotBytesMax) stats_.snapshotBytesMax = static_cast<uint32_t>(text.size());
  ++stats_.snapshots;
  c.lastSnapshotMs = now;
  c.resyncWanted = false;
  send(c, text);
}

void StateFeed::sendUpdates(Client& c) {
  for (uint8_t i = 0; i < kSectionCount; ++i) {
    if (c.sent[i] == states_[i].rev) continue;
    if (ws_.pending(c.id) > ws_.limits().outLowWater) return;  // coalesce: send the latest later
    JsonWriter w;
    w.beginObject()
        .field("type", "update")
        .field("seq", ++c.seq)
        .field("section", sectionName(static_cast<Section>(i)))
        .field("rev", states_[i].rev);
    w.key("data").raw(states_[i].data);
    w.endObject();
    c.sent[i] = states_[i].rev;
    ++c.updates;
    ++stats_.updates;
    const uint32_t id = c.id;
    if (!send(c, w.str())) return;
    if (client(id) == nullptr) return;  // closed meanwhile (onClosed)
  }
}

// CPU accounting per window (windowMs): published as one consistent set at the window's end.
void StateFeed::account(uint32_t now, uint32_t dtUs, bool countTick) {
  if (!windowStarted_) {
    windowStarted_ = true;
    windowStartMs_ = now;
  }
  windowUs_ += dtUs;
  if (countTick) ++windowTicks_;
  const uint32_t len = elapsed(now, windowStartMs_);
  if (len >= cfg_.windowMs) {
    stats_.windowUs = windowUs_;
    stats_.windowTicks = windowTicks_;
    stats_.windowMs = len;
    windowUs_ = 0;
    windowTicks_ = 0;
    windowStartMs_ = now;
  }
}

void StateFeed::onOpen(uint32_t id, uint32_t now) {
  const uint32_t t0 = us();
  Client c;
  c.id = id;
  const std::string* session = ws_.context(id);
  {
    Guard g(lock_);
    c.serial = src_.auth != nullptr && session != nullptr ? src_.auth->sessionSerial(*session, sourceNow(now)) : 0;
  }
  if (c.serial == 0) {  // expired between the handshake and now
    ++stats_.sessionClosed;
    ws_.close(id, net::ws::kCloseSessionEnded, "session_ended");
    return;
  }
  clients_.push_back(c);
  stats_.clients = static_cast<uint32_t>(clients_.size());
  log("WS event=open id=" + std::to_string(id) + " session=" + std::to_string(c.serial) +
      " clients=" + std::to_string(clients_.size()));
  Client& added = clients_.back();
  sendHello(added);
  if (client(id) != nullptr) sendSnapshot(*client(id), now);
  account(now, us() - t0, false);
}

void StateFeed::onText(uint32_t id, const std::string& text, uint32_t now) {
  Client* c = client(id);
  if (c == nullptr) return;
  JsonObject msg;
  static const char* const kKeys[] = {"type", nullptr};
  const JsonField* type = nullptr;
  if (msg.parse(text) && msg.onlyKeys(kKeys)) type = msg.find("type");
  if (type != nullptr && type->type == JsonField::Type::String) {
    if (type->str == "ping") {
      if (!keepAlive(*c, now)) return;
      JsonWriter w;
      w.beginObject().field("type", "pong").field("seq", ++c->seq).endObject();
      ++stats_.pongs;
      send(*c, w.str());
      return;
    }
    if (type->str == "resync") {
      c->resyncWanted = true;  // served by tick(), at most once per kResyncMinMs
      keepAlive(*c, now);
      return;
    }
    if (type->str == "hello") {
      keepAlive(*c, now);
      return;
    }
  }
  ++stats_.policyClosed;
  ws_.close(id, net::ws::kClosePolicy, "read_only");
}

void StateFeed::onControl(uint32_t id, uint32_t now) {
  Client* c = client(id);
  if (c != nullptr) keepAlive(*c, now);
}

// A valid client frame: the session's idle timer restarts (the absolute age does not). A session
// that is already gone (or replaced) is closed here instead of at the next tick.
bool StateFeed::keepAlive(Client& c, uint32_t now) {
  const uint32_t id = c.id;
  const uint32_t want = c.serial;
  uint32_t serial = 0;
  {
    Guard g(lock_);
    const std::string* session = ws_.context(id);
    serial = src_.auth != nullptr && session != nullptr ? src_.auth->keepAlive(*session, sourceNow(now)) : 0;
  }
  if (serial != 0 && serial == want) {
    ++stats_.keepAlives;
    return true;
  }
  ++stats_.sessionClosed;
  ws_.close(id, net::ws::kCloseSessionEnded, "session_ended");
  return false;
}

void StateFeed::onClosed(uint32_t id, uint16_t code, const char* reason) {
  for (size_t i = 0; i < clients_.size(); ++i) {
    if (clients_[i].id != id) continue;
    log("WS event=close id=" + std::to_string(id) + " code=" + std::to_string(code) + " reason=" +
        (reason != nullptr && reason[0] != 0 ? reason : "none") + " updates=" + std::to_string(clients_[i].updates) +
        " clients=" + std::to_string(clients_.size() - 1));
    clients_.erase(clients_.begin() + static_cast<long>(i));
    stats_.clients = static_cast<uint32_t>(clients_.size());
    return;
  }
}

void StateFeed::checkSessions(uint32_t now) {
  std::vector<uint32_t> gone;
  {
    Guard g(lock_);
    const uint32_t t = sourceNow(now);
    for (const Client& c : clients_) {
      const std::string* session = ws_.context(c.id);
      const uint32_t serial =
          src_.auth != nullptr && session != nullptr ? src_.auth->sessionSerial(*session, t) : 0;
      if (serial == 0 || serial != c.serial) gone.push_back(c.id);
    }
  }
  for (uint32_t id : gone) {
    ++stats_.sessionClosed;
    ws_.close(id, net::ws::kCloseSessionEnded, "session_ended");
  }
}

void StateFeed::tick(uint32_t now) {
  // Clients the server closed (Closing phase) no longer receive anything.
  if (clients_.empty()) {  // nothing is built without a client
    if (windowStarted_) account(now, 0, false);
    return;
  }
  if (refreshedOnce_ && elapsed(now, lastRefreshMs_) < cfg_.tickMs) return;
  const uint32_t t0 = us();
  checkSessions(now);
  const std::vector<uint32_t> open = ws_.openIds();
  refresh(now, false);
  for (uint32_t id : open) {
    Client* c = client(id);
    if (c == nullptr) continue;
    if (c->resyncWanted && elapsed(now, c->lastSnapshotMs) >= kResyncMinMs &&
        ws_.pending(id) <= ws_.limits().outLowWater) {
      sendSnapshot(*c, now);
      continue;
    }
    sendUpdates(*c);
  }
  const uint32_t dt = us() - t0;
  if (dt > stats_.tickUsMax) stats_.tickUsMax = dt;
  account(now, dt, true);
}

}  // namespace voxone::api
