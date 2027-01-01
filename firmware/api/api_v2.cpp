#include "api/api_v2.h"

#include <cstring>

#include "api/json_reader.h"
#include "api/json_writer.h"
#include "api/network_api.h"
#include "net/ws_frame.h"
#include "net/ws_server.h"

namespace voxone::api {

namespace {

using config::Availability;
using config::CatalogItem;
using config::Category;
using config::Selection;
using config::Slot;

constexpr const char* kApi = "voxone.v2";
constexpr const char* kJson = "application/json; charset=utf-8";

void selection(JsonWriter& w, const char* name, const Selection& s) {
  w.key(name).beginObject();
  for (Slot slot : config::kSlots) {
    const std::string& v = s.slot(slot);
    w.key(config::slotKey(slot));
    if (v.empty()) {
      w.null();
    } else {
      w.value(v);
    }
  }
  w.key("options").beginArray();
  for (const std::string& id : s.options) w.value(id);
  w.endArray().endObject();
}

bool isDefault(const Selection& defaults, const CatalogItem& item) {
  for (Slot slot : config::kSlots) {
    if (defaults.slot(slot) == item.id) return true;
  }
  return false;
}

constexpr const char* kPageCsp =
    "default-src 'self'; script-src 'self'; style-src 'self'; connect-src 'self'; img-src 'self'; "
    "object-src 'none'; base-uri 'none'; form-action 'none'; frame-ancestors 'none'";
constexpr const char* kApiCsp = "default-src 'none'; frame-ancestors 'none'";

Response json(int status, std::string body) {
  Response r;
  r.status = status;
  r.contentType = kJson;
  r.body = std::move(body);
  r.headers = {{"Cache-Control", "no-store"},
               {"X-Content-Type-Options", "nosniff"},
               {"Content-Security-Policy", kApiCsp},
               {"Referrer-Policy", "no-referrer"}};
  return r;
}

Response fail(int status, const char* code, const char* message, const char* reason = nullptr,
              const char* field = nullptr) {
  JsonWriter w;
  w.beginObject().key("error").beginObject().field("code", code).field("message", message);
  if (reason != nullptr) w.field("reason", reason);
  if (field != nullptr) w.field("field", field);
  w.endObject().endObject();
  return json(status, w.str());
}

}  // namespace

Response jsonResponse(int status, std::string body) { return json(status, std::move(body)); }

Response failResponse(int status, const char* code, const char* message, const char* reason, const char* field) {
  return fail(status, code, message, reason, field);
}

// Output level (M4a). volume = user scale 0..100, output = level requested by the mapping
// (the snapshot's top-level "volume" is the level the audio service applied; the WebSocket
// level section carries it as "applied").
void writeLevel(JsonWriter& w, const audio::LevelView& l, bool transition, const uint8_t* applied) {
  w.beginObject()
      .field("outputMode", config::outputModeId(l.settings.outputMode))
      .field("volume", static_cast<uint32_t>(l.volume))
      .field("muted", l.muted)
      .field("maxVolume", static_cast<uint32_t>(l.settings.maxVolume))
      .field("output", static_cast<uint32_t>(l.output))
      .field("volumeAdjustable", l.volumeAdjustable)
      .field("muteAvailable", l.muteAvailable)
      .field("encoderMode", config::encoderModeId(l.settings.encoderMode))
      .field("encoderModeEffective", config::encoderModeId(l.encoderEffective))
      .field("transition", transition);
  if (applied != nullptr) w.field("applied", static_cast<uint32_t>(*applied));
  w.endObject();
}

// Station selection (M4a): ids and names only, never URLs.
void writeSelection(JsonWriter& w, const radio::SelectionView& v, const char* name) {
  w.beginObject().field("open", v.open).field("source", core::sourceId(v.source));
  w.key("stationId");
  if (v.open) {
    w.value(v.stationId);
  } else {
    w.null();
  }
  w.field("stationName", v.open ? name : nullptr);
  w.key("index");
  if (v.open && v.index >= 0) {
    w.value(static_cast<int64_t>(v.index));
  } else {
    w.null();
  }
  w.field("count", v.count).field("timeoutS", v.timeoutMs / 1000).field("leftMs", v.leftMs);
  w.field("opened", v.opened).field("lastClose", core::closeReasonId(v.lastClose)).endObject();
}

namespace {

void levelObject(JsonWriter& w, const audio::LevelView& l, bool transition) {
  w.key("level");
  writeLevel(w, l, transition, nullptr);
}

void selectionObject(JsonWriter& w, const radio::SelectionView& v, const char* name) {
  w.key("selection");
  writeSelection(w, v, name);
}

}  // namespace

std::string catalogJson(const Sources& src) {
  const config::Catalog& cat = src.ctx.catalog;
  const Selection& eff = src.settings.effective();
  const Selection defaults = config::defaultSelection(src.ctx);

  JsonWriter w;
  w.beginObject().field("api", kApi).field("board", src.boardName);
  w.key("categories").beginArray();
  for (Category c : config::kCategories) {
    w.beginObject().field("id", config::categoryId(c)).field("name", config::categoryName(c));
    w.endObject();
  }
  w.endArray();

  w.key("items").beginArray();
  for (size_t i = 0; i < cat.count; ++i) {
    const CatalogItem& it = cat.items[i];
    const Availability a = config::availability(src.ctx, it, eff);
    w.beginObject()
        .field("id", it.id)
        .field("name", it.name)
        .field("category", config::categoryId(it.category))
        .field("maturity", config::maturityId(it.maturity))
        .field("available", a.available())
        .field("default", isDefault(defaults, it))
        .field("targetDefault", it.targetDefault);
    w.key("requires").beginObject();
    w.key("mechanisms").beginArray();
    for (const char* m : it.mechanisms) {
      if (m != nullptr) w.value(m);
    }
    w.endArray().field("boardFitted", it.needsBoardFitted).field("option", it.needsOption);
    w.endObject();
    w.key("unavailable");
    if (a.available()) {
      w.null();
    } else {
      w.beginObject()
          .field("code", config::unavailableId(a.reason))
          .field("text", config::unavailableText(a.reason))
          .field("detail", a.detail)
          .endObject();
    }
    w.endObject();
  }
  w.endArray();

  // Capabilities: only what really works on this board and build.
  w.key("capabilities").beginArray();
  for (size_t i = 0; i < cat.count; ++i) {
    if (config::availability(src.ctx, cat.items[i], eff).available()) w.value(cat.items[i].id);
  }
  w.endArray().endObject();
  return w.str();
}

std::string configJson(const Sources& src) {
  const config::SettingsStore& s = src.settings;
  JsonWriter w;
  w.beginObject().field("api", kApi);
  w.key("format").beginObject().field("magic", "VXHW").field("version", uint32_t{config::kConfigVersion});
  w.endObject();
  w.key("load").beginObject().field("status", config::loadStatusId(s.loadStatus()));
  w.key("reason");
  if (s.decodeError() == config::DecodeError::None) {
    w.null();
  } else {
    w.value(config::decodeErrorId(s.decodeError()));
  }
  w.endObject();
  selection(w, "stored", s.stored());
  selection(w, "effective", s.effective());
  selection(w, "default", config::defaultSelection(src.ctx));
  w.key("issues").beginArray();
  for (const config::Issue& i : s.issues()) {
    w.beginObject().field("key", i.key).field("value", i.value).field("code", i.code).endObject();
  }
  w.endArray();
  w.field("restartRequired", s.restartRequired());
  w.key("services").beginObject();
  for (Slot slot : config::kSlots) {
    w.field(config::slotKey(slot), src.services[static_cast<size_t>(slot)]);
  }
  w.endObject();
  // M2c: audio_out, M5b: input - changed by the logged-in administrator (PUT
  // /api/v2/config/hardware, one key per request, applied after a restart).
  w.field("writable", src.auth != nullptr);
  w.key("writableKeys").beginArray();
  if (src.auth != nullptr) w.value("audio_out").value("input");
  w.endArray().endObject();
  return w.str();
}

std::string systemJson(const Sources& src) {
  const SystemInfo i = src.system();
  JsonWriter w;
  w.beginObject()
      .field("api", kApi)
      .field("product", "VoxOne")
      .field("firmware", i.firmware)
      .field("build", i.build)
      .field("board", src.boardName)
      .field("chip", i.chip)
      .field("psramBytes", i.psramBytes)
      .field("flashBytes", i.flashBytes)
      .field("uptimeS", i.uptimeS);
  w.key("power");
  if (src.power != nullptr) {
    w.beginObject().field("state", core::powerModeId(src.power->mode()))
        .field("cause", core::powerCauseId(src.power->lastCause())).endObject();
  } else {
    w.null();
  }
  w.key("heap").beginObject().field("free", i.heapFree).field("min", i.heapMin).endObject();
  w.key("storage").beginObject().field("state", i.storageState).field("totalBytes", i.storageTotal);
  w.field("usedBytes", i.storageUsed).endObject();
  w.key("network").beginObject().field("state", i.networkState).field("ip", i.ip).key("rssi");
  if (i.rssi != 0) {
    w.value(static_cast<int64_t>(i.rssi));
  } else {
    w.null();
  }
  w.endObject();
  w.endObject();
  return w.str();
}

std::string audioJson(const audio::Snapshot& s, const char* stationName, const AudioExtras* extra) {
  const audio::BackendStatus& m = s.media;
  JsonWriter w;
  w.beginObject()
      .field("api", kApi)
      .field("state", audio::stateId(s.state))
      .field("error", audio::errorId(s.error))
      .field("cause", audio::errorId(s.cause))
      .field("errorClass", audio::errorClassId(s.errorClass))
      .field("httpStatus", static_cast<uint32_t>(m.httpStatus > 0 ? m.httpStatus : 0))
      .field("tls", net::tlsFailureId(m.tls))
      .field("retries", static_cast<uint32_t>(s.retries))
      .field("maxRetries", static_cast<uint32_t>(s.maxRetries))
      .field("retryInMs", s.retryInMs)
      .field("session", s.session)
      .field("attempts", s.attempts)
      .field("recoveries", s.recoveries)
      .field("netStalls", s.netStalls)
      .field("volume", static_cast<uint32_t>(s.volume))
      .field("source", s.hasSource)  // whether a stream is requested; the URL is never exposed
      .field("hls", s.hls);
  w.field("codec", m.codec[0] ? m.codec : nullptr)
      .field("bitrate", m.bitrate)
      .field("sampleRate", m.sampleRate)
      .field("channels", static_cast<uint32_t>(m.channels))
      .field("bitsPerSample", static_cast<uint32_t>(m.bitsPerSample))
      .field("pcmFrames", m.pcmFrames)
      .field("libraryReconnects", m.libraryReconnects);
  w.key("vu").beginObject().field("left", static_cast<uint32_t>(m.vuLeft));
  w.field("right", static_cast<uint32_t>(m.vuRight)).endObject();
  w.field("station", m.station[0] ? m.station : nullptr).field("title", m.title[0] ? m.title : nullptr);
  // M3b-2: the saved station of the stream (id + name only, never its URL) and request progress.
  // M4d: a temporary station (search result) has no id; its name is shown, never its URL.
  const radio::NowPlaying* np = extra != nullptr ? extra->now : nullptr;
  const uint32_t sid = np != nullptr ? np->stationId : s.sourceTag != radio::kTemporaryTag ? s.sourceTag : 0;
  const char* sname = np != nullptr ? (np->name.empty() ? nullptr : np->name.c_str()) : sid != 0 ? stationName : nullptr;
  w.key("radio").beginObject().key("stationId");
  if (sid != 0) {
    w.value(sid);
  } else {
    w.null();
  }
  w.field("stationName", sname).field("temporary", np != nullptr && np->temporary).endObject();
  w.key("requests").beginObject().field("accepted", s.requestsAccepted).field("applied", s.requestsApplied);
  w.endObject();
  if (extra != nullptr) {
    w.field("activeSource", core::sourceId(extra->source));
    w.key("lastStationId");
    if (extra->lastStationId != 0) {
      w.value(extra->lastStationId);
    } else {
      w.null();
    }
    w.field("resumable", extra->resumable);
    if (extra->level != nullptr) levelObject(w, *extra->level, s.levelTransition);
    if (extra->selection != nullptr) selectionObject(w, *extra->selection, extra->selectionName);
  }
  w.endObject();
  return w.str();
}

namespace {

void userSettings(JsonWriter& w, const char* name, const config::UserSettings& u) {
  w.key(name).beginObject()
      .field("maxVolume", static_cast<uint32_t>(u.maxVolume))
      .field("startupMode", config::startupModeId(u.startupMode))
      .field("startupVolume", static_cast<uint32_t>(u.startupVolume))
      .field("lastVolume", static_cast<uint32_t>(u.lastVolume))
      .field("outputMode", config::outputModeId(u.outputMode))
      .field("encoderMode", config::encoderModeId(u.encoderMode))
      .field("returnTimeoutS", static_cast<uint32_t>(u.returnTimeoutS))
      .field("brightness", static_cast<uint32_t>(u.brightness))
      .field("scrollSpeed", static_cast<uint32_t>(u.scrollSpeed))
      .field("scrollPauseDs", static_cast<uint32_t>(u.scrollPauseDs))
      .endObject();
}

void range(JsonWriter& w, const char* name, uint32_t lo, uint32_t hi) {
  w.key(name).beginObject().field("min", lo).field("max", hi).endObject();
}

}  // namespace

core::BtFacts btFacts(const Sources& src) {
  if (src.bt == nullptr) return core::BtFacts{};
  return bt::facts(src.bt->view(), src.bt->usable(), true);
}

namespace {

const char* sourceLabel(core::Source s) {
  switch (s) {
    case core::Source::Radio: return "Radio internetowe";
    case core::Source::Bluetooth: return "VoxOneBT";
    case core::Source::HomeAssistant: return "Home Assistant";
    case core::Source::None: break;
  }
  return "";
}

void textOrNull(JsonWriter& w, const char* key, const std::string& v) {
  w.key(key);
  if (v.empty()) {
    w.null();
  } else {
    w.value(v);
  }
}

}  // namespace

// GEN2-26: the Home Assistant source state (never the URL; the host for admin views only).
void haObject(JsonWriter& w, const Sources& src, bool admin) {
  w.key("homeAssistant");
  if (src.ha == nullptr) {
    w.null();
    return;
  }
  const ha::View v = src.ha->view();
  w.beginObject().field("state", ha::stateId(v.state));
  w.key("error");
  if (v.state == ha::State::Error) {
    w.value(audio::errorId(v.error));
  } else {
    w.null();
  }
  w.key("httpStatus");
  if (v.state == ha::State::Error && v.httpStatus > 0) {
    w.value(static_cast<int64_t>(v.httpStatus));
  } else {
    w.null();
  }
  w.key("tlsError");  // GEN2-27: why the media's TLS connect was refused (null = not a TLS failure)
  if (v.state == ha::State::Error && v.tls != net::TlsFailure::None) {
    w.value(net::tlsFailureId(v.tls));
  } else {
    w.null();
  }
  w.field("mediaId", v.mediaId);
  textOrNull(w, "title", v.title);
  textOrNull(w, "artist", v.artist);
  textOrNull(w, "album", v.album);
  if (admin) textOrNull(w, "host", v.host);
  w.field("finished", v.finished).field("errors", v.errors);
  w.field("tls", "verified").field("urlMaxBytes", static_cast<uint32_t>(audio::kMediaUrlMax));
  w.endObject();
}

std::string sourcesJson(const Sources& src, bool counters, bool admin) {
  const core::BtFacts f = btFacts(src);
  const core::Source active = src.sourceManager != nullptr ? src.sourceManager->active() : core::Source::Radio;
  JsonWriter w;
  w.beginObject().field("api", kApi).field("active", core::sourceId(active));
  w.field("switching", src.sourceManager != nullptr && src.sourceManager->switching());
  w.field("writable", src.sourceManager != nullptr && src.auth != nullptr);
  w.key("available").beginArray();
  const std::vector<core::Source> list =
      src.sourceManager != nullptr ? src.sourceManager->available(f) : std::vector<core::Source>{core::Source::Radio};
  for (core::Source s : list) {
    w.beginObject().field("id", core::sourceId(s)).field("name", sourceLabel(s)).field("active", s == active);
    w.endObject();
  }
  w.endArray();
  w.key("bluetooth");
  if (src.bt == nullptr) {
    w.null();
  } else {
    const bt::LinkView v = src.bt->view();
    const bt::StreamView st = src.bt->stream();
    w.beginObject()
        .field("state", bt::moduleStateId(v.state))
        .field("present", v.everSeen)
        .field("compatible", v.compatible)
        .field("pcmUnity", v.pcmUnity);
    textOrNull(w, "firmware", v.firmware);
    w.field("protocol", static_cast<uint32_t>(v.proto))
        .field("connected", v.connected)
        .field("playing", v.playing);
    w.key("sampleRate");
    if (v.sampleRate == 0) {
      w.null();
    } else {
      w.value(v.sampleRate);
    }
    // Not reported by the module: never derived (bitrate is not computed from the sample rate).
    w.key("codec").null();
    w.key("bitrate").null();
    textOrNull(w, "artist", v.artist);
    textOrNull(w, "title", v.title);
    textOrNull(w, "album", v.album);
    w.field("metaSeq", v.metaSeq).field("volumeSession", v.volumeSession);
    w.key("route").beginObject().field("on", st.route).field("applied", st.applied).field("sampleRate", st.sampleRate);
    w.endObject();
    if (counters) {
      const bt::LinkCounters& c = v.counters;
      w.key("link").beginObject()
          .field("lines", c.lines)
          .field("badLines", c.badLines)
          .field("overlong", c.overlong)
          .field("partialDrops", c.partialDrops)
          .field("unknown", c.unknown)
          .field("errors", c.errors)
          .field("statusTimeouts", c.statusTimeouts)
          .field("snapshots", c.snapshots)
          .field("identifies", c.identifies)
          .field("reboots", c.reboots)
          .field("lost", c.lost)
          .field("sent", c.sent)
          .field("outDrops", c.outDrops)
          .field("peerVolumes", c.peerVolumes)
          .field("staleVolumes", c.staleVolumes)
          .endObject();
      w.key("stream").beginObject()
          .field("frames", static_cast<int64_t>(st.frames))
          .field("starts", st.starts)
          .field("gaps", st.gaps)
          .field("drops", st.drops)
          .field("repeats", st.repeats)
          .field("overflowFrames", st.overflowFrames)
          .field("rxOverflows", st.rxOverflows)
          .field("readErrors", st.readErrors)
          .endObject();
    }
    w.endObject();
  }
  haObject(w, src, admin);
  w.endObject();
  return w.str();
}

std::string settingsJson(const Sources& src) {
  const audio::LevelControl& lc = *src.levels;
  const audio::LevelView v = lc.view();
  JsonWriter w;
  w.beginObject().field("api", kApi);
  w.key("format").beginObject().field("magic", "VXUS").field("version", uint32_t{config::kUserVersion});
  w.endObject();
  w.key("load").beginObject().field("status", config::userLoadId(lc.loadStatus()));
  w.key("reason");
  if (lc.decodeError() == config::DecodeError::None) {
    w.null();
  } else {
    w.value(config::decodeErrorId(lc.decodeError()));
  }
  w.endObject();
  w.field("revision", v.revision);  // PATCH precondition (409 conflict), changes with every write
  userSettings(w, "settings", v.settings);
  userSettings(w, "default", config::UserSettings{});
  const bool line = v.settings.outputMode == config::OutputMode::Line;
  w.key("effective").beginObject()
      .field("maxVolumeLabel", line ? "Poziom LINE" : "Maksymalna głośność")
      .field("volumeAdjustable", v.volumeAdjustable)
      .field("muteAvailable", v.muteAvailable)
      .field("encoderMode", config::encoderModeId(v.encoderEffective))
      .field("startupVolumeActive", !line)
      .endObject();
  w.key("limits").beginObject();
  range(w, "maxVolume", config::kMaxVolumeMin, config::kVolumeMax);
  range(w, "startupVolume", 0, config::kVolumeMax);
  range(w, "returnTimeoutS", 0, config::kReturnTimeoutMaxS);
  range(w, "brightness", config::kBrightnessMin, config::kBrightnessMax);
  range(w, "scrollSpeed", config::kScrollSpeedMin, config::kScrollSpeedMax);
  range(w, "scrollPauseDs", 0, config::kScrollPauseMaxDs);
  w.endObject();
  w.field("restartRequired", false);  // every user setting applies at once
  w.field("writable", src.auth != nullptr);
  w.key("writableKeys").beginArray();
  if (src.auth != nullptr) {
    for (const char* k : {"maxVolume", "startupMode", "startupVolume", "outputMode", "encoderMode", "returnTimeoutS",
                          "brightness", "scrollSpeed", "scrollPauseDs"}) {
      w.value(k);
    }
  }
  w.endArray().endObject();
  return w.str();
}

std::string stationsJson(const Sources& src) {
  const radio::StationStore& st = *src.stations;
  JsonWriter w;
  w.beginObject().field("api", kApi);
  w.key("load").beginObject().field("status", radio::storeLoadId(st.loadStatus()));
  w.key("reason");
  if (st.decodeError() == radio::StationDecode::Ok) {
    w.null();
  } else {
    w.value(radio::stationDecodeId(st.decodeError()));
  }
  w.endObject();
  w.key("limits").beginObject().field("maxStations", static_cast<uint32_t>(radio::kMaxStations));
  w.field("nameMaxBytes", static_cast<uint32_t>(radio::kNameMaxBytes));
  w.field("urlMaxBytes", static_cast<uint32_t>(radio::kUrlMaxBytes)).endObject();
  w.field("count", static_cast<uint32_t>(st.list().size()));
  const uint32_t active = src.radio != nullptr ? src.radio->activeStation() : 0;
  w.key("activeStationId");
  if (active != 0) {
    w.value(active);
  } else {
    w.null();
  }
  w.field("playback", src.radio != nullptr && src.radio->available());
  w.key("stations").beginArray();
  for (const radio::Station& x : st.list().items()) {
    w.beginObject().field("id", x.id).field("name", x.name).field("url", x.url);
    w.field("hls", audio::isHlsUrl(x.url.c_str())).endObject();
  }
  w.endArray().endObject();
  return w.str();
}

// M4d: one search. Results carry their URL (administrator only) and the id of the saved station
// with the same URL (null = not saved), looked up now: an add shows up in the next poll.
std::string searchJson(const Sources& src, const search::SearchSnapshot& s) {
  JsonWriter w;
  w.beginObject().field("api", kApi);
  w.key("search").beginObject().field("id", s.id).field("state", search::searchStateId(s.state));
  w.field("query", s.query.text);
  w.key("country");
  if (s.query.country.empty()) {
    w.null();
  } else {
    w.value(s.query.country);
  }
  w.field("elapsedMs", s.elapsedMs).field("mirror", s.mirror).field("attempts", s.attempts);
  w.key("error");
  if (s.state == search::SearchState::Failed) {
    w.value(search::failureId(s.failure));
  } else {
    w.null();
  }
  w.field("count", static_cast<uint32_t>(s.results.size()));
  w.endObject();
  w.key("limits").beginObject().field("maxResults", search::kMaxResults);
  w.field("queryMaxBytes", static_cast<uint32_t>(search::kQueryMaxBytes)).endObject();
  if (s.state == search::SearchState::Running) w.field("pollMs", static_cast<uint32_t>(400));
  w.key("results").beginArray();
  uint32_t index = 0;
  for (const search::Result& r : s.results) {
    uint32_t saved = 0;
    if (src.stations != nullptr) {
      for (const radio::Station& st : src.stations->list().items()) {
        if (st.url == r.url) {
          saved = st.id;
          break;
        }
      }
    }
    w.beginObject().field("index", index++).field("name", r.name).field("url", r.url);
    w.field("uuid", r.uuid.empty() ? nullptr : r.uuid.c_str());
    w.field("country", r.country.empty() ? nullptr : r.country.c_str());
    w.field("countryCode", r.countryCode.empty() ? nullptr : r.countryCode.c_str());
    w.field("codec", r.codec.empty() ? nullptr : r.codec.c_str());
    w.field("bitrate", r.bitrate).field("hls", r.hls);
    w.field("tags", r.tags.empty() ? nullptr : r.tags.c_str());
    w.key("stationId");
    if (saved != 0) {
      w.value(saved);
    } else {
      w.null();
    }
    w.endObject();
  }
  w.endArray().endObject();
  return w.str();
}

std::string sessionJson(const Sources& src, const auth::SessionView& v) {
  JsonWriter w;
  w.beginObject().field("api", kApi).field("account", auth::accountStateId(v.account));
  w.field("authenticated", v.authenticated);
  w.key("csrfToken");
  if (v.authenticated) {
    w.value(v.csrf);
  } else {
    w.null();
  }
  w.field("idleLeftS", v.idleLeftMs / 1000).field("ageLeftS", v.ageLeftMs / 1000);
  if (src.auth != nullptr) {
    const auth::SessionConfig& sc = src.auth->config().sessions;
    w.field("idleTimeoutS", sc.idleMs / 1000).field("maxAgeS", sc.maxAgeMs / 1000);
  }
  w.key("setup").beginObject().field("available", v.setupAvailable).field("validS", v.setupValidLeftMs / 1000);
  w.field("channel", "local_display_or_usb").endObject();
  w.key("passwordPolicy").beginObject().field("minChars", static_cast<uint32_t>(auth::kPasswordMinChars));
  w.field("maxBytes", static_cast<uint32_t>(auth::kPasswordMaxBytes)).endObject();
  w.endObject();
  return w.str();
}

namespace {

enum class Access : uint8_t { Public, Credentials, Admin };
enum class Body : uint8_t { None, Json, Ignored };

// Admin: every method needs the session; state-changing methods (all but GET) also the CSRF
// token. Body::Json applies to POST/PUT/PATCH; other methods carry no body (413 otherwise).
struct Route {
  const char* path;
  const char* allow;  // Allow header value
  Access access;
  Body body;
  size_t maxBody;
  bool idSuffix = false;  // path + "<id>": decimal 1..4294967295 without leading zeros
  bool publicGet = false;  // GET is public, the other methods use `access`
};

constexpr Route kRoutes[] = {
    {"/api/v2/catalog", "GET", Access::Public, Body::None, 0},
    {"/api/v2/config", "GET", Access::Public, Body::None, 0},
    {"/api/v2/system", "GET", Access::Public, Body::None, 0},
    {"/api/v2/audio", "GET", Access::Public, Body::None, 0},
    {"/api/v2/auth/session", "GET", Access::Public, Body::None, 0},
    {"/api/v2/auth/setup", "POST", Access::Credentials, Body::Json, kAuthBodyMax},
    {"/api/v2/auth/login", "POST", Access::Credentials, Body::Json, kAuthBodyMax},
    {"/api/v2/auth/logout", "POST", Access::Admin, Body::Ignored, kAuthBodyMax},
    {"/api/v2/auth/password", "POST", Access::Admin, Body::Json, kAuthBodyMax},
    {"/api/v2/config/hardware", "PUT, PATCH", Access::Admin, Body::Json, kConfigBodyMax},
    {"/api/v2/stations", "GET, POST", Access::Admin, Body::Json, kStationBodyMax},
    {"/api/v2/stations/search", "GET", Access::Admin, Body::None, 0},  // M4d
    {"/api/v2/stations/", "PATCH, DELETE", Access::Admin, Body::Json, kStationBodyMax, true},
    {"/api/v2/playback", "POST", Access::Admin, Body::Json, kPlaybackBodyMax},
    {"/api/v2/settings", "GET, PATCH", Access::Admin, Body::Json, kSettingsBodyMax, false, true},
    {"/api/v2/sources", "GET, PUT", Access::Admin, Body::Json, kSourcesBodyMax, false, true},  // M4f
    {"/api/v2/ha/media", "POST", Access::Admin, Body::Json, kHaMediaBodyMax},  // GEN2-26
    {"/api/v2/ws", "GET", Access::Admin, Body::None, 0},  // M4b: WebSocket handshake (GET + Upgrade)
    {"/api/v2/network", "GET", Access::Admin, Body::None, 0},              // M4e
    {"/api/v2/network/scan", "GET, POST", Access::Admin, Body::Ignored, 64},  // M4e
    {"/api/v2/network/wifi", "PUT", Access::Admin, Body::Json, kNetworkBodyMax},  // M4e
};
constexpr Route kAssetRoute = {"", "GET", Access::Public, Body::None, 0};

bool allows(const Route& r, const std::string& method) {
  const std::string allow = r.allow;
  size_t start = 0;
  while (start < allow.size()) {
    size_t end = allow.find(", ", start);
    if (end == std::string::npos) end = allow.size();
    if (allow.compare(start, end - start, method) == 0) return true;
    start = end + 2;
  }
  return false;
}

// "<digits>" -> 1..4294967295 without leading zeros; 0 = not an id.
uint32_t parseStationId(const std::string& s) {
  if (s.empty() || s.size() > 10 || s[0] == '0') return 0;
  uint64_t v = 0;
  for (char c : s) {
    if (c < '0' || c > '9') return 0;
    v = v * 10 + static_cast<uint64_t>(c - '0');
  }
  return v <= 0xFFFFFFFFull ? static_cast<uint32_t>(v) : 0;
}

constexpr const char* kStationPrefix = "/api/v2/stations/";
constexpr const char* kWsRoute = "/api/v2/ws";
constexpr const char* kSearchRoute = "/api/v2/stations/search";
constexpr const char* kNetworkPrefix = "/api/v2/network";

bool radioRoute(const std::string& path) {
  return path == "/api/v2/stations" || path == "/api/v2/playback" || path.rfind(kStationPrefix, 0) == 0;
}

const Route* findRoute(const Sources& src, const std::string& path) {
  for (const Route& r : kRoutes) {
    const bool hit = r.idSuffix ? path.rfind(r.path, 0) == 0 && parseStationId(path.substr(std::strlen(r.path))) != 0
                                : path == r.path;
    if (hit) {
      if (path == "/api/v2/audio" && !src.audio) return nullptr;
      if (radioRoute(path) && src.stations == nullptr) return nullptr;
      if (path == "/api/v2/settings" && src.levels == nullptr) return nullptr;
      if (path == kWsRoute && src.ws == nullptr) return nullptr;
      if (path == kSearchRoute && src.search == nullptr) return nullptr;
      if (path.rfind(kNetworkPrefix, 0) == 0 && src.network == nullptr) return nullptr;
      if (path == "/api/v2/ha/media" && (src.ha == nullptr || src.sourceManager == nullptr)) return nullptr;
      return &r;
    }
  }
  if (path.rfind("/api/", 0) == 0) return nullptr;
  Asset a;
  return src.asset(path, a) ? &kAssetRoute : nullptr;
}

std::string lowerCopy(const std::string& s) {
  std::string out = s;
  for (char& c : out) {
    if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
  }
  return out;
}

bool isJsonType(const net::HttpRequest& q) {
  const std::string* ct = q.header("content-type");
  if (ct == nullptr) return false;
  std::string t = lowerCopy(*ct);
  const size_t semi = t.find(';');
  if (semi != std::string::npos) t.resize(semi);
  while (!t.empty() && (t.back() == ' ' || t.back() == '\t')) t.pop_back();
  return t == "application/json";
}

// Browsers send Origin on every cross-origin and same-origin POST/PUT/PATCH; a page on another
// origin cannot fake it. Clients without Origin (curl, tests) still need the session and CSRF.
bool sameOrigin(const net::HttpRequest& q) {
  const std::string* origin = q.header("origin");
  if (origin != nullptr) {
    const std::string* host = q.header("host");
    if (host == nullptr || *origin != "http://" + *host) return false;
  }
  const std::string* site = q.header("sec-fetch-site");
  return site == nullptr || *site == "same-origin" || *site == "none";
}

std::string cookie(const net::HttpRequest& q, const char* name) {
  const std::string prefix = std::string(name) + "=";
  for (const auto& h : q.headers) {
    if (h.first != "cookie") continue;
    size_t start = 0;
    while (start <= h.second.size()) {
      size_t end = h.second.find(';', start);
      if (end == std::string::npos) end = h.second.size();
      size_t b = start;
      while (b < end && h.second[b] == ' ') ++b;
      if (h.second.compare(b, prefix.size(), prefix) == 0) return h.second.substr(b + prefix.size(), end - b - prefix.size());
      start = end + 1;
    }
  }
  return {};
}

std::string header(const net::HttpRequest& q, const char* name) {
  const std::string* v = q.header(name);
  return v != nullptr ? *v : std::string();
}

uint32_t now(const Sources& src) { return src.nowMs ? src.nowMs() : 0; }

// Comma-separated header list contains token (case-insensitive, RFC 7230 lists).
bool hasToken(const net::HttpRequest& q, const char* name, const char* token) {
  const std::string want = lowerCopy(token);
  for (const auto& h : q.headers) {
    if (h.first != name) continue;
    const std::string v = lowerCopy(h.second);
    size_t start = 0;
    while (start <= v.size()) {
      size_t end = v.find(',', start);
      if (end == std::string::npos) end = v.size();
      size_t b = start;
      size_t e = end;
      while (b < e && (v[b] == ' ' || v[b] == '\t')) ++b;
      while (e > b && (v[e - 1] == ' ' || v[e - 1] == '\t')) --e;
      if (v.compare(b, e - b, want) == 0) return true;
      start = end + 1;
    }
  }
  return false;
}

// M4b: the WebSocket handshake after Origin and session were accepted (RFC 6455 section 4.2.1).
bool wsHandshakeOk(const Sources& src, const net::HttpRequest& q, Response& err) {
  if (q.http10) {
    err = fail(400, "ws_handshake", "WebSocket wymaga HTTP/1.1", "http_version");
    return false;
  }
  if (!hasToken(q, "upgrade", "websocket") || !hasToken(q, "connection", "upgrade")) {
    err = fail(426, "upgrade_required", "Ten zasób jest kanałem WebSocket (Upgrade: websocket)");
    err.headers.emplace_back("Upgrade", "websocket");
    err.headers.emplace_back("Sec-WebSocket-Version", "13");
    return false;
  }
  if (header(q, "sec-websocket-version") != "13") {
    err = fail(426, "ws_version", "Obsługiwana wersja WebSocket: 13", "version");
    err.headers.emplace_back("Sec-WebSocket-Version", "13");
    return false;
  }
  if (!net::ws::validClientKey(header(q, "sec-websocket-key"))) {
    err = fail(400, "ws_handshake", "Nieprawidłowy Sec-WebSocket-Key", "key");
    return false;
  }
  if (src.ws->full()) {
    err = fail(503, "ws_limit", "Osiągnięto limit połączeń WebSocket: spróbuj ponownie później");
    err.headers.emplace_back("Retry-After", "5");
    return false;
  }
  return true;
}

std::string sessionCookie(const std::string& id, uint32_t maxAgeS) {
  // No "Secure": the device serves plain HTTP on the LAN (documented in GEN2_API.md).
  return std::string(kSessionCookie) + "=" + id + "; HttpOnly; SameSite=Strict; Path=/; Max-Age=" +
         std::to_string(maxAgeS);
}

std::string clearedCookie() {
  return std::string(kSessionCookie) + "=; HttpOnly; SameSite=Strict; Path=/; Max-Age=0";
}

Response accountUnavailable(auth::AccountState s) {
  switch (s) {
    case auth::AccountState::Absent:
      return fail(503, "setup_required", "Najpierw skonfiguruj konto administratora kodem z wyświetlacza");
    case auth::AccountState::Corrupt:
      return fail(503, "account_corrupt", "Plik konta jest uszkodzony: wymagany fizyczny reset fabryczny");
    default:
      return fail(503, "storage_unavailable", "Pamięć danych niedostępna");
  }
}

Response authFailure(const auth::AuthResult& r) {
  using auth::AuthStatus;
  switch (r.status) {
    case AuthStatus::SetupRequired:
      return accountUnavailable(auth::AccountState::Absent);
    case AuthStatus::AccountCorrupt:
      return accountUnavailable(auth::AccountState::Corrupt);
    case AuthStatus::StorageError:
      return fail(503, "storage_unavailable", "Zapis konta nie powiódł się");
    case AuthStatus::AlreadyConfigured:
      return fail(409, "already_configured", "Konto administratora już istnieje");
    case AuthStatus::SetupUnavailable:
      return fail(403, "setup_unavailable", "Kod konfiguracji wygasł lub został zablokowany: uruchom urządzenie ponownie");
    case AuthStatus::SetupCodeInvalid:
      return fail(401, "setup_code_invalid", "Nieprawidłowy kod konfiguracji");
    case AuthStatus::WeakPassword:
      return fail(400, "weak_password", "Hasło: co najmniej 10 znaków, najwyżej 128 bajtów UTF-8, bez znaków sterujących",
                  auth::passwordCheckId(r.password));
    case AuthStatus::InvalidCredentials:
      return fail(401, "invalid_credentials", "Nieprawidłowe dane logowania");
    case AuthStatus::RateLimited: {
      Response e = fail(429, "rate_limited", "Zbyt wiele nieudanych prób: spróbuj później");
      e.headers.emplace_back("Retry-After", std::to_string((r.retryAfterMs + 999) / 1000));
      return e;
    }
    case AuthStatus::Unauthenticated:
      return fail(401, "unauthenticated", "Wymagane zalogowanie");
    case AuthStatus::CsrfInvalid:
      return fail(403, "csrf_invalid", "Brak lub nieprawidłowy token CSRF");
    case AuthStatus::Ok:
      break;
  }
  return fail(500, "internal", "Błąd wewnętrzny");
}

Response invalidJson() { return fail(400, "invalid_json", "Ciało żądania nie jest poprawnym obiektem JSON"); }

// Exactly the given string keys (nullptr-terminated); out receives pointers in the same order.
bool stringFields(const JsonObject& o, const char* const* keys, const JsonField** out) {
  size_t n = 0;
  for (const char* const* k = keys; *k != nullptr; ++k, ++n) {
    const JsonField* f = o.find(*k);
    if (f == nullptr || f->type != JsonField::Type::String) return false;
    out[n] = f;
  }
  return o.fields().size() == n;
}

Response stationFailure(const radio::StoreOutcome& r) {
  switch (r.result) {
    case radio::StoreResult::StorageUnavailable:
      return fail(503, "storage_unavailable", "Pamięć danych niedostępna");
    case radio::StoreResult::StorageFailed:
      return fail(500, "storage_failed", "Zapis listy stacji nie powiódł się; plik pozostał bez zmian");
    default:
      break;
  }
  switch (r.error) {
    case radio::StationError::InvalidName:
      return fail(400, "invalid_name", "Nazwa: 1-64 bajty UTF-8, bez znaków sterujących i spacji na brzegach");
    case radio::StationError::InvalidUrl:
      return fail(400, "invalid_url", "Adres: http:// lub https://, poprawny host i port, najwyżej 256 znaków ASCII");
    case radio::StationError::UrlCredentials:
      return fail(400, "url_credentials", "Adres nie może zawierać danych logowania (użytkownik:hasło@)");
    case radio::StationError::DuplicateUrl:
      return fail(409, "duplicate_url", "Stacja o tym adresie już istnieje");
    case radio::StationError::Full:
      return fail(409, "stations_full", "Osiągnięto limit 64 stacji");
    case radio::StationError::NotFound:
      return fail(404, "station_not_found", "Nie ma stacji o tym identyfikatorze");
    case radio::StationError::InvalidPosition:
      return fail(400, "invalid_position", "Pozycja poza zakresem listy");
    case radio::StationError::None:
      break;
  }
  return fail(500, "internal", "Błąd wewnętrzny");
}

void radioEvent(const Sources& src, const std::string& line) {
  if (src.event) src.event("RADIO " + line);
}

void haEvent(const Sources& src, const std::string& line) {  // GEN2-26: never the URL or metadata
  if (src.event) src.event("HA " + line);
}

// Body: stations JSON plus the result of this change.
Response stationResult(const Sources& src, int status, const char* result, uint32_t id, bool appliesOnNextPlay,
                       bool adopted = false) {
  std::string body = std::string("{\"api\":\"") + kApi + "\",\"result\":\"" + result + "\",\"id\":" +
                     std::to_string(id) + ",\"appliesOnNextPlay\":" + (appliesOnNextPlay ? "true" : "false") +
                     ",\"temporaryAdopted\":" + (adopted ? "true" : "false") + ",\"list\":" + stationsJson(src) + "}";
  return json(status, std::move(body));
}

// M4d: a search result picked by its token (search id + index); the copy is the validated one.
Response pickFailure(search::Pick p) {
  switch (p) {
    case search::Pick::NotReady:
      return fail(409, "search_running", "Wyszukiwanie jeszcze trwa");
    case search::Pick::NoResult:
      return fail(404, "result_not_found", "Nie ma takiego wyniku w tym wyszukiwaniu");
    default:
      break;
  }
  return fail(404, "search_not_found",
              "Wyniki tego wyszukiwania już nie istnieją (nowe wyszukiwanie, restart lub upływ czasu): wyszukaj ponownie");
}

// {"searchId": n, "result": i} -> the result, or the error answer.
bool pickResult(const Sources& src, const JsonField* sid, const JsonField* idx, search::Result& out, Response& err) {
  if (src.search == nullptr) {
    err = pickFailure(search::Pick::NotFound);
    return false;
  }
  const int64_t id = sid->integer;
  const int64_t i = idx->integer;
  if (id < 1 || id > 0xFFFFFFFFll || i < 0 || i >= static_cast<int64_t>(search::kMaxResults)) {
    err = pickFailure(id < 1 || id > 0xFFFFFFFFll ? search::Pick::NotFound : search::Pick::NoResult);
    return false;
  }
  const search::Pick p = src.search->result(static_cast<uint32_t>(id), static_cast<uint32_t>(i), now(src), out);
  if (p != search::Pick::Ok) {
    err = pickFailure(p);
    return false;
  }
  return true;
}

// POST /api/v2/stations {"name","url"}; PATCH /api/v2/stations/<id> {"name"?,"url"?,"position"?};
// DELETE /api/v2/stations/<id>.
Response stationWrite(const Sources& src, const std::string& method, const std::string& path, const JsonObject& o,
                      bool parsed) {
  radio::StationStore& st = *src.stations;
  if (method == "POST") {
    static const char* const kKeys[] = {"name", "url", nullptr};
    static const char* const kResultKeys[] = {"searchId", "result", nullptr};
    const JsonField* sid = o.find("searchId");
    const JsonField* idx = o.find("result");
    std::string name;
    std::string url;
    const bool byResult = sid != nullptr || idx != nullptr;
    if (byResult) {  // M4d: "Dodaj" on a search result, through the same validation and store
      if (!o.onlyKeys(kResultKeys) || sid == nullptr || idx == nullptr || sid->type != JsonField::Type::Integer ||
          idx->type != JsonField::Type::Integer) {
        return fail(400, "invalid_request", "Wymagane pola: name i url (tekst) albo searchId i result (liczby całkowite)");
      }
      search::Result res;
      Response err;
      if (!pickResult(src, sid, idx, res, err)) return err;
      name = std::move(res.name);
      url = std::move(res.url);
    } else {
      const JsonField* f[2] = {nullptr, nullptr};
      if (!stringFields(o, kKeys, f)) return fail(400, "invalid_request", "Wymagane pola tekstowe: name, url");
      name = f[0]->str;
      url = f[1]->str;
    }
    const radio::StoreOutcome r = st.add(name, url);
    // The temporary station with this URL (a result being listened to) becomes the saved one.
    const bool adopted = r.result == radio::StoreResult::Changed && src.radio != nullptr && src.radio->adopt(r.id, url);
    radioEvent(src, "station action=add" + std::string(byResult ? "_result" : "") + " id=" + std::to_string(r.id) +
                        " result=" +
                        (r.result == radio::StoreResult::Invalid ? radio::stationErrorId(r.error)
                                                                 : radio::storeResultId(r.result)) +
                        " count=" + std::to_string(st.list().size()) + (adopted ? " adopted=1" : ""));
    if (r.result != radio::StoreResult::Changed) return stationFailure(r);
    return stationResult(src, 201, "created", r.id, false, adopted);
  }
  const uint32_t id = parseStationId(path.substr(std::strlen(kStationPrefix)));
  if (method == "DELETE") {
    if (st.list().find(id) == nullptr) return fail(404, "station_not_found", "Nie ma stacji o tym identyfikatorze");
    if (src.radio != nullptr && src.radio->activeStation() == id) {
      radioEvent(src, "station action=delete id=" + std::to_string(id) + " result=station_in_use");
      return fail(409, "station_in_use", "Stacja jest odtwarzana: najpierw zatrzymaj odtwarzanie (action stop)");
    }
    const radio::StoreOutcome r = st.remove(id);
    radioEvent(src, "station action=delete id=" + std::to_string(id) + " result=" +
                        (r.result == radio::StoreResult::Invalid ? radio::stationErrorId(r.error)
                                                                 : radio::storeResultId(r.result)) +
                        " count=" + std::to_string(st.list().size()));
    if (r.result != radio::StoreResult::Changed) return stationFailure(r);
    return stationResult(src, 200, "deleted", id, false);
  }
  // PATCH
  if (!parsed) return invalidJson();
  static const char* const kKeys[] = {"name", "url", "position", nullptr};
  const JsonField* name = o.find("name");
  const JsonField* url = o.find("url");
  const JsonField* pos = o.find("position");
  if (!o.onlyKeys(kKeys) || o.fields().empty() || (name != nullptr && name->type != JsonField::Type::String) ||
      (url != nullptr && url->type != JsonField::Type::String) ||
      (pos != nullptr && pos->type != JsonField::Type::Integer)) {
    return fail(400, "invalid_request", "Dozwolone pola: name (tekst), url (tekst), position (liczba całkowita)");
  }
  const bool urlChange = url != nullptr && st.list().find(id) != nullptr && st.list().find(id)->url != url->str;
  const radio::StoreOutcome r = st.update(id, name ? &name->str : nullptr, url ? &url->str : nullptr,
                                          pos ? &pos->integer : nullptr);
  radioEvent(src, "station action=update id=" + std::to_string(id) + " result=" +
                      (r.result == radio::StoreResult::Invalid ? radio::stationErrorId(r.error)
                                                               : radio::storeResultId(r.result)));
  if (r.result == radio::StoreResult::Unchanged) return stationResult(src, 200, "unchanged", id, false);
  if (r.result != radio::StoreResult::Changed) return stationFailure(r);
  // A new URL of the playing station is used from the next play (the stream is not restarted).
  const bool active = urlChange && src.radio != nullptr && src.radio->activeStation() == id;
  return stationResult(src, 200, "changed", id, active);
}

core::Source activeSource(const Sources& src) { return src.source ? src.source() : core::Source::Radio; }

uint32_t returnTimeoutMs(const Sources& src) {
  return src.levels != nullptr ? src.levels->returnTimeoutMs() : uint32_t{config::UserSettings{}.returnTimeoutS} * 1000u;
}

const char* stationName(const Sources& src, uint32_t id) {
  const radio::Station* st = id != 0 ? src.stations->list().find(id) : nullptr;
  return st != nullptr ? st->name.c_str() : nullptr;
}

void stationObject(JsonWriter& w, const Sources& src, uint32_t id) {
  w.key("station");
  const char* name = stationName(src, id);
  if (name != nullptr) {
    w.beginObject().field("id", id).field("name", name).endObject();
  } else {
    w.null();
  }
}

Response unsupportedForSource(core::Source s) {
  return fail(409, "unsupported_for_source", "Bieżące źródło nie ma listy wyboru (NEXT/PREV, wybór, zatwierdzenie)",
              core::sourceId(s));
}

Response unsupportedInOutputMode() {
  return fail(409, "unsupported_in_output_mode",
              "W trybie LINE głośność i MUTE są wyłączone: stały poziom wyjścia (Poziom LINE)", "line");
}

Response busy() {
  Response e = fail(429, "busy", "Kolejka poleceń audio jest pełna: spróbuj ponownie");
  e.headers.emplace_back("Retry-After", "1");
  return e;
}

Response playFailure(radio::PlayStatus st) {
  switch (st) {
    case radio::PlayStatus::NoStations:
      return fail(409, "no_stations", "Lista stacji jest pusta");
    case radio::PlayStatus::NotFound:
      return fail(404, "station_not_found", "Nie ma stacji o tym identyfikatorze");
    case radio::PlayStatus::Busy:
      return busy();
    case radio::PlayStatus::NoMedia:
      return fail(409, "no_media", "Nie ma czego wznowić: od startu nie wybrano stacji (wybierz stację)");
    case radio::PlayStatus::NoSelection:
      return fail(409, "no_selection", "Brak otwartego wyboru do zatwierdzenia (najpierw next, previous, browse lub select)");
    case radio::PlayStatus::Unsupported:
      return unsupportedForSource(core::Source::None);
    default:
      break;
  }
  return fail(503, "audio_unavailable", "Usługa audio nie działa w tej konfiguracji");
}

// Accepted (202 + ticket) or unchanged (200) answer of play/stop/confirm.
Response playResult(const Sources& src, const std::string& action, const radio::PlayOutcome& r,
                    const std::string* temporaryName = nullptr) {
  const bool accepted = r.status == radio::PlayStatus::Accepted;
  const uint32_t now = src.nowMs ? src.nowMs() : 0;
  const radio::SelectionView sel = src.radio->selection(activeSource(src), now, returnTimeoutMs(src));
  JsonWriter w;
  w.beginObject().field("api", kApi).field("result", accepted ? "accepted" : "unchanged").field("action", action);
  w.key("ticket");
  if (accepted) {
    w.value(r.ticket);
  } else {
    w.null();
  }
  stationObject(w, src, r.stationId);
  // M4d: a search result that is not saved plays as a temporary station (name only, no id).
  w.key("temporary");
  if (temporaryName != nullptr && r.stationId == 0) {
    w.beginObject().field("name", *temporaryName).endObject();
  } else {
    w.null();
  }
  selectionObject(w, sel, stationName(src, sel.stationId));
  // Accepted means queued: the outcome is the audio state (GET /api/v2/audio, requests.applied).
  w.field("status", "/api/v2/audio").endObject();
  return json(accepted ? 202 : 200, w.str());
}

// Selection moves: never an audio request, 200 with the selection.
Response selectResult(const Sources& src, const std::string& action, const radio::SelectOutcome& r) {
  switch (r.status) {
    case radio::SelectStatus::Moved:
    case radio::SelectStatus::AtEdge:
    case radio::SelectStatus::Cancelled:
    case radio::SelectStatus::Unchanged:
      break;
    case radio::SelectStatus::NoStations:
      return fail(409, "no_stations", "Lista stacji jest pusta");
    case radio::SelectStatus::NotFound:
      return fail(404, "station_not_found", "Nie ma stacji o tym identyfikatorze");
    case radio::SelectStatus::Unsupported:
      return unsupportedForSource(activeSource(src));
    case radio::SelectStatus::Unavailable:
      return fail(503, "audio_unavailable", "Usługa audio nie działa w tej konfiguracji");
  }
  const char* result = r.status == radio::SelectStatus::Moved       ? "moved"
                       : r.status == radio::SelectStatus::Cancelled ? "cancelled"
                                                                    : "unchanged";
  JsonWriter w;
  w.beginObject().field("api", kApi).field("result", result).field("action", action);
  w.key("ticket").null();
  stationObject(w, src, r.selection.open ? r.selection.stationId : 0);
  selectionObject(w, r.selection, stationName(src, r.selection.stationId));
  w.field("status", "/api/v2/audio").endObject();
  return json(200, w.str());
}

Response levelResult(const Sources& src, const std::string& action, const audio::LevelOutcome& r) {
  switch (r.status) {
    case audio::LevelStatus::Changed:
    case audio::LevelStatus::Unchanged:
      break;
    case audio::LevelStatus::UnsupportedInOutputMode:
      return unsupportedInOutputMode();
    case audio::LevelStatus::InvalidValue:
      return fail(400, "invalid_volume", "Głośność: liczba całkowita 0-100");
    default:
      return fail(500, "internal", "Błąd wewnętrzny");
  }
  const bool changed = r.status == audio::LevelStatus::Changed;
  const audio::Snapshot snap = src.audio ? src.audio() : audio::Snapshot{};
  JsonWriter w;
  w.beginObject().field("api", kApi).field("result", changed ? "accepted" : "unchanged").field("action", action);
  w.key("ticket");
  if (changed && r.ticket != 0) {
    w.value(r.ticket);
  } else {
    w.null();
  }
  levelObject(w, src.levels->view(), snap.levelTransition);
  w.field("status", "/api/v2/audio").endObject();
  return json(changed && r.ticket != 0 ? 202 : 200, w.str());
}

// POST /api/v2/playback {"action", "stationId"?, "volume"?, "muted"?}
//   play [stationId]  stop  next  previous  browse  select stationId  confirm  cancel
//   volume volume  mute muted
// An accepted explicit play wakes SOFT_STANDBY; the playback started stays on (UX-PWR-004).
void wakeForPlay(const Sources& src, uint32_t t) {
  if (src.power != nullptr && src.power->wake(core::PowerCause::Play, t)) radioEvent(src, "playback action=wake cause=play");
}

// VoxOneBT as the active source (M4f): PLAY/PAUSE go to the phone over AVRCP (the state comes
// back from the phone's callbacks); STOP means PAUSE for a phone (UX-PLY-009); a radio station or
// search result cannot be played while BT is active (explicit source switch first).
Response btPlayback(const Sources& src, const std::string& a, bool radioItem, uint32_t t) {
  if (radioItem || a == "confirm") {
    radioEvent(src, "playback action=" + a + " result=unsupported_for_source source=bluetooth");
    return fail(409, "unsupported_for_source", "Aktywne źródło to VoxOneBT: najpierw wybierz Radio internetowe",
                "bluetooth");
  }
  if (src.bt == nullptr) return fail(503, "bt_unavailable", "VoxOneBT nie działa w tej konfiguracji");
  const bt::CommandResult r = a == "play" ? src.bt->play() : src.bt->pause();
  radioEvent(src, "playback action=" + a + " source=bluetooth result=" + bt::commandResultId(r));
  switch (r) {
    case bt::CommandResult::Sent:
      if (a == "play") wakeForPlay(src, t);
      return json(200, std::string("{\"api\":\"") + kApi + "\",\"action\":\"" + a +
                           "\",\"result\":\"accepted\",\"source\":\"bluetooth\"}");
    case bt::CommandResult::NotConnected:
      return fail(409, "bt_not_connected", "Żaden telefon nie jest połączony z VoxOneBT");
    case bt::CommandResult::NotReady:
      return fail(409, "bt_unavailable", "Moduł VoxOneBT nie odpowiada albo jest niezgodny");
    case bt::CommandResult::Busy:
      break;
  }
  return busy();
}

// PUT /api/v2/sources {"source": "radio" | "bluetooth" | "home_assistant"}: an explicit choice
// (UX-SRC-003/006).
Response sourcesWrite(const Sources& src, const JsonObject& o) {
  if (src.sourceManager == nullptr) return fail(503, "sources_unavailable", "Wybór źródła nie działa w tej konfiguracji");
  static const char* const kKeys[] = {"source", nullptr};
  const JsonField* f = o.find("source");
  if (!o.onlyKeys(kKeys) || f == nullptr || f->type != JsonField::Type::String) {
    return fail(400, "invalid_request", "Wymagane jedno pole source: radio, bluetooth albo home_assistant");
  }
  core::Source s;
  if (f->str == "radio") {
    s = core::Source::Radio;
  } else if (f->str == "bluetooth") {
    s = core::Source::Bluetooth;
  } else if (f->str == "home_assistant") {
    s = core::Source::HomeAssistant;
  } else {
    if (src.event) src.event("SOURCE select=? result=unavailable");
    return fail(409, "source_unavailable", "To źródło nie jest dostępne w tej konfiguracji");
  }
  const uint32_t t = src.nowMs ? src.nowMs() : 0;
  const core::SelectResult r = src.sourceManager->select(s, btFacts(src), t);
  if (src.event) src.event(std::string("SOURCE select=") + core::sourceId(s) + " result=" + core::selectResultId(r));
  switch (r) {
    case core::SelectResult::Changed:
    case core::SelectResult::Unchanged: {
      JsonWriter w;
      w.beginObject().field("api", kApi).field("result", core::selectResultId(r));
      w.field("active", core::sourceId(src.sourceManager->active())).endObject();
      return json(200, w.str());
    }
    case core::SelectResult::Busy: {
      Response e = fail(409, "source_busy", "Trwa przełączanie źródła: spróbuj ponownie");
      e.headers.emplace_back("Retry-After", "1");
      return e;
    }
    case core::SelectResult::Unavailable:
      break;
  }
  if (s == core::Source::HomeAssistant) {
    return fail(409, "source_unavailable", "Źródło Home Assistant nie jest dostępne w tym obrazie", core::sourceId(s));
  }
  return fail(409, "source_unavailable", "To źródło nie jest dostępne (VoxOneBT nie został wykryty)", core::sourceId(s));
}

// GEN2-26: Home Assistant as the active source. PLAY without new media: live -> unchanged,
// otherwise no_media (a finished / stopped media URL is not kept); STOP and PAUSE stop the media
// (no fake pause); stations, search results and the list are not part of this source.
Response haPlayback(const Sources& src, const std::string& a, bool radioItem, uint32_t t) {
  if (radioItem || a == "confirm") {
    radioEvent(src, "playback action=" + a + " result=unsupported_for_source source=home_assistant");
    return fail(409, "unsupported_for_source", "Aktywne źródło to Home Assistant: najpierw wybierz Radio internetowe",
                "home_assistant");
  }
  if (src.ha == nullptr) return fail(503, "ha_unavailable", "Źródło Home Assistant nie działa w tej konfiguracji");
  const ha::Outcome r = a == "play" ? src.ha->resume() : src.ha->stop();
  radioEvent(src, "playback action=" + a + " source=home_assistant result=" + ha::statusId(r.status) +
                      " media=" + std::to_string(r.mediaId) + " ticket=" + std::to_string(r.ticket));
  switch (r.status) {
    case ha::Status::Accepted:
    case ha::Status::Unchanged: {
      if (a == "play") wakeForPlay(src, t);
      const bool accepted = r.status == ha::Status::Accepted;
      JsonWriter w;
      w.beginObject().field("api", kApi).field("action", a).field("result", accepted ? "accepted" : "unchanged");
      w.field("source", "home_assistant").field("mediaId", r.mediaId).key("ticket");
      if (accepted && r.ticket != 0) {
        w.value(r.ticket);
      } else {
        w.null();
      }
      w.field("status", "/api/v2/sources").endObject();
      return json(accepted ? 202 : 200, w.str());
    }
    case ha::Status::NoMedia:
      return fail(409, "no_media", "Brak mediów z Home Assistant do odtworzenia (PLAY bez nowych mediów)",
                  "home_assistant");
    case ha::Status::Busy:
      return busy();
    default:
      break;
  }
  return fail(503, "audio_unavailable", "Usługa audio nie działa w tej konfiguracji");
}

// POST /api/v2/ha/media {"url", "title"?, "artist"?, "album"?, "contentType"?, "length"?}
// (GEN2-26). Only while Home Assistant is the active source: a media URL never switches the
// source (409 source_not_active, the current audio continues). The URL is never logged nor
// returned; metadata travels in its own fields. New media replaces the previous one.
Response haMedia(const Sources& src, JsonObject& o) {
  static const char* const kKeys[] = {"url", "title", "artist", "album", "contentType", "length", nullptr};
  const JsonField* url = o.find("url");
  bool ok = o.onlyKeys(kKeys) && url != nullptr && url->type == JsonField::Type::String;
  ha::Media m;
  if (ok) {
    for (const char* k : {"title", "artist", "album", "contentType"}) {
      const JsonField* f = o.find(k);
      if (f == nullptr || f->type == JsonField::Type::Null) continue;
      if (f->type != JsonField::Type::String) {
        ok = false;
        break;
      }
      std::string& dst = std::strcmp(k, "title") == 0    ? m.title
                         : std::strcmp(k, "artist") == 0 ? m.artist
                         : std::strcmp(k, "album") == 0  ? m.album
                                                         : m.contentType;
      dst = f->str;
    }
    const JsonField* len = o.find("length");
    if (ok && len != nullptr && len->type != JsonField::Type::Null) {
      ok = len->type == JsonField::Type::Integer && len->integer >= 0;
      if (ok) m.length = len->integer;
    }
  }
  if (!ok) {
    o.wipe();
    return fail(400, "invalid_request",
                "Wymagane pole url (tekst); opcjonalnie title, artist, album, contentType (tekst), length (liczba >= 0)");
  }
  m.url = url->str;
  o.wipe();
  const core::Source active = src.sourceManager->active();
  if (active != core::Source::HomeAssistant) {
    auth::secureWipe(m.url);
    haEvent(src, std::string("media result=source_not_active source=") + core::sourceId(active));
    return fail(409, "source_not_active",
                "Home Assistant nie jest aktywnym źródłem: najpierw wybierz je (PUT /api/v2/sources)", core::sourceId(active));
  }
  if (src.sourceManager->switching()) {
    auth::secureWipe(m.url);
    Response e = fail(409, "source_busy", "Trwa przełączanie źródła: spróbuj ponownie");
    e.headers.emplace_back("Retry-After", "1");
    return e;
  }
  const ha::Outcome r = src.ha->play(m);
  auth::secureWipe(m.url);
  haEvent(src, std::string("media result=") + ha::statusId(r.status) +
                      (r.status == ha::Status::Invalid ? std::string(" check=") + ha::mediaCheckId(r.check) : std::string()) +
                      " media=" + std::to_string(r.mediaId) + " ticket=" + std::to_string(r.ticket));
  switch (r.status) {
    case ha::Status::Accepted: {
      wakeForPlay(src, src.nowMs ? src.nowMs() : 0);
      JsonWriter w;
      w.beginObject().field("api", kApi).field("result", "accepted").field("source", "home_assistant");
      w.field("mediaId", r.mediaId).field("ticket", r.ticket).field("status", "/api/v2/sources").endObject();
      return json(202, w.str());
    }
    case ha::Status::Invalid:
      switch (r.check) {
        case ha::MediaCheck::UserInfo:
          return fail(400, "url_userinfo", "Adres nie może zawierać nazwy użytkownika ani hasła", nullptr, "url");
        case ha::MediaCheck::InvalidText:
          return fail(400, "invalid_text", "Metadane: do 128 bajtów UTF-8 bez znaków sterujących (contentType do 64)",
                      nullptr, r.field);
        default:
          return fail(400, "invalid_url", "Adres: http:// lub https://host..., bez spacji i znaków sterujących, do 768 bajtów",
                      nullptr, "url");
      }
    case ha::Status::Busy:
      return busy();
    default:
      break;
  }
  return fail(503, "audio_unavailable", "Usługa audio nie działa w tej konfiguracji");
}

Response playback(const Sources& src, const JsonObject& o) {
  const JsonField* action = o.find("action");
  if (action == nullptr || action->type != JsonField::Type::String) {
    return fail(400, "invalid_request",
                "Wymagane pole action: play, pause, stop, next, previous, browse, select, confirm, cancel, volume lub mute");
  }
  const std::string& a = action->str;
  static const char* const kStationKeys[] = {"action", "stationId", nullptr};
  static const char* const kResultKeys[] = {"action", "searchId", "result", nullptr};
  static const char* const kVolumeKeys[] = {"action", "volume", nullptr};
  static const char* const kMuteKeys[] = {"action", "muted", nullptr};
  static const char* const kBareKeys[] = {"action", nullptr};
  const JsonField* station = o.find("stationId");
  const JsonField* volume = o.find("volume");
  const JsonField* muted = o.find("muted");
  const JsonField* searchId = o.find("searchId");
  const JsonField* result = o.find("result");
  const bool byResult = a == "play" && (searchId != nullptr || result != nullptr);
  const bool list = a == "next" || a == "previous" || a == "browse" || a == "select" || a == "confirm" || a == "cancel";
  bool ok;
  if (byResult) {
    ok = o.onlyKeys(kResultKeys) && searchId != nullptr && result != nullptr &&
         searchId->type == JsonField::Type::Integer && result->type == JsonField::Type::Integer;
  } else if (a == "play") {
    ok = o.onlyKeys(kStationKeys) && (station == nullptr || station->type == JsonField::Type::Integer);
  } else if (a == "select") {
    ok = o.onlyKeys(kStationKeys) && station != nullptr && station->type == JsonField::Type::Integer;
  } else if (a == "volume") {
    ok = o.onlyKeys(kVolumeKeys) && volume != nullptr && volume->type == JsonField::Type::Integer;
  } else if (a == "mute") {
    ok = o.onlyKeys(kMuteKeys) && muted != nullptr && muted->type == JsonField::Type::Bool;
  } else if (a == "stop" || a == "pause" || a == "standby" || list) {
    ok = o.onlyKeys(kBareKeys);
  } else {
    return fail(400, "invalid_action",
                "Nieznana akcja: dozwolone play, pause, stop, next, previous, browse, select, confirm, cancel, volume, "
                "mute, standby");
  }
  if (!ok) {
    return fail(400, "invalid_request",
                "play: opcjonalnie stationId (liczba całkowita) albo searchId i result (wynik wyszukiwania); "
                "select: stationId; volume: volume (0-100); "
                "mute: muted (true/false); inne akcje bez dodatkowych pól");
  }
  if (a == "standby") {  // SOFT_STANDBY from WWW / API (UX-PWR-001); waking is an explicit play
    if (src.power == nullptr) return fail(503, "standby_unavailable", "Tryb czuwania nie działa w tej konfiguracji");
    const bool changed = src.power->enter(core::PowerCause::Api, src.nowMs ? src.nowMs() : 0);
    radioEvent(src, std::string("playback action=standby result=") + (changed ? "changed" : "unchanged"));
    return json(200, std::string("{\"api\":\"") + kApi + "\",\"action\":\"standby\",\"result\":\"" +
                         (changed ? "changed" : "unchanged") + "\",\"power\":\"standby\"}");
  }
  if (src.radio == nullptr || !src.radio->available() ||
      ((a == "volume" || a == "mute") && src.levels == nullptr)) {
    return fail(503, "audio_unavailable", "Usługa audio nie działa w tej konfiguracji");
  }
  const uint32_t t = src.nowMs ? src.nowMs() : 0;
  const core::Source source = activeSource(src);
  const uint32_t timeout = returnTimeoutMs(src);

  if (a == "volume" || a == "mute") {
    const audio::LevelOutcome r = a == "volume" ? src.levels->setVolume(volume->integer, t)
                                                : src.levels->setMute(muted->boolean, t);
    radioEvent(src, "playback action=" + a + " result=" + audio::levelStatusId(r.status) +
                        " ticket=" + std::to_string(r.ticket));
    return levelResult(src, a, r);
  }
  if (list && !core::sourceHasList(source)) {
    radioEvent(src, "playback action=" + a + " result=unsupported_for_source source=" + core::sourceId(source));
    return unsupportedForSource(source);
  }
  if (source == core::Source::Bluetooth) return btPlayback(src, a, station != nullptr || byResult, t);
  if (source == core::Source::HomeAssistant) return haPlayback(src, a, station != nullptr || byResult, t);
  if (a == "next" || a == "previous" || a == "browse" || a == "select" || a == "cancel") {
    radio::SelectOutcome r;
    if (a == "browse") {
      r = src.radio->browse(source, t, timeout);
    } else if (a == "cancel") {
      r = src.radio->cancel(source, t, timeout);
    } else if (a == "select") {
      const int64_t id = station->integer;
      r = id >= 1 && id <= 0xFFFFFFFFll ? src.radio->select(source, static_cast<uint32_t>(id), t, timeout)
                                        : radio::SelectOutcome{radio::SelectStatus::NotFound, {}};
    } else {
      r = src.radio->move(source, a == "next" ? 1 : -1, t, timeout);
    }
    radioEvent(src, "playback action=" + a + " result=" + radio::selectStatusId(r.status) +
                        " selection=" + (r.selection.open ? std::to_string(r.selection.stationId) : std::string("closed")));
    return selectResult(src, a, r);
  }
  if (byResult) {  // M4d: listen to a search result without saving it
    search::Result res;
    Response err;
    if (!pickResult(src, searchId, result, res, err)) {
      radioEvent(src, "playback action=play_result result=" + std::string(err.status == 409 ? "search_running" : "not_found"));
      return err;
    }
    const radio::PlayOutcome r = src.radio->playTemporary(res.name, res.url);
    radioEvent(src, "playback action=play_result search=" + std::to_string(searchId->integer) + " index=" +
                        std::to_string(result->integer) + " station=" +
                        (r.stationId != 0 ? std::to_string(r.stationId) : std::string("temporary")) +
                        " result=" + radio::playStatusId(r.status) + " ticket=" + std::to_string(r.ticket));
    if (r.status == radio::PlayStatus::Accepted || r.status == radio::PlayStatus::Unchanged) {
      wakeForPlay(src, t);
      return playResult(src, a, r, &res.name);
    }
    if (r.status == radio::PlayStatus::NotFound) return pickFailure(search::Pick::NoResult);
    return playFailure(r.status);
  }
  radio::PlayOutcome r;
  if (a == "play" && station != nullptr) {
    const int64_t id = station->integer;
    r = id >= 1 && id <= 0xFFFFFFFFll ? src.radio->play(static_cast<uint32_t>(id))
                                      : radio::PlayOutcome{radio::PlayStatus::NotFound, 0, 0};
  } else if (a == "play") {
    r = src.radio->resume();
  } else if (a == "confirm") {
    r = src.radio->confirm(source, t, timeout);
  } else {
    r = src.radio->stop();  // stop, pause: radio LIVE pauses by stopping (UX-PLY-009)
  }
  radioEvent(src, "playback action=" + a + " station=" + std::to_string(r.stationId) +
                      " result=" + radio::playStatusId(r.status) + " ticket=" + std::to_string(r.ticket));
  if (r.status == radio::PlayStatus::Accepted || r.status == radio::PlayStatus::Unchanged) {
    if (a == "play" || a == "confirm") wakeForPlay(src, t);
    return playResult(src, a, r);
  }
  return playFailure(r.status);
}

// PATCH /api/v2/settings: any subset of the writable keys, validated as a whole (nothing
// changes on any error), one atomic write, applied at once.
Response settingsWrite(const Sources& src, const JsonObject& o) {
  static const char* const kKeys[] = {"maxVolume",  "startupMode", "startupVolume", "outputMode",
                                      "encoderMode", "returnTimeoutS", "brightness", "scrollSpeed",
                                      "scrollPauseDs", "revision", nullptr};
  if (o.fields().empty() || !o.onlyKeys(kKeys)) {
    return fail(400, "invalid_request",
                "Dozwolone pola: maxVolume, startupMode, startupVolume, outputMode, encoderMode, returnTimeoutS, "
                "brightness, scrollSpeed, scrollPauseDs, revision (lastVolume tylko do odczytu)");
  }
  audio::SettingsPatch p;
  size_t values = 0;
  for (const JsonField& f : o.fields()) {
    const bool number = f.key == "maxVolume" || f.key == "startupVolume" || f.key == "returnTimeoutS" ||
                        f.key == "brightness" || f.key == "scrollSpeed" || f.key == "scrollPauseDs" ||
                        f.key == "revision";
    if (number != (f.type == JsonField::Type::Integer) || (!number && f.type != JsonField::Type::String)) {
      return fail(400, "invalid_request", "maxVolume, startupVolume, returnTimeoutS, brightness, scrollSpeed, "
                  "scrollPauseDs, revision: liczby całkowite; startupMode, outputMode, encoderMode: tekst",
                  nullptr, f.key.c_str());
    }
    if (f.key != "revision") ++values;
    bool known = true;
    if (f.key == "revision") {
      if (f.integer < 0 || f.integer > 0xFFFFFFFFll) {
        return fail(400, "invalid_value", "Wartość poza zakresem", "out_of_range", "revision");
      }
      p.expectedRevision = static_cast<uint32_t>(f.integer);
    } else if (f.key == "brightness") {
      p.brightness = f.integer;
    } else if (f.key == "scrollSpeed") {
      p.scrollSpeed = f.integer;
    } else if (f.key == "scrollPauseDs") {
      p.scrollPauseDs = f.integer;
    } else if (f.key == "maxVolume") {
      p.maxVolume = f.integer;
    } else if (f.key == "startupVolume") {
      p.startupVolume = f.integer;
    } else if (f.key == "returnTimeoutS") {
      p.returnTimeoutS = f.integer;
    } else if (f.key == "startupMode") {
      config::StartupMode m;
      known = config::parseStartupMode(f.str, m);
      p.startupMode = m;
    } else if (f.key == "outputMode") {
      config::OutputMode m;
      known = config::parseOutputMode(f.str, m);
      p.outputMode = m;
    } else {
      config::EncoderMode m;
      known = config::parseEncoderMode(f.str, m);
      p.encoderMode = m;
    }
    if (!known) return fail(400, "invalid_value", "Nieznana wartość ustawienia", "unknown_value", f.key.c_str());
  }
  if (values == 0) return fail(400, "invalid_request", "Brak ustawienia do zmiany (samo revision)");
  const audio::LevelOutcome r = src.levels->update(p, src.nowMs ? src.nowMs() : 0);
  if (src.event) {
    std::string keys;
    for (const JsonField& f : o.fields()) keys += (keys.empty() ? "" : ",") + f.key;
    src.event("SETTINGS write keys=" + keys + " result=" + audio::levelStatusId(r.status) +
              (r.field ? std::string(" field=") + r.field : std::string()) + " ticket=" + std::to_string(r.ticket));
  }
  switch (r.status) {
    case audio::LevelStatus::Changed:
    case audio::LevelStatus::Unchanged: {
      const bool changed = r.status == audio::LevelStatus::Changed;
      std::string body = std::string("{\"api\":\"") + kApi + "\",\"result\":\"" + (changed ? "changed" : "unchanged") +
                         "\",\"changed\":" + (changed ? "true" : "false") + ",\"ticket\":" +
                         (r.ticket != 0 ? std::to_string(r.ticket) : std::string("null")) +
                         ",\"restartRequired\":false,\"settings\":" + settingsJson(src) + "}";
      return json(200, std::move(body));
    }
    case audio::LevelStatus::InvalidValue:
      return fail(400, "invalid_value", "Wartość poza zakresem (limits w GET /api/v2/settings)", "out_of_range", r.field);
    case audio::LevelStatus::StorageUnavailable:
      return fail(503, "storage_unavailable", "Pamięć danych niedostępna");
    case audio::LevelStatus::StorageFailed:
      return fail(500, "storage_failed", "Zapis ustawień nie powiódł się; plik i wartości pozostały bez zmian");
    case audio::LevelStatus::Conflict:
      return fail(409, "conflict", "Ustawienia zmieniono w innym miejscu (WWW lub menu); odśwież i spróbuj ponownie");
    default:
      break;
  }
  return fail(500, "internal", "Błąd wewnętrzny");
}

// M4d: GET /api/v2/stations/search?q=<text>[&country=CC] starts a search (202), ?id=<n> polls it.
Response searchFailure(search::Failure f) {
  switch (f) {
    case search::Failure::Tls:
      return fail(502, "upstream_tls",
                  "Katalog stacji nie przeszedł weryfikacji TLS (certyfikat, nazwa lub data): połączenie odrzucone",
                  search::failureId(f));
    case search::Failure::TimeUnavailable:
      return fail(503, "time_unavailable",
                  "Brak aktualnego czasu (SNTP): certyfikatów nie da się sprawdzić, wyszukiwanie jest zablokowane",
                  search::failureId(f));
    case search::Failure::NoMemory:
      return fail(503, "insufficient_memory", "Za mało pamięci na bezpieczne połączenie: spróbuj później",
                  search::failureId(f));
    case search::Failure::TooLarge:
      return fail(502, "upstream_too_large", "Odpowiedź katalogu stacji przekracza limit rozmiaru", search::failureId(f));
    case search::Failure::HttpStatus:
    case search::Failure::BadResponse:
      return fail(502, "upstream_bad_response", "Katalog stacji odpowiedział niepoprawnie", search::failureId(f));
    case search::Failure::Timeout:
      return fail(504, "upstream_timeout", "Katalog stacji nie odpowiedział w wyznaczonym czasie", search::failureId(f));
    default:
      break;
  }
  return fail(503, "upstream_unavailable", "Katalog stacji jest nieosiągalny (żadne z luster nie odpowiada)",
              search::failureId(f));
}

Response searchGet(const Sources& src, const net::HttpRequest& q) {
  search::SearchRequest req;
  const search::QueryError qe = search::parseSearchRequest(q.query, req);
  if (qe != search::QueryError::None) {
    return fail(400, "invalid_query",
                "Zapytanie: q = 1-80 bajtów tekstu UTF-8 bez znaków sterujących; country = dwuliterowy kod kraju "
                "(opcjonalnie); id = numer wyszukiwania",
                search::queryErrorId(qe));
  }
  const uint32_t t = now(src);
  uint32_t id = req.id;
  if (!req.poll) {
    const search::StartOutcome so = src.search->start(req.query, t);
    if (so.status == search::StartStatus::Busy || so.status == search::StartStatus::TooSoon) {
      if (src.event) src.event(std::string("SEARCH start result=") + (so.status == search::StartStatus::Busy ? "busy" : "too_soon"));
      Response e = so.status == search::StartStatus::Busy
                       ? fail(429, "search_busy", "Trwa inne wyszukiwanie: poczekaj na jego wynik")
                       : fail(429, "search_rate_limited", "Za często: odczekaj chwilę przed kolejnym wyszukiwaniem");
      e.headers.emplace_back("Retry-After", std::to_string((so.retryAfterMs + 999) / 1000));
      return e;
    }
    id = so.id;
    if (src.event && so.status == search::StartStatus::Started) {
      // Never the query text: its length and the country filter only.
      src.event("SEARCH start id=" + std::to_string(id) + " q_bytes=" + std::to_string(req.query.text.size()) +
                " country=" + (req.query.country.empty() ? std::string("ALL") : req.query.country));
    }
  }
  search::SearchSnapshot snap;
  if (!src.search->snapshot(id, t, snap)) return pickFailure(search::Pick::NotFound);
  if (snap.state == search::SearchState::Failed) {
    Response e = searchFailure(snap.failure);
    e.headers.emplace_back("X-Search-Id", std::to_string(snap.id));
    return e;
  }
  return json(snap.state == search::SearchState::Running ? 202 : 200, searchJson(src, snap));
}

}  // namespace

bool Router::accept(const net::HttpRequest& q, Response& err, size_t& maxBody) {
  maxBody = 0;
  // M4e: a client of the configuration AP sees the portal only (never the panel or the API).
  if (src_.network != nullptr && src_.network->portalRequest(q)) return src_.network->portalAccept(q, err, maxBody);
  const Route* r = findRoute(src_, q.path);
  if (r == nullptr) {
    err = fail(404, "not_found", q.path.rfind("/api/", 0) == 0 ? "Nieznany zasób API" : "Nieznany zasób");
    return false;
  }
  if (!allows(*r, q.method)) {
    err = fail(405, "method_not_allowed", "Metoda niedozwolona dla tego zasobu");
    err.headers.emplace_back("Allow", r->allow);
    return false;
  }
  const Access access = r->publicGet && q.method == "GET" ? Access::Public : r->access;
  if (access != Access::Public) {
    if (!sameOrigin(q)) {
      err = fail(403, "origin_mismatch", "Żądanie z innego pochodzenia");
      return false;
    }
    if (src_.auth == nullptr) {
      err = fail(503, "auth_unavailable", "Zapisy przez sieć są niedostępne w tym obrazie");
      return false;
    }
  }
  if (access == Access::Admin) {
    if (src_.auth->account() != auth::AccountState::Ready) {
      err = accountUnavailable(src_.auth->account());
      return false;
    }
    auth::AuthResult a;
    a.status = src_.auth->authorize(cookie(q, kSessionCookie), header(q, "x-csrf-token"), q.method != "GET", now(src_));
    if (a.status != auth::AuthStatus::Ok) {
      err = authFailure(a);
      return false;
    }
  }
  if (q.path == kWsRoute && !wsHandshakeOk(src_, q, err)) return false;
  const bool bodyMethod = q.method == "POST" || q.method == "PUT" || q.method == "PATCH";
  if (!bodyMethod && q.contentLength > 0) {
    err = fail(413, "payload_too_large", "Ta metoda nie przyjmuje ciała żądania");
    return false;
  }
  if (r->body == Body::Json && bodyMethod && !isJsonType(q)) {
    err = fail(415, "unsupported_media_type", "Wymagany Content-Type: application/json");
    return false;
  }
  if (q.contentLength > r->maxBody) {
    err = fail(413, "payload_too_large", "Ciało żądania jest za duże");
    return false;
  }
  maxBody = bodyMethod ? r->maxBody : 0;
  return true;
}

Response Router::error(int status) {
  switch (status) {
    case 408:
      return fail(408, "request_timeout", "Przekroczony czas żądania");
    case 413:
      return fail(413, "payload_too_large", "Ciało żądania jest za duże");
    case 414:
      return fail(414, "uri_too_long", "Za długi adres");
    case 431:
      return fail(431, "headers_too_large", "Za duże nagłówki");
    case 501:
      return fail(501, "not_implemented", "Nieobsługiwane kodowanie żądania");
    case 505:
      return fail(505, "http_version", "Nieobsługiwana wersja HTTP");
    case 503:
      return fail(503, "server_busy", "Serwer jest zajęty, spróbuj za chwilę");
    default:
      return fail(400, "bad_request", "Nieprawidłowe żądanie HTTP");
  }
}

Response Router::handle(net::HttpRequest& q) {
  const std::string& path = q.path;
  if (src_.network != nullptr && src_.network->portalRequest(q)) {
    return src_.network->portalHandle(q, now(src_), src_.portalAsset);
  }
  if (path.rfind("/api/v2/onboarding", 0) == 0) {  // accepted on the AP, which closed meanwhile
    auth::secureWipe(q.body);
    return fail(409, "not_provisioning", "Portal konfiguracji jest teraz nieaktywny");
  }
  if (path == "/api/v2/catalog") return json(200, catalogJson(src_));
  if (path == "/api/v2/config") return json(200, configJson(src_));
  if (path == "/api/v2/system") return json(200, systemJson(src_));
  if (path == "/api/v2/audio" && src_.audio) {
    const audio::Snapshot snap = src_.audio();
    const radio::Station* st =
        src_.stations != nullptr && snap.sourceTag != 0 ? src_.stations->list().find(snap.sourceTag) : nullptr;
    AudioExtras extra;
    extra.source = activeSource(src_);
    audio::LevelView level;
    if (src_.levels != nullptr) {
      level = src_.levels->view();
      extra.level = &level;
    }
    radio::SelectionView sel;
    radio::NowPlaying np;
    if (src_.radio != nullptr && src_.stations != nullptr) {
      sel = src_.radio->selection(extra.source, now(src_), returnTimeoutMs(src_));
      extra.selection = &sel;
      extra.selectionName = stationName(src_, sel.stationId);
      extra.lastStationId = src_.radio->cursor();
      np = src_.radio->nowPlaying(snap, src_.stations->list());
      extra.now = &np;
      extra.resumable = src_.radio->resumable();
    }
    return json(200, audioJson(snap, st != nullptr ? st->name.c_str() : nullptr, &extra));
  }
  if (path == "/api/v2/settings" && q.method == "GET") return json(200, settingsJson(src_));
  if (path == "/api/v2/sources" && q.method == "GET") return json(200, sourcesJson(src_));
  if (path == kWsRoute) {
    // accept() checked Origin, the session and the handshake headers. The session id travels
    // with the connection (re-checked by the state feed, never logged).
    if (src_.ws == nullptr || src_.ws->full()) {
      Response e = fail(503, "ws_limit", "Osiągnięto limit połączeń WebSocket: spróbuj ponownie później");
      e.headers.emplace_back("Retry-After", "5");
      return e;
    }
    Response r;
    r.status = 101;
    r.upgrade = true;
    r.headers = {{"Upgrade", "websocket"},
                 {"Connection", "Upgrade"},
                 {"Sec-WebSocket-Accept", net::ws::acceptKey(header(q, "sec-websocket-key"))}};
    if (hasToken(q, "sec-websocket-protocol", "voxone.v2")) r.headers.emplace_back("Sec-WebSocket-Protocol", "voxone.v2");
    r.upgradeContext = cookie(q, kSessionCookie);
    return r;
  }
  if (path == "/api/v2/stations" && q.method == "GET") return json(200, stationsJson(src_));
  if (path == "/api/v2/network" && src_.network != nullptr) {
    return json(200, src_.network->networkJson(now(src_), src_.network->rssi ? src_.network->rssi() : 0));
  }
  if (path == "/api/v2/network/scan" && q.method == "GET" && src_.network != nullptr) {
    return json(200, src_.network->scanJson(now(src_)));
  }
  if (path == kSearchRoute) return searchGet(src_, q);
  if (path == "/api/v2/auth/session") {
    auth::SessionView v;
    if (src_.auth != nullptr) {
      v = src_.auth->view(cookie(q, kSessionCookie), now(src_));
    } else {
      v.account = auth::AccountState::StorageUnavailable;
    }
    return json(200, sessionJson(src_, v));
  }
  if (path.rfind("/api/", 0) != 0) {
    Asset a;
    if (!src_.asset(path, a)) return fail(404, "not_found", "Nieznany zasób");
    Response r;
    r.contentType = a.type;
    r.data = a.data;
    r.size = a.size;
    r.headers = {{"Cache-Control", "no-cache"},
                 {"X-Content-Type-Options", "nosniff"},
                 {"Content-Security-Policy", kPageCsp},
                 {"Referrer-Policy", "no-referrer"}};
    return r;
  }

  // Writes: accept() checked route, method, origin, session + CSRF (admin), type and size.
  auth::AuthService& au = *src_.auth;
  const uint32_t t = now(src_);
  JsonObject o;
  const bool parsed = o.parse(q.body);
  auth::secureWipe(q.body);  // may hold a password

  if (path == "/api/v2/auth/logout") {
    if (au.logout(cookie(q, kSessionCookie), t) != auth::AuthStatus::Ok) {
      auth::AuthResult a;
      a.status = auth::AuthStatus::Unauthenticated;
      return authFailure(a);
    }
    JsonWriter w;
    w.beginObject().field("api", kApi).field("result", "logged_out").endObject();
    Response r = json(200, w.str());
    r.headers.emplace_back("Set-Cookie", clearedCookie());
    return r;
  }
  if (path == "/api/v2/network/scan" && src_.network != nullptr) {  // POST, body ignored
    auth::AuthResult a;
    a.status = au.authorize(cookie(q, kSessionCookie), header(q, "x-csrf-token"), true, t);
    if (a.status != auth::AuthStatus::Ok) return authFailure(a);
    return src_.network->scanStart(t);
  }
  if (!parsed && !(q.method == "DELETE" && radioRoute(path))) return invalidJson();

  if (path == "/api/v2/network/wifi" && src_.network != nullptr) {
    auth::AuthResult a;  // the session may have expired while the body was read
    a.status = au.authorize(cookie(q, kSessionCookie), header(q, "x-csrf-token"), true, t);
    if (a.status != auth::AuthStatus::Ok) return authFailure(a);
    Response r = src_.network->change(o, t);
    o.wipe();
    return r;
  }

  if (path == "/api/v2/auth/setup" || path == "/api/v2/auth/login") {
    const bool setup = path == "/api/v2/auth/setup";
    static const char* const kSetupKeys[] = {"setupCode", "password", nullptr};
    static const char* const kLoginKeys[] = {"password", nullptr};
    const JsonField* f[2] = {nullptr, nullptr};
    if (!stringFields(o, setup ? kSetupKeys : kLoginKeys, f)) {
      return fail(400, "invalid_request", setup ? "Wymagane pola: setupCode, password" : "Wymagane pole: password");
    }
    auth::AuthResult a = setup ? au.setup(f[0]->str, f[1]->str, q.peer, t) : au.login(f[0]->str, q.peer, t);
    o.wipe();
    if (a.status != auth::AuthStatus::Ok) return authFailure(a);
    Response r = json(200, sessionJson(src_, au.view(a.sessionId, t)));
    r.headers.emplace_back("Set-Cookie", sessionCookie(a.sessionId, au.config().sessions.maxAgeMs / 1000));
    auth::secureWipe(a.sessionId);
    return r;
  }

  if (path == "/api/v2/auth/password") {
    static const char* const kKeys[] = {"currentPassword", "newPassword", nullptr};
    const JsonField* f[2] = {nullptr, nullptr};
    if (!stringFields(o, kKeys, f)) return fail(400, "invalid_request", "Wymagane pola: currentPassword, newPassword");
    const auth::AuthResult a = au.changePassword(cookie(q, kSessionCookie), f[0]->str, f[1]->str, q.peer, t);
    o.wipe();
    if (a.status != auth::AuthStatus::Ok) return authFailure(a);
    JsonWriter w;
    w.beginObject().field("api", kApi).field("result", "password_changed").field("sessionsInvalidated", true);
    w.endObject();
    Response r = json(200, w.str());
    r.headers.emplace_back("Set-Cookie", clearedCookie());
    return r;
  }

  if (radioRoute(path)) {
    auth::AuthResult a;  // the session may have expired while the body was read
    a.status = au.authorize(cookie(q, kSessionCookie), header(q, "x-csrf-token"), true, t);
    if (a.status != auth::AuthStatus::Ok) return authFailure(a);
    if (path == "/api/v2/playback") return playback(src_, o);
    return stationWrite(src_, q.method, path, o, parsed);
  }

  if (path == "/api/v2/settings") {
    auth::AuthResult a;  // the session may have expired while the body was read
    a.status = au.authorize(cookie(q, kSessionCookie), header(q, "x-csrf-token"), true, t);
    if (a.status != auth::AuthStatus::Ok) return authFailure(a);
    return settingsWrite(src_, o);
  }

  if (path == "/api/v2/sources") {
    auth::AuthResult a;  // the session may have expired while the body was read
    a.status = au.authorize(cookie(q, kSessionCookie), header(q, "x-csrf-token"), true, t);
    if (a.status != auth::AuthStatus::Ok) return authFailure(a);
    return sourcesWrite(src_, o);
  }

  if (path == "/api/v2/ha/media") {
    auth::AuthResult a;  // the session may have expired while the body was read
    a.status = au.authorize(cookie(q, kSessionCookie), header(q, "x-csrf-token"), true, t);
    if (a.status != auth::AuthStatus::Ok) {
      o.wipe();
      return authFailure(a);
    }
    return haMedia(src_, o);
  }

  if (path == "/api/v2/config/hardware") {
    // The session may have expired while the body was read.
    auth::AuthResult a;
    a.status = au.authorize(cookie(q, kSessionCookie), header(q, "x-csrf-token"), true, t);
    if (a.status != auth::AuthStatus::Ok) return authFailure(a);
    // One key per request: audio_out (M2c) or input (M5b: EC11 / Buttons3 / none, restart).
    static const char* const kAudioKeys[] = {"audio_out", nullptr};
    static const char* const kInputKeys[] = {"input", nullptr};
    const JsonField* f[1] = {nullptr};
    const bool input = o.find("input") != nullptr;
    if (!stringFields(o, input ? kInputKeys : kAudioKeys, f)) {
      return fail(400, "invalid_request",
                  "Dozwolone jest jedno pole: audio_out albo input (identyfikator z katalogu)");
    }
    const char* key = input ? "input" : "audio_out";
    const std::string id = f[0]->str;
    const config::SetResult sr = src_.settings.select(input ? Slot::Input : Slot::AudioOut, id.c_str());
    const bool known = config::findItem(src_.ctx.catalog, id.c_str()) != nullptr;
    if (src_.event) {
      src_.event(std::string("CONFIG write key=") + key + " value=" + (known ? id : std::string("?")) +
                 " result=" +
                 (sr == config::SetResult::Changed     ? "changed"
                  : sr == config::SetResult::Unchanged ? "unchanged"
                                                       : config::setResultId(sr)) +
                 " restart_required=" +
                 (src_.settings.restartRequired() ? "1" : "0"));
    }
    switch (sr) {
      case config::SetResult::Changed:
      case config::SetResult::Unchanged: {
        const bool changed = sr == config::SetResult::Changed;
        std::string body = std::string("{\"api\":\"") + kApi + "\",\"result\":\"" + (changed ? "changed" : "unchanged") +
                           "\",\"changed\":" + (changed ? "true" : "false") +
                           ",\"restartRequired\":" + (src_.settings.restartRequired() ? "true" : "false") +
                           ",\"config\":" + configJson(src_) + "}";
        return json(200, std::move(body));
      }
      case config::SetResult::StorageUnavailable:
        return fail(503, "storage_unavailable", "Pamięć danych niedostępna");
      case config::SetResult::StorageFailed:
        return fail(500, "storage_failed", "Zapis konfiguracji nie powiódł się; plik pozostał bez zmian");
      default:
        return fail(400, "invalid_value",
                    input ? "Wartość niedostępna dla input w tym katalogu i obrazie"
                          : "Wartość niedostępna dla audio_out w tym katalogu i obrazie",
                    config::setResultId(sr));
    }
  }
  return fail(404, "not_found", "Nieznany zasób API");
}

Response handle(const Sources& src, const std::string& method, const std::string& path) {
  Router router(src);
  net::HttpRequest q;
  q.method = method;
  q.path = path;
  q.headers.emplace_back("host", "localhost");
  Response err;
  size_t maxBody = 0;
  if (!router.accept(q, err, maxBody)) return err;
  return router.handle(q);
}

}  // namespace voxone::api
