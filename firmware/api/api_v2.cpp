#include "api/api_v2.h"

#include <cstring>

#include "api/json_reader.h"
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

Response fail(int status, const char* code, const char* message, const char* reason = nullptr) {
  JsonWriter w;
  w.beginObject().key("error").beginObject().field("code", code).field("message", message);
  if (reason != nullptr) w.field("reason", reason);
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
  // M2c: audio_out can be changed by the logged-in administrator (PUT /api/v2/config/hardware).
  w.field("writable", src.auth != nullptr);
  w.key("writableKeys").beginArray();
  if (src.auth != nullptr) w.value("audio_out");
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
  w.key("heap").beginObject().field("free", i.heapFree).field("min", i.heapMin).endObject();
  w.key("storage").beginObject().field("state", i.storageState).field("totalBytes", i.storageTotal);
  w.field("usedBytes", i.storageUsed).endObject();
  w.key("network").beginObject().field("state", i.networkState).field("ip", i.ip).endObject();
  w.endObject();
  return w.str();
}

std::string audioJson(const audio::Snapshot& s, const char* stationName) {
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
  w.key("radio").beginObject().key("stationId");
  if (s.sourceTag != 0) {
    w.value(s.sourceTag);
  } else {
    w.null();
  }
  w.field("stationName", s.sourceTag != 0 ? stationName : nullptr).endObject();
  w.key("requests").beginObject().field("accepted", s.requestsAccepted).field("applied", s.requestsApplied);
  w.endObject();
  w.endObject();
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
    {"/api/v2/stations/", "PATCH, DELETE", Access::Admin, Body::Json, kStationBodyMax, true},
    {"/api/v2/playback", "POST", Access::Admin, Body::Json, kPlaybackBodyMax},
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

// Body: stations JSON plus the result of this change.
Response stationResult(const Sources& src, int status, const char* result, uint32_t id, bool appliesOnNextPlay) {
  std::string body = std::string("{\"api\":\"") + kApi + "\",\"result\":\"" + result + "\",\"id\":" +
                     std::to_string(id) + ",\"appliesOnNextPlay\":" + (appliesOnNextPlay ? "true" : "false") +
                     ",\"list\":" + stationsJson(src) + "}";
  return json(status, std::move(body));
}

// POST /api/v2/stations {"name","url"}; PATCH /api/v2/stations/<id> {"name"?,"url"?,"position"?};
// DELETE /api/v2/stations/<id>.
Response stationWrite(const Sources& src, const std::string& method, const std::string& path, const JsonObject& o,
                      bool parsed) {
  radio::StationStore& st = *src.stations;
  if (method == "POST") {
    static const char* const kKeys[] = {"name", "url", nullptr};
    const JsonField* f[2] = {nullptr, nullptr};
    if (!stringFields(o, kKeys, f)) return fail(400, "invalid_request", "Wymagane pola tekstowe: name, url");
    const radio::StoreOutcome r = st.add(f[0]->str, f[1]->str);
    radioEvent(src, "station action=add id=" + std::to_string(r.id) + " result=" +
                        (r.result == radio::StoreResult::Invalid ? radio::stationErrorId(r.error)
                                                                 : radio::storeResultId(r.result)) +
                        " count=" + std::to_string(st.list().size()));
    if (r.result != radio::StoreResult::Changed) return stationFailure(r);
    return stationResult(src, 201, "created", r.id, false);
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

// POST /api/v2/playback {"action": play|next|previous|stop|volume, "stationId"?, "volume"?}
Response playback(const Sources& src, const JsonObject& o) {
  const JsonField* action = o.find("action");
  if (action == nullptr || action->type != JsonField::Type::String) {
    return fail(400, "invalid_request", "Wymagane pole action: play, next, previous, stop lub volume");
  }
  const std::string& a = action->str;
  static const char* const kPlayKeys[] = {"action", "stationId", nullptr};
  static const char* const kVolumeKeys[] = {"action", "volume", nullptr};
  static const char* const kBareKeys[] = {"action", nullptr};
  const JsonField* station = o.find("stationId");
  const JsonField* volume = o.find("volume");
  bool ok;
  if (a == "play") {
    ok = o.onlyKeys(kPlayKeys) && station != nullptr && station->type == JsonField::Type::Integer;
  } else if (a == "volume") {
    ok = o.onlyKeys(kVolumeKeys) && volume != nullptr && volume->type == JsonField::Type::Integer;
  } else if (a == "next" || a == "previous" || a == "stop") {
    ok = o.onlyKeys(kBareKeys);
  } else {
    return fail(400, "invalid_action", "Nieznana akcja: dozwolone play, next, previous, stop, volume");
  }
  if (!ok) {
    return fail(400, "invalid_request",
                "play wymaga stationId (liczba całkowita), volume wymaga volume (0-100); inne akcje bez dodatkowych pól");
  }
  if (src.radio == nullptr || !src.radio->available()) {
    return fail(503, "audio_unavailable", "Usługa audio nie działa w tej konfiguracji");
  }
  radio::PlayOutcome r;
  if (a == "play") {
    const int64_t id = station->integer;
    r = id >= 1 && id <= 0xFFFFFFFFll ? src.radio->play(static_cast<uint32_t>(id))
                                      : radio::PlayOutcome{radio::PlayStatus::NotFound, 0, 0};
  } else if (a == "next") {
    r = src.radio->next();
  } else if (a == "previous") {
    r = src.radio->previous();
  } else if (a == "stop") {
    r = src.radio->stop();
  } else {
    r = src.radio->volume(volume->integer);
  }
  radioEvent(src, "playback action=" + a + " station=" + std::to_string(r.stationId) +
                      " result=" + radio::playStatusId(r.status) + " ticket=" + std::to_string(r.ticket));
  switch (r.status) {
    case radio::PlayStatus::Accepted:
    case radio::PlayStatus::Unchanged: {
      const bool accepted = r.status == radio::PlayStatus::Accepted;
      const radio::Station* st = r.stationId != 0 ? src.stations->list().find(r.stationId) : nullptr;
      JsonWriter w;
      w.beginObject().field("api", kApi).field("result", accepted ? "accepted" : "unchanged").field("action", a);
      w.key("ticket");
      if (accepted) {
        w.value(r.ticket);
      } else {
        w.null();
      }
      w.key("station");
      if (st != nullptr) {
        w.beginObject().field("id", st->id).field("name", st->name).endObject();
      } else {
        w.null();
      }
      // Accepted means queued: the outcome is the audio state (GET /api/v2/audio, requests.applied).
      w.field("status", "/api/v2/audio").endObject();
      return json(accepted ? 202 : 200, w.str());
    }
    case radio::PlayStatus::NoStations:
      return fail(409, "no_stations", "Lista stacji jest pusta");
    case radio::PlayStatus::NotFound:
      return fail(404, "station_not_found", "Nie ma stacji o tym identyfikatorze");
    case radio::PlayStatus::Busy: {
      Response e = fail(429, "busy", "Kolejka poleceń audio jest pełna: spróbuj ponownie");
      e.headers.emplace_back("Retry-After", "1");
      return e;
    }
    case radio::PlayStatus::BadVolume:
      return fail(400, "invalid_volume", "Głośność: liczba całkowita 0-100");
    case radio::PlayStatus::Unavailable:
      break;
  }
  return fail(503, "audio_unavailable", "Usługa audio nie działa w tej konfiguracji");
}

}  // namespace

bool Router::accept(const net::HttpRequest& q, Response& err, size_t& maxBody) {
  maxBody = 0;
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
  if (r->access != Access::Public) {
    if (!sameOrigin(q)) {
      err = fail(403, "origin_mismatch", "Żądanie z innego pochodzenia");
      return false;
    }
    if (src_.auth == nullptr) {
      err = fail(503, "auth_unavailable", "Zapisy przez sieć są niedostępne w tym obrazie");
      return false;
    }
  }
  if (r->access == Access::Admin) {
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
  if (path == "/api/v2/catalog") return json(200, catalogJson(src_));
  if (path == "/api/v2/config") return json(200, configJson(src_));
  if (path == "/api/v2/system") return json(200, systemJson(src_));
  if (path == "/api/v2/audio" && src_.audio) {
    const audio::Snapshot snap = src_.audio();
    const radio::Station* st =
        src_.stations != nullptr && snap.sourceTag != 0 ? src_.stations->list().find(snap.sourceTag) : nullptr;
    return json(200, audioJson(snap, st != nullptr ? st->name.c_str() : nullptr));
  }
  if (path == "/api/v2/stations" && q.method == "GET") return json(200, stationsJson(src_));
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
  if (!parsed && !(q.method == "DELETE" && radioRoute(path))) return invalidJson();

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

  if (path == "/api/v2/config/hardware") {
    // The session may have expired while the body was read.
    auth::AuthResult a;
    a.status = au.authorize(cookie(q, kSessionCookie), header(q, "x-csrf-token"), true, t);
    if (a.status != auth::AuthStatus::Ok) return authFailure(a);
    static const char* const kKeys[] = {"audio_out", nullptr};
    const JsonField* f[1] = {nullptr};
    if (!stringFields(o, kKeys, f)) {
      return fail(400, "invalid_request", "Dozwolone jest wyłącznie pole audio_out (identyfikator z katalogu)");
    }
    const std::string id = f[0]->str;
    const config::SetResult sr = src_.settings.select(Slot::AudioOut, id.c_str());
    const bool known = config::findItem(src_.ctx.catalog, id.c_str()) != nullptr;
    if (src_.event) {
      src_.event(std::string("CONFIG write key=audio_out value=") + (known ? id : std::string("?")) +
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
        return fail(400, "invalid_value", "Wartość niedostępna dla audio_out w tym katalogu i obrazie",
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
