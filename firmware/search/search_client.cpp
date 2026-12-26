#include "search/search_client.h"

#include "search/http_reader.h"

namespace voxone::search {

const char* failureId(Failure f) {
  switch (f) {
    case Failure::None:
      return "none";
    case Failure::Dns:
      return "dns";
    case Failure::Connect:
      return "connect";
    case Failure::Timeout:
      return "timeout";
    case Failure::Tls:
      return "tls";
    case Failure::TimeUnavailable:
      return "time_unavailable";
    case Failure::NoMemory:
      return "no_memory";
    case Failure::HttpStatus:
      return "http_status";
    case Failure::TooLarge:
      return "too_large";
    case Failure::BadResponse:
      return "bad_response";
  }
  return "unknown";
}

const char* certValidityId(CertValidity v) {
  switch (v) {
    case CertValidity::Valid:
      return "valid";
    case CertValidity::NotYetValid:
      return "not_yet_valid";
    case CertValidity::Expired:
      return "expired";
    case CertValidity::BadDate:
      return "bad_date";
    case CertValidity::NoClock:
      return "no_clock";
  }
  return "unknown";
}

int64_t certEpoch(const CertTime& t) {
  if (t.year < 1950 || t.year > 9999 || t.mon < 1 || t.mon > 12 || t.day < 1 || t.hour < 0 || t.hour > 23 ||
      t.min < 0 || t.min > 59 || t.sec < 0 || t.sec > 60) {
    return -1;
  }
  static const int kDays[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
  const bool leap = (t.year % 4 == 0 && t.year % 100 != 0) || t.year % 400 == 0;
  const int maxDay = kDays[t.mon - 1] + (t.mon == 2 && leap ? 1 : 0);
  if (t.day > maxDay) return -1;
  // Days from 1970-01-01 (proleptic Gregorian, H. Hinnant's days_from_civil).
  const int64_t y = t.year - (t.mon <= 2 ? 1 : 0);
  const int64_t era = (y >= 0 ? y : y - 399) / 400;
  const int64_t yoe = y - era * 400;
  const int64_t mp = (t.mon + 9) % 12;
  const int64_t doy = (153 * mp + 2) / 5 + t.day - 1;
  const int64_t doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
  const int64_t days = era * 146097 + doe - 719468;
  return days * 86400 + t.hour * 3600 + t.min * 60 + t.sec;
}

CertValidity certValidity(const CertTime& from, const CertTime& to, int64_t now) {
  if (now < kMinPlausibleEpoch) return CertValidity::NoClock;
  const int64_t a = certEpoch(from);
  const int64_t b = certEpoch(to);
  if (a < 0 || b < 0 || b < a) return CertValidity::BadDate;
  if (now < a) return CertValidity::NotYetValid;
  if (now > b) return CertValidity::Expired;
  return CertValidity::Valid;
}

std::string requestText(const Mirror& m, const std::string& path, const std::string& userAgent) {
  std::string r = "GET " + path + " HTTP/1.1\r\nHost: " + m.name;
  if (m.port != 443) r += ":" + std::to_string(m.port);
  r += "\r\nUser-Agent: " + userAgent +
       "\r\nAccept: application/json\r\nAccept-Encoding: identity\r\nConnection: close\r\n\r\n";
  return r;
}

std::string summaryLine(uint32_t id, const SearchOutcome& o) {
  std::string l = "SEARCH done id=" + std::to_string(id) + " result=" + (o.failure == Failure::None ? "ok" : failureId(o.failure)) +
                  " mirror=" + (o.mirror != nullptr ? o.mirror : "-") + " ms=" + std::to_string(o.elapsedMs) + " attempts=";
  for (size_t i = 0; i < o.attemptCount; ++i) {
    const Attempt& a = o.attempts[i];
    if (i != 0) l += ",";
    l += std::string(a.mirror != nullptr ? a.mirror : "?") + ":" + (a.failure == Failure::None ? "ok" : failureId(a.failure)) +
         ":" + std::to_string(a.ms);
    if (a.httpStatus != 0 && a.httpStatus != 200) l += ":" + std::to_string(a.httpStatus);
  }
  if (o.attemptCount == 0) l += "-";
  l += " bytes=" + std::to_string(o.bodyBytes);
  return l;
}

std::string parseLine(uint32_t id, const SearchOutcome& o) {
  return "SEARCH parse id=" + std::to_string(id) + " records=" + std::to_string(o.stats.records) +
         " kept=" + std::to_string(o.stats.kept) + " broken=" + std::to_string(o.stats.broken) +
         " invalid=" + std::to_string(o.stats.invalid) + " local=" + std::to_string(o.stats.local) +
         " duplicate=" + std::to_string(o.stats.duplicate) + " overflow=" + std::to_string(o.stats.overflow);
}

namespace {

int rank(Failure f) {
  switch (f) {
    case Failure::Tls:
      return 9;
    case Failure::TimeUnavailable:
      return 8;
    case Failure::NoMemory:
      return 7;
    case Failure::TooLarge:
      return 6;
    case Failure::BadResponse:
    case Failure::HttpStatus:
      return 5;
    case Failure::Timeout:
      return 4;
    case Failure::Dns:
    case Failure::Connect:
      return 3;
    case Failure::None:
      break;
  }
  return 0;
}

// One mirror: request -> complete response -> parsed results.
Failure attempt(Transport& t, const Mirror& m, const std::string& path, const ClientConfig& cfg,
                const std::function<uint32_t()>& clock, uint32_t budgetMs, Attempt& a, SearchOutcome& out) {
  const uint32_t t0 = clock();
  std::unique_ptr<Connection> c;
  const uint32_t connectMs = cfg.connectTimeoutMs < budgetMs ? cfg.connectTimeoutMs : budgetMs;
  Failure f = t.open(m, connectMs, c);
  if (f != Failure::None) return f;
  if (c == nullptr) return Failure::Connect;
  const std::string req = requestText(m, path, cfg.userAgent);
  if (!c->write(req.data(), req.size())) return Failure::Connect;
  HttpReader reader(cfg.bodyMax);
  char buf[1024];
  for (;;) {
    if (static_cast<uint32_t>(clock() - t0) >= budgetMs) return Failure::Timeout;
    const int n = c->read(buf, sizeof(buf));
    ReadState s;
    if (n > 0) {
      s = reader.feed(buf, static_cast<size_t>(n));
    } else if (n == 0) {
      s = reader.finish();
    } else if (n == Connection::kReadWait) {
      continue;
    } else {
      return reader.status() != 0 ? Failure::BadResponse : Failure::Connect;
    }
    a.httpStatus = reader.status();
    a.bytes = static_cast<uint32_t>(reader.body().size());
    if (s == ReadState::TooLarge) return Failure::TooLarge;
    if (s == ReadState::Malformed) return Failure::BadResponse;
    if (s == ReadState::Complete) break;
  }
  c.reset();  // close before parsing: the TLS buffers go back first
  if (reader.status() != 200) return Failure::HttpStatus;
  const ParseStatus p = parseResults(reader.body(), out.results, &out.stats);
  out.bodyBytes = static_cast<uint32_t>(reader.body().size());
  return p == ParseStatus::Ok ? Failure::None : Failure::BadResponse;
}

}  // namespace

SearchOutcome runSearch(Transport& t, const Query& q, const ClientConfig& cfg, const std::function<uint32_t()>& clock) {
  SearchOutcome out;
  const uint32_t t0 = clock();
  const Failure pre = t.prepare();
  if (pre != Failure::None) {
    out.failure = pre;
    out.elapsedMs = clock() - t0;
    return out;
  }
  const std::string path = upstreamPath(q);
  Failure worst = Failure::None;
  for (size_t i = 0; i < cfg.mirrorCount && out.attemptCount < kMaxAttempts; ++i) {
    const uint32_t used = clock() - t0;
    if (used + cfg.minAttemptMs > cfg.totalMs) {
      if (rank(Failure::Timeout) > rank(worst)) worst = Failure::Timeout;
      break;
    }
    const uint32_t left = cfg.totalMs - used;
    const uint32_t budget = cfg.attemptMs < left ? cfg.attemptMs : left;
    Attempt& a = out.attempts[out.attemptCount++];
    a.mirror = cfg.mirrors[i].label;
    const uint32_t ta = clock();
    const Failure f = attempt(t, cfg.mirrors[i], path, cfg, clock, budget, a, out);
    a.failure = f;
    a.ms = clock() - ta;
    if (f == Failure::None) {
      out.mirror = cfg.mirrors[i].label;
      out.failure = Failure::None;
      out.elapsedMs = clock() - t0;
      return out;
    }
    out.results.clear();
    if (rank(f) > rank(worst)) worst = f;
  }
  out.failure = worst == Failure::None ? Failure::Connect : worst;
  out.elapsedMs = clock() - t0;
  return out;
}

}  // namespace voxone::search
