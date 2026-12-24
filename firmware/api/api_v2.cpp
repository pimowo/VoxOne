#include "api/api_v2.h"

#include "api/json_writer.h"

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

Response json(int status, std::string body) {
  Response r;
  r.status = status;
  r.contentType = kJson;
  r.body = std::move(body);
  r.headers = {{"Cache-Control", "no-store"}, {"X-Content-Type-Options", "nosniff"}};
  return r;
}

Response error(int status, const char* code, const char* message) {
  JsonWriter w;
  w.beginObject().key("error").beginObject().field("code", code).field("message", message);
  w.endObject().endObject();
  return json(status, w.str());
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
  // M2b: no network write path exists (authentication comes first).
  w.field("writable", false).endObject();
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
  w.key("heap").beginObject().field("free", i.heapFree).field("min", i.heapMin).endObject();
  w.key("storage").beginObject().field("state", i.storageState).field("totalBytes", i.storageTotal);
  w.field("usedBytes", i.storageUsed).endObject();
  w.key("network").beginObject().field("state", i.networkState).field("ip", i.ip).endObject();
  w.endObject();
  return w.str();
}

std::string audioJson(const audio::Snapshot& s) {
  const audio::BackendStatus& m = s.media;
  JsonWriter w;
  w.beginObject()
      .field("api", kApi)
      .field("state", audio::stateId(s.state))
      .field("error", audio::errorId(s.error))
      .field("cause", audio::errorId(s.cause))
      .field("errorClass", audio::errorClassId(s.errorClass))
      .field("httpStatus", static_cast<uint32_t>(m.httpStatus > 0 ? m.httpStatus : 0))
      .field("retries", static_cast<uint32_t>(s.retries))
      .field("maxRetries", static_cast<uint32_t>(s.maxRetries))
      .field("retryInMs", s.retryInMs)
      .field("session", s.session)
      .field("attempts", s.attempts)
      .field("recoveries", s.recoveries)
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
  w.endObject();
  return w.str();
}

Response handle(const Sources& src, const std::string& method, const std::string& path) {
  if (method != "GET") {
    Response r = error(405, "method_not_allowed", "API v2 i strona są tylko do odczytu (GET)");
    r.headers.emplace_back("Allow", "GET");
    return r;
  }
  if (path == "/api/v2/catalog") return json(200, catalogJson(src));
  if (path == "/api/v2/config") return json(200, configJson(src));
  if (path == "/api/v2/system") return json(200, systemJson(src));
  if (path == "/api/v2/audio" && src.audio) return json(200, audioJson(src.audio()));
  if (path.rfind("/api/", 0) == 0) return error(404, "not_found", "Nieznany zasób API");

  Asset a;
  if (src.asset(path, a)) {
    Response r;
    r.contentType = a.type;
    r.data = a.data;
    r.size = a.size;
    r.headers = {{"Cache-Control", "no-cache"}, {"X-Content-Type-Options", "nosniff"}};
    if (path == "/") {
      r.headers.emplace_back("Content-Security-Policy",
                             "default-src 'self'; script-src 'self'; style-src 'self'; "
                             "object-src 'none'; base-uri 'none'; frame-ancestors 'none'");
    }
    return r;
  }
  return error(404, "not_found", "Nieznany zasób");
}

}  // namespace voxone::api
