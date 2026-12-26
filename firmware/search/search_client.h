// Station search (M4d): one directory query over the fixed mirror list. Pure C++ (host-tested
// with fake transports); the device transport is search/search_esp (esp-tls, CA-verified HTTPS),
// the host test server's is plain TCP to a local test upstream (test/support only).
//
// - Mirrors: kMirrors, in order. Every attempt is a complete, independent request; any failure
//   (connection, TLS, timeout, HTTP status != 200, size, bad JSON) moves to the next mirror.
//   Nothing from the client or from a result chooses a host: the request path is
//   search::upstreamPath(query) and the Host / SNI / certificate name is the mirror's name.
// - Limits (ClientConfig): connect + TLS handshake, per-attempt and total deadlines, response size
//   (bodyMax, decoded), head (search::kHeadMax). A response over the limit is dropped, not cut.
// - Outcome: the results of the first good answer (an empty list is a good answer), else the
//   most telling failure of all attempts: tls > time_unavailable > no_memory > too_large >
//   bad_response > timeout > unavailable.
// - Certificate dates: mbedTLS of this SDK is built without MBEDTLS_HAVE_TIME_DATE (no date
//   check of its own); the transport checks every certificate of the verified chain with
//   certValidity() against the SNTP clock and refuses to run without a plausible clock.
#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "search/results.h"
#include "search/search_query.h"

namespace voxone::search {

struct Mirror {
  const char* name;     // DNS name: Host header, SNI and the certificate name
  uint16_t port;
  const char* label;    // short id for logs and the API ("de1")
  const char* connect;  // nullptr = name; bench override only: address to connect to
};

// Radio Browser API servers with valid TLS (measured 2026-12-26: Let's Encrypt chain to ISRG
// Root X1; nl1 / fr1 had no TLS and are not used).
constexpr Mirror kMirrors[] = {
    {"de1.api.radio-browser.info", 443, "de1", nullptr},
    {"fi1.api.radio-browser.info", 443, "fi1", nullptr},
    {"at1.api.radio-browser.info", 443, "at1", nullptr},
};
constexpr size_t kMirrorCount = sizeof(kMirrors) / sizeof(kMirrors[0]);
constexpr size_t kMaxAttempts = 4;

enum class Failure : uint8_t {
  None,
  Dns,              // name not resolved
  Connect,          // refused / unreachable
  Timeout,          // connect, handshake or response over its deadline
  Tls,              // handshake failed, untrusted chain, name mismatch, certificate date
  TimeUnavailable,  // no plausible clock: certificates cannot be checked (function blocked)
  NoMemory,         // not enough heap for TLS / the response
  HttpStatus,       // status other than 200
  TooLarge,         // response over the limit
  BadResponse,      // HTTP framing or JSON
};
const char* failureId(Failure f);

class Connection {
 public:
  virtual ~Connection() = default;
  virtual bool write(const char* data, size_t len) = 0;
  // > 0 bytes, 0 = peer closed, kReadWait = nothing within the transport's poll slice,
  // kReadError = connection error (TLS alert, reset).
  virtual int read(char* buf, size_t len) = 0;
  static constexpr int kReadWait = -2;
  static constexpr int kReadError = -1;
};

class Transport {
 public:
  virtual ~Transport() = default;
  // Before the first attempt (clock, heap). None = go.
  virtual Failure prepare() { return Failure::None; }
  // Connects and (device) completes the verified TLS handshake within timeoutMs.
  virtual Failure open(const Mirror& m, uint32_t timeoutMs, std::unique_ptr<Connection>& out) = 0;
};

struct ClientConfig {
  const Mirror* mirrors = kMirrors;
  size_t mirrorCount = kMirrorCount;
  uint32_t connectTimeoutMs = 4000;  // TCP + TLS handshake
  uint32_t attemptMs = 6000;         // one mirror, request to complete response
  uint32_t totalMs = 12000;          // all mirrors
  uint32_t minAttemptMs = 1000;      // no new attempt with less time left
  size_t bodyMax = 64 * 1024;
  std::string userAgent = "VoxOne";
};

struct Attempt {
  const char* mirror = nullptr;
  Failure failure = Failure::None;
  int httpStatus = 0;
  uint32_t ms = 0;
  uint32_t bytes = 0;  // body bytes received
};

struct SearchOutcome {
  Failure failure = Failure::None;
  std::vector<Result> results;
  ParseStats stats;
  Attempt attempts[kMaxAttempts];
  size_t attemptCount = 0;
  const char* mirror = nullptr;  // mirror that answered
  uint32_t elapsedMs = 0;
  uint32_t bodyBytes = 0;
};

SearchOutcome runSearch(Transport& t, const Query& q, const ClientConfig& cfg, const std::function<uint32_t()>& clock);

// Console / log line of a finished search: ids, timings, sizes and counters only - never the
// query text, result names or URLs. Each line stays below the 255-character console limit (worst
// case pinned by test_search). "SEARCH done id=7 result=ok mirror=de1 ms=412 attempts=de1:ok:412
// bytes=26510" and "SEARCH parse id=7 records=20 kept=18 broken=1 invalid=0 local=1 duplicate=0
// overflow=0".
std::string summaryLine(uint32_t id, const SearchOutcome& o);
std::string parseLine(uint32_t id, const SearchOutcome& o);

// The exact request bytes (tests check them).
std::string requestText(const Mirror& m, const std::string& path, const std::string& userAgent);

// Certificate validity against the clock (UTC). Dates as in X.509 (mbedtls_x509_time fields).
struct CertTime {
  int year = 0, mon = 0, day = 0, hour = 0, min = 0, sec = 0;
};
enum class CertValidity : uint8_t { Valid, NotYetValid, Expired, BadDate, NoClock };
const char* certValidityId(CertValidity v);
constexpr int64_t kMinPlausibleEpoch = 1796083200;  // 2026-12-01T00:00:00Z: earlier = clock not set
int64_t certEpoch(const CertTime& t);               // -1 for an invalid date
CertValidity certValidity(const CertTime& from, const CertTime& to, int64_t nowEpoch);

}  // namespace voxone::search
