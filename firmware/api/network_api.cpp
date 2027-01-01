#include "api/network_api.h"

#include <cstdio>

#include "api/json_reader.h"
#include "api/json_writer.h"

namespace voxone::api {

namespace {

constexpr const char* kApi = "voxone.v2";
constexpr const char* kPortalCsp =
    "default-src 'self'; script-src 'self'; style-src 'self'; connect-src 'self'; img-src 'self'; "
    "object-src 'none'; base-uri 'none'; form-action 'none'; frame-ancestors 'none'";
constexpr const char* kOnboarding = "/api/v2/onboarding";
constexpr const char* kOnboardingScan = "/api/v2/onboarding/scan";
constexpr const char* kOnboardingConnect = "/api/v2/onboarding/connect";
constexpr const char* kOnboardingFinish = "/api/v2/onboarding/finish";

std::string ipText(uint32_t ip) {
  if (ip == 0) return {};
  char buf[16];
  std::snprintf(buf, sizeof(buf), "%u.%u.%u.%u", static_cast<unsigned>(ip >> 24), static_cast<unsigned>((ip >> 16) & 0xFF),
                static_cast<unsigned>((ip >> 8) & 0xFF), static_cast<unsigned>(ip & 0xFF));
  return buf;
}

std::string lower(std::string s) {
  for (char& c : s) {
    if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
  }
  return s;
}

bool jsonType(const net::HttpRequest& q) {
  const std::string* ct = q.header("content-type");
  if (ct == nullptr) return false;
  std::string t = lower(*ct);
  const size_t semi = t.find(';');
  if (semi != std::string::npos) t.resize(semi);
  while (!t.empty() && (t.back() == ' ' || t.back() == '\t')) t.pop_back();
  return t == "application/json";
}

void scanObject(JsonWriter& w, const net::ScanView& s) {
  w.key("scan").beginObject().field("running", s.running).field("seq", s.seq);
  w.key("ageS");
  if (s.ageMs == 0) {
    w.null();
  } else {
    w.value(s.ageMs / 1000);
  }
  w.key("networks").beginArray();
  if (s.entries != nullptr) {
    for (const net::ScanEntry& e : *s.entries) {
      const bool supported = e.security == net::Security::Open || e.security == net::Security::Personal;
      w.beginObject()
          .field("ssid", e.ssid)
          .field("rssi", static_cast<int64_t>(e.rssi))
          .field("channel", static_cast<uint32_t>(e.channel))
          .field("security", net::securityId(e.security))
          .field("wpa3", e.wpa3)
          .field("supported", supported)
          .endObject();
    }
  }
  w.endArray().endObject();
}

void changeObject(JsonWriter& w, const net::ChangeView& c, uint32_t ip) {
  w.key("change").beginObject()
      .field("seq", c.seq)
      .field("kind", net::changeKindId(c.kind))
      .field("state", net::changeStateId(c.state))
      .field("error", net::netErrorId(c.error))
      .field("saved", c.saved)
      .field("rolledBack", c.rolledBack);
  w.key("ip");
  if (c.state == net::ChangeState::Succeeded && ip != 0) {
    w.value(ipText(ip));
  } else {
    w.null();
  }
  w.endObject();
}

Response requestFailure(net::Request r, net::CredentialError why, bool portal) {
  switch (r) {
    case net::Request::NotAllowed:
      return portal ? failResponse(409, "not_provisioning", "Portal konfiguracji jest teraz nieaktywny")
                    : failResponse(409, "not_online", "Zmiana sieci jest możliwa tylko, gdy urządzenie jest w sieci");
    case net::Request::Busy:
      return failResponse(409, "busy", "Trwa łączenie lub skanowanie, spróbuj za chwilę");
    case net::Request::RateLimited: {
      Response e = failResponse(429, "rate_limited", "Za dużo prób, odczekaj chwilę");
      e.headers.emplace_back("Retry-After", "10");
      return e;
    }
    case net::Request::PasswordRequired:
      return failResponse(400, "password_required",
                          "Podaj hasło sieci (sieć otwarta wymaga jawnego potwierdzenia)", nullptr, "password");
    case net::Request::Invalid: {
      const bool ssid = why == net::CredentialError::SsidLength || why == net::CredentialError::SsidChars;
      return failResponse(400, "invalid_value",
                          ssid ? "Nazwa sieci (SSID): 1–32 bajty tekstu bez znaków sterujących"
                               : "Hasło: 8–63 znaki ASCII albo 64 cyfry szesnastkowe",
                          net::credentialErrorId(why), ssid ? "ssid" : "password");
    }
    default:
      return failResponse(500, "internal", "Nieoczekiwany wynik");
  }
}

}  // namespace

NetworkApi::NetworkApi(net::WifiManager& wifi, auth::RandomFill rng, uint32_t portalAddress, std::string portalHost)
    : wifi_(wifi), rng_(std::move(rng)), address_(portalAddress), host_(std::move(portalHost)) {}

bool NetworkApi::portalRequest(const net::HttpRequest& q) const {
  return q.local == address_ && wifi_.status().apUp;
}

const std::string& NetworkApi::token() {
  const uint32_t s = wifi_.apSessions();
  if (token_.empty() || tokenSession_ != s) {
    auth::secureWipe(token_);
    token_ = auth::randomToken(rng_, 16);
    tokenSession_ = s;
  }
  return token_;
}

bool NetworkApi::portalOrigin(const net::HttpRequest& q) const {
  const std::string* origin = q.header("origin");
  if (origin != nullptr && *origin != "http://" + host_) return false;
  const std::string* site = q.header("sec-fetch-site");
  return site == nullptr || *site == "same-origin" || *site == "none";
}

bool NetworkApi::portalAccept(const net::HttpRequest& q, Response& err, size_t& maxBody) {
  maxBody = 0;
  const std::string* host = q.header("host");
  const bool api = q.path.rfind("/api/", 0) == 0;
  const bool post = q.method == "POST";
  const bool get = q.method == "GET" || q.method == "HEAD";
  if (host == nullptr || lower(*host) != host_) {
    if (get) {  // captive portal: a phone's connectivity check or a typed name lands on the portal
      err.status = 302;
      err.headers = {{"Location", "http://" + host_ + "/"}, {"Cache-Control", "no-store"}};
      return false;
    }
    err = failResponse(403, "host_mismatch", "Portal odpowiada tylko pod adresem urządzenia w sieci konfiguracyjnej");
    return false;
  }
  const bool route = q.path == kOnboarding || q.path == kOnboardingScan || q.path == kOnboardingConnect ||
                     q.path == kOnboardingFinish;
  if (!api) {
    if (!get) {
      err = failResponse(405, "method_not_allowed", "Metoda niedozwolona dla tego zasobu");
      err.headers.emplace_back("Allow", "GET");
      return false;
    }
    return true;  // portal files, or a redirect to "/" for any other path (handle)
  }
  if (!route) {
    err = failResponse(404, "not_found", "W trybie konfiguracji Wi‑Fi dostępny jest tylko portal");
    return false;
  }
  if (q.path == kOnboarding ? !get : !post) {
    err = failResponse(405, "method_not_allowed", "Metoda niedozwolona dla tego zasobu");
    err.headers.emplace_back("Allow", q.path == kOnboarding ? "GET" : "POST");
    return false;
  }
  if (post) {
    if (!portalOrigin(q)) {
      err = failResponse(403, "origin_mismatch", "Żądanie z innego pochodzenia");
      return false;
    }
    const std::string* t = q.header("x-csrf-token");
    if (t == nullptr || !auth::ctEqual(*t, token())) {
      err = failResponse(403, "csrf_invalid", "Brak lub nieprawidłowy token portalu: odśwież stronę");
      return false;
    }
    if (q.path == kOnboardingConnect) {
      if (!jsonType(q)) {
        err = failResponse(415, "unsupported_media_type", "Wymagany Content-Type: application/json");
        return false;
      }
      if (q.contentLength > kNetworkBodyMax) {
        err = failResponse(413, "payload_too_large", "Ciało żądania jest za duże");
        return false;
      }
      maxBody = kNetworkBodyMax;
      return true;
    }
    if (q.contentLength > 64) {
      err = failResponse(413, "payload_too_large", "Ciało żądania jest za duże");
      return false;
    }
    maxBody = 64;
    return true;
  }
  if (q.contentLength > 0) {
    err = failResponse(413, "payload_too_large", "Ta metoda nie przyjmuje ciała żądania");
    return false;
  }
  return true;
}

Response NetworkApi::portalHandle(net::HttpRequest& q, uint32_t nowMs,
                                  const std::function<bool(const std::string&, Asset&)>& asset) {
  if (q.path.rfind("/api/", 0) != 0) {
    Asset a;
    if (!asset || !asset(q.path, a)) {
      Response r;
      r.status = 302;
      r.headers = {{"Location", "http://" + host_ + "/"}, {"Cache-Control", "no-store"}};
      return r;
    }
    Response r;
    r.contentType = a.type;
    r.data = a.data;
    r.size = a.size;
    r.headers = {{"Cache-Control", "no-store"},
                 {"X-Content-Type-Options", "nosniff"},
                 {"Content-Security-Policy", kPortalCsp},
                 {"Referrer-Policy", "no-referrer"}};
    return r;
  }
  if (q.path == kOnboarding) {
    const net::NetStatus s = wifi_.status();
    JsonWriter w;
    w.beginObject()
        .field("api", kApi)
        .field("portal", true)
        .field("state", net::netStateId(s.state))
        .field("reason", net::apReasonId(s.apReason))
        .field("error", net::netErrorId(s.error))
        .field("csrf", token());
    changeObject(w, s.change, s.ip);
    scanObject(w, wifi_.scan(nowMs));
    w.endObject();
    return jsonResponse(200, w.str());
  }
  if (q.path == kOnboardingScan) {
    auth::secureWipe(q.body);
    const net::Request r = wifi_.requestScan(nowMs);
    if (r != net::Request::Accepted) return requestFailure(r, net::CredentialError::None, true);
    JsonWriter w;
    w.beginObject().field("api", kApi).field("result", "started").endObject();
    return jsonResponse(202, w.str());
  }
  if (q.path == kOnboardingFinish) {
    auth::secureWipe(q.body);
    const net::Request r = wifi_.portalFinish(nowMs);
    if (r != net::Request::Accepted) return requestFailure(r, net::CredentialError::None, true);
    JsonWriter w;
    w.beginObject().field("api", kApi).field("result", "closing").endObject();
    return jsonResponse(202, w.str());
  }
  // connect
  JsonObject o;
  const bool parsed = o.parse(q.body);
  auth::secureWipe(q.body);
  static const char* const kKeys[] = {"ssid", "password", nullptr};
  const JsonField* ssid = parsed ? o.find("ssid") : nullptr;
  const JsonField* pw = parsed ? o.find("password") : nullptr;
  if (!parsed || !o.onlyKeys(kKeys) || ssid == nullptr || ssid->type != JsonField::Type::String ||
      (pw != nullptr && pw->type != JsonField::Type::String)) {
    return failResponse(400, "invalid_request", "Wymagane pola: ssid, password (puste = sieć otwarta)");
  }
  net::WifiCredentials c(ssid->str, pw != nullptr ? pw->str : std::string());
  o.wipe();
  net::CredentialError why = net::CredentialError::None;
  const net::Request r = wifi_.portalConnect(c, nowMs, &why);
  c.wipe();
  if (r != net::Request::Accepted) return requestFailure(r, why, true);
  if (event) event("NET portal connect=accepted");
  JsonWriter w;
  w.beginObject().field("api", kApi).field("result", "accepted").field("seq", wifi_.status().change.seq).endObject();
  return jsonResponse(202, w.str());
}

std::string NetworkApi::networkJson(uint32_t nowMs, int rssiDbm) const {
  const net::NetStatus s = wifi_.status();
  JsonWriter w;
  w.beginObject()
      .field("api", kApi)
      .field("state", net::netStateId(s.state))
      .field("error", net::netErrorId(s.error))
      .field("ip", ipText(s.ip));
  w.key("rssi");
  if (rssiDbm != 0) {
    w.value(static_cast<int64_t>(rssiDbm));
  } else {
    w.null();
  }
  w.field("ssid", wifi_.activeSsid()).field("saved", s.saved).field("bench", s.bench);
  changeObject(w, s.change, s.ip);
  scanObject(w, wifi_.scan(nowMs));
  w.endObject();
  return w.str();
}

std::string NetworkApi::scanJson(uint32_t nowMs) const {
  JsonWriter w;
  w.beginObject().field("api", kApi);
  scanObject(w, wifi_.scan(nowMs));
  w.endObject();
  return w.str();
}

Response NetworkApi::scanStart(uint32_t nowMs) {
  const net::Request r = wifi_.requestScan(nowMs);
  if (r != net::Request::Accepted) return requestFailure(r, net::CredentialError::None, false);
  JsonWriter w;
  w.beginObject().field("api", kApi).field("result", "started").endObject();
  return jsonResponse(202, w.str());
}

Response NetworkApi::change(const JsonObject& o, uint32_t nowMs) {
  static const char* const kKeys[] = {"ssid", "password", "open", nullptr};
  const JsonField* ssid = o.find("ssid");
  const JsonField* pw = o.find("password");
  const JsonField* open = o.find("open");
  if (!o.onlyKeys(kKeys) || ssid == nullptr || ssid->type != JsonField::Type::String ||
      (pw != nullptr && pw->type != JsonField::Type::String && pw->type != JsonField::Type::Null) ||
      (open != nullptr && open->type != JsonField::Type::Bool)) {
    return failResponse(400, "invalid_request", "Wymagane pole: ssid; opcjonalnie password (puste = bez zmian), open");
  }
  const bool keep = pw == nullptr || pw->type == JsonField::Type::Null || pw->str.empty();
  net::WifiCredentials c(ssid->str, keep ? std::string() : pw->str);
  net::CredentialError why = net::CredentialError::None;
  const net::Request r = wifi_.panelChange(c, keep, open != nullptr && open->boolean, nowMs, &why);
  c.wipe();
  if (event) event(std::string("NET change kind=panel request=") + net::requestId(r));
  if (r == net::Request::Unchanged) {
    JsonWriter w;
    w.beginObject().field("api", kApi).field("result", "unchanged").endObject();
    return jsonResponse(200, w.str());
  }
  if (r != net::Request::Accepted) return requestFailure(r, why, false);
  JsonWriter w;
  w.beginObject()
      .field("api", kApi)
      .field("result", "accepted")
      .field("seq", wifi_.status().change.seq)
      .field("reconnect", true)
      .endObject();
  return jsonResponse(202, w.str());
}

}  // namespace voxone::api
