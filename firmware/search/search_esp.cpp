#include "search/search_esp.h"

#include <Arduino.h>
#include <esp_heap_caps.h>
#include <esp_sntp.h>
#include <esp_tls.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <lwip/sockets.h>
#include <mbedtls/ssl.h>
#include <mbedtls/x509_crt.h>
#include <sys/time.h>

#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <memory>
#include <mutex>

#include "search/ca_roots.h"

namespace voxone::search::esp {

namespace {

SearchService* gService = nullptr;
std::string gUserAgent;
std::function<void(const char*)> gLog;
std::mutex gFigLock;
Figures gFig;
bool gClockStarted = false;
std::atomic<uint32_t> gSntpSyncs{0};  // SNTP updates of the clock (lwIP callback)

void onTimeSync(struct timeval*) { gSntpSyncs.fetch_add(1); }

#if VOXONE_BENCH_PROVISIONING
// Bench override: one mirror (connect address + name); empty = the fixed list.
std::mutex gOverrideLock;
char gOverrideConnect[24] = {};
char gOverrideName[64] = {};
#endif

void log(const char* line) {
  if (gLog) gLog(line);
}

int64_t nowEpoch() { return static_cast<int64_t>(std::time(nullptr)); }

uint32_t internalFree() { return static_cast<uint32_t>(heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT)); }
uint32_t internalLargest() {
  return static_cast<uint32_t>(heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT));
}

// The anchors as a parsed chain for our own re-verification (parsed once, kept).
mbedtls_x509_crt* anchors() {
  static mbedtls_x509_crt* ca = nullptr;
  if (ca != nullptr) return ca;
  auto* c = static_cast<mbedtls_x509_crt*>(std::calloc(1, sizeof(mbedtls_x509_crt)));
  if (c == nullptr) return nullptr;
  mbedtls_x509_crt_init(c);
  if (mbedtls_x509_crt_parse(c, reinterpret_cast<const unsigned char*>(kDirectoryRootsPem), sizeof(kDirectoryRootsPem)) != 0) {
    mbedtls_x509_crt_free(c);
    std::free(c);
    return nullptr;
  }
  ca = c;
  return ca;
}

struct DateCheck {
  int64_t now = 0;
  CertValidity worst = CertValidity::Valid;
};

// Called for every certificate of the verified chain (anchor included).
int dateCallback(void* ctx, mbedtls_x509_crt* crt, int /*depth*/, uint32_t* flags) {
  auto* d = static_cast<DateCheck*>(ctx);
  const CertTime from{crt->valid_from.year, crt->valid_from.mon, crt->valid_from.day,
                      crt->valid_from.hour, crt->valid_from.min, crt->valid_from.sec};
  const CertTime to{crt->valid_to.year, crt->valid_to.mon, crt->valid_to.day,
                    crt->valid_to.hour, crt->valid_to.min, crt->valid_to.sec};
  const CertValidity v = certValidity(from, to, d->now);
  if (v != CertValidity::Valid) {
    if (d->worst == CertValidity::Valid) d->worst = v;
    *flags |= v == CertValidity::NotYetValid ? MBEDTLS_X509_BADCERT_FUTURE : MBEDTLS_X509_BADCERT_EXPIRED;
  }
  return 0;
}

class TlsConnection final : public Connection {
 public:
  TlsConnection(esp_tls_t* tls, int fd) : tls_(tls), fd_(fd) {}
  ~TlsConnection() override { esp_tls_conn_destroy(tls_); }
  bool write(const char* data, size_t len) override {
    while (len > 0) {
      const ssize_t n = esp_tls_conn_write(tls_, data, len);
      if (n == ESP_TLS_ERR_SSL_WANT_READ || n == ESP_TLS_ERR_SSL_WANT_WRITE) continue;
      if (n <= 0) return false;
      data += n;
      len -= static_cast<size_t>(n);
    }
    return true;
  }
  int read(char* buf, size_t len) override {
    if (esp_tls_get_bytes_avail(tls_) <= 0) {  // nothing decrypted yet: wait one slice on the socket
      fd_set rd;
      FD_ZERO(&rd);
      FD_SET(fd_, &rd);
      timeval tv{0, 250 * 1000};
      const int s = lwip_select(fd_ + 1, &rd, nullptr, nullptr, &tv);
      if (s == 0) return kReadWait;
      if (s < 0) return kReadError;
    }
    const ssize_t n = esp_tls_conn_read(tls_, buf, len);
    if (n > 0) return static_cast<int>(n);
    if (n == 0 || n == MBEDTLS_ERR_SSL_PEER_CLOSE_NOTIFY) return 0;
    if (n == ESP_TLS_ERR_SSL_WANT_READ || n == ESP_TLS_ERR_SSL_WANT_WRITE) return kReadWait;
    return kReadError;
  }

 private:
  esp_tls_t* tls_;
  int fd_;
};

class TlsTransport final : public Transport {
 public:
  Failure prepare() override {
    const uint32_t t0 = millis();
    while (!clockValid()) {
      if (millis() - t0 >= kClockWaitMs) return Failure::TimeUnavailable;
      vTaskDelay(pdMS_TO_TICKS(100));
    }
    if (anchors() == nullptr) return Failure::NoMemory;
    return Failure::None;
  }

  Failure open(const Mirror& m, uint32_t timeoutMs, std::unique_ptr<Connection>& out) override {
    const uint32_t before = internalFree();
    if (before < kTlsHeapMin || internalLargest() < kTlsBlockMin) {
      note("no_memory");
      return Failure::NoMemory;
    }
    esp_tls_t* tls = esp_tls_init();
    if (tls == nullptr) return Failure::NoMemory;
    esp_tls_cfg_t cfg = {};
    cfg.cacert_buf = reinterpret_cast<const unsigned char*>(kDirectoryRootsPem);
    cfg.cacert_bytes = sizeof(kDirectoryRootsPem);
    cfg.timeout_ms = static_cast<int>(timeoutMs);
    cfg.addr_family = ESP_TLS_AF_INET;
    // Certificate name / SNI = the mirror name; the connect address differs only for the bench
    // override (an IP literal).
    const char* host = m.connect != nullptr ? m.connect : m.name;
    cfg.common_name = m.connect != nullptr ? m.name : nullptr;
    cfg.skip_common_name = false;
    const uint32_t t0 = millis();
    const int r = esp_tls_conn_new_sync(host, static_cast<int>(std::strlen(host)), m.port, &cfg, tls);
    const uint32_t handshakeMs = millis() - t0;
    if (r != 1) {
      const Failure f = r == 0 ? Failure::Timeout : classify(tls);
      esp_tls_conn_destroy(tls);
      return f;
    }
    const uint32_t after = internalFree();
    // Our own chain + date verification (see search_esp.h).
    const uint32_t v0 = millis();
    const auto* ssl = static_cast<const mbedtls_ssl_context*>(esp_tls_get_ssl_context(tls));
    const mbedtls_x509_crt* peer = ssl != nullptr ? mbedtls_ssl_get_peer_cert(ssl) : nullptr;
    DateCheck dates;
    dates.now = nowEpoch();
    uint32_t flags = 0;
    int vr = -1;
    if (peer != nullptr && ssl != nullptr && mbedtls_ssl_get_verify_result(ssl) == 0) {
      vr = mbedtls_x509_crt_verify(const_cast<mbedtls_x509_crt*>(peer), anchors(), nullptr, m.name, &flags, dateCallback,
                                   &dates);
    }
    const uint32_t verifyMs = millis() - v0;
    record(handshakeMs, verifyMs, before > after ? before - after : 0, after);
    if (vr != 0 || flags != 0) {
      note(dates.worst == CertValidity::Expired       ? "cert_expired"
           : dates.worst == CertValidity::NotYetValid ? "cert_not_yet_valid"
           : dates.worst != CertValidity::Valid       ? "cert_date"
           : (flags & MBEDTLS_X509_BADCERT_CN_MISMATCH) != 0 ? "name_mismatch"
                                                              : "untrusted");
      esp_tls_conn_destroy(tls);
      return Failure::Tls;
    }
    int fd = -1;
    if (esp_tls_get_conn_sockfd(tls, &fd) != ESP_OK || fd < 0) {
      esp_tls_conn_destroy(tls);
      return Failure::Connect;
    }
    // Bound a stalled TLS record read (select() covers the wait for the first byte).
    timeval tv{1, 500 * 1000};
    lwip_setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
    out.reset(new TlsConnection(tls, fd));
    return Failure::None;
  }

 private:
  static void note(const char* why) {
    std::lock_guard<std::mutex> g(gFigLock);
    gFig.lastTls = why;
  }

  static void record(uint32_t handshakeMs, uint32_t verifyMs, uint32_t heapUsed, uint32_t heapAfter) {
    std::lock_guard<std::mutex> g(gFigLock);
    if (handshakeMs > gFig.handshakeMsMax) gFig.handshakeMsMax = handshakeMs;
    if (verifyMs > gFig.verifyMsMax) gFig.verifyMsMax = verifyMs;
    if (heapUsed > gFig.tlsHeapMax) gFig.tlsHeapMax = heapUsed;
    if (gFig.heapFreeMin == 0 || heapAfter < gFig.heapFreeMin) gFig.heapFreeMin = heapAfter;
  }

  // esp-tls error -> search failure. Certificate problems (untrusted chain, name) are TLS.
  static Failure classify(esp_tls_t* tls) {
    esp_tls_error_handle_t h = nullptr;
    if (esp_tls_get_error_handle(tls, &h) != ESP_OK || h == nullptr) return Failure::Tls;
    int code = 0;
    int flags = 0;
    const esp_err_t e = esp_tls_get_and_clear_last_error(h, &code, &flags);
    switch (e) {
      case ESP_ERR_ESP_TLS_CANNOT_RESOLVE_HOSTNAME:
        return Failure::Dns;
      case ESP_ERR_ESP_TLS_CANNOT_CREATE_SOCKET:
      case ESP_ERR_ESP_TLS_FAILED_CONNECT_TO_HOST:
      case ESP_ERR_ESP_TLS_TCP_CLOSED_FIN:
        return Failure::Connect;
      case ESP_ERR_ESP_TLS_CONNECTION_TIMEOUT:
        return Failure::Timeout;
      default:
        break;
    }
    if (code == MBEDTLS_ERR_SSL_ALLOC_FAILED) {
      note("no_memory");
      return Failure::NoMemory;
    }
    if (code == MBEDTLS_ERR_SSL_TIMEOUT) return Failure::Timeout;
    // esp-tls does not always pass the verification flags on: read them from the context (still
    // open here). 0xFFFFFFFF = the peer certificate was never verified.
    const auto* ssl = static_cast<const mbedtls_ssl_context*>(esp_tls_get_ssl_context(tls));
    const uint32_t vr = ssl != nullptr ? mbedtls_ssl_get_verify_result(ssl) : 0xFFFFFFFFu;
    if (vr != 0xFFFFFFFFu) flags |= static_cast<int>(vr);
    note((flags & MBEDTLS_X509_BADCERT_CN_MISMATCH) != 0 ? "name_mismatch"
         : (flags & MBEDTLS_X509_BADCERT_NOT_TRUSTED) != 0 ? "untrusted"
         : flags != 0                                     ? "cert_flags"
                                                          : "handshake");
    return Failure::Tls;
  }
};

void workerTask(void*) {
  TlsTransport transport;
  ClientConfig cfg;
  cfg.userAgent = gUserAgent;
  uint32_t id = 0;
  Query q;
  while (gService != nullptr && gService->takeJob(id, q)) {
    ClientConfig c = cfg;
#if VOXONE_BENCH_PROVISIONING
    Mirror override{};  // must outlive runSearch() below: c.mirrors points at it
    static char name[sizeof(gOverrideName)];
    static char connect[sizeof(gOverrideConnect)];
    {
      std::lock_guard<std::mutex> g(gOverrideLock);
      std::memcpy(name, gOverrideName, sizeof(name));
      std::memcpy(connect, gOverrideConnect, sizeof(connect));
    }
    if (connect[0] != '\0') {
      char* colon = std::strchr(connect, ':');
      override.port = colon != nullptr ? static_cast<uint16_t>(std::atoi(colon + 1)) : 443;
      if (colon != nullptr) *colon = '\0';
      override.name = name;
      override.label = "bench";
      override.connect = connect;
      c.mirrors = &override;
      c.mirrorCount = 1;
    }
#endif
    const uint32_t heapBefore = internalFree();
    SearchOutcome o = runSearch(transport, q, c, [] { return static_cast<uint32_t>(millis()); });
    const uint32_t stackFree = uxTaskGetStackHighWaterMark(nullptr);
    Figures f;
    {
      std::lock_guard<std::mutex> g(gFigLock);
      ++gFig.searches;
      if (gFig.stackFreeMin == 0 || stackFree < gFig.stackFreeMin) gFig.stackFreeMin = stackFree;
      f = gFig;
    }
    // Two lines: the console prints at most 255 characters per line (app printLine).
    log(summaryLine(id, o).c_str());
    log(parseLine(id, o).c_str());
    char cost[240];  // worst case ~225 characters, below the 255 console limit
    std::snprintf(cost, sizeof(cost),
                  "SEARCH cost id=%lu override=%d stack=%lu stack_free=%lu heap_before=%lu heap_free_min=%lu "
                  "tls_heap_max=%lu handshake_ms_max=%lu verify_ms_max=%lu tls_last=%s",
                  static_cast<unsigned long>(id), c.mirrors != kMirrors ? 1 : 0, static_cast<unsigned long>(kStackBytes),
                  static_cast<unsigned long>(stackFree), static_cast<unsigned long>(heapBefore),
                  static_cast<unsigned long>(f.heapFreeMin), static_cast<unsigned long>(f.tlsHeapMax),
                  static_cast<unsigned long>(f.handshakeMsMax), static_cast<unsigned long>(f.verifyMsMax), f.lastTls);
    log(cost);
    gService->finish(id, std::move(o), millis());
  }
  vTaskDelete(nullptr);
}

}  // namespace

void begin(SearchService& service, std::string userAgent, std::function<void(const char*)> logFn) {
  gService = &service;
  gUserAgent = std::move(userAgent);
  gLog = std::move(logFn);
}

bool wakeWorker() {
  TaskHandle_t h = nullptr;
  if (internalLargest() < kStackBytes + 1024) return false;
  return xTaskCreatePinnedToCore(workerTask, "search", kStackBytes, nullptr, 1, &h, 1) == pdPASS;
}

void startClock() {
  if (gClockStarted) return;
  gClockStarted = true;
  sntp_set_time_sync_notification_cb(onTimeSync);
  configTime(0, 0, "pool.ntp.org", "time.cloudflare.com", "time.google.com");
  log("TIME sntp=started servers=3");
}

bool clockValid() { return nowEpoch() >= kMinPlausibleEpoch; }

uint32_t sntpSyncs() { return gSntpSyncs.load(); }

Figures figures() {
  std::lock_guard<std::mutex> g(gFigLock);
  return gFig;
}

#if VOXONE_BENCH_PROVISIONING
bool benchCommand(const char* line, size_t len) {
  while (len > 0 && (line[len - 1] == '\r' || line[len - 1] == ' ')) --len;
  if (len < 10 || std::memcmp(line, "VXSEARCH1 ", 10) != 0) return false;
  const std::string cmd(line + 10, len - 10);
  char out[200];
  if (cmd == "status") {
    const Figures f = figures();
    const ServiceStats s = gService != nullptr ? gService->stats() : ServiceStats{};
    std::snprintf(out, sizeof(out),
                  "SEARCHSTAT clock=%s sntp=%lu epoch=%lld searches=%lu started=%lu done=%lu failed=%lu busy=%lu expired=%lu "
                  "max_ms=%lu stack_free_min=%lu tls_heap_max=%lu handshake_ms_max=%lu",
                  clockValid() ? "valid" : "unset", static_cast<unsigned long>(sntpSyncs()),
                  static_cast<long long>(nowEpoch()),
                  static_cast<unsigned long>(f.searches), static_cast<unsigned long>(s.started),
                  static_cast<unsigned long>(s.done), static_cast<unsigned long>(s.failed),
                  static_cast<unsigned long>(s.busy), static_cast<unsigned long>(s.expired),
                  static_cast<unsigned long>(s.maxMs), static_cast<unsigned long>(f.stackFreeMin),
                  static_cast<unsigned long>(f.tlsHeapMax), static_cast<unsigned long>(f.handshakeMsMax));
    log(out);
    return true;
  }
  if (cmd == "mirror default") {
    std::lock_guard<std::mutex> g(gOverrideLock);
    gOverrideConnect[0] = '\0';
    gOverrideName[0] = '\0';
    log("SEARCH bench mirror=default");
    return true;
  }
  if (cmd.rfind("mirror ", 0) == 0) {
    const std::string rest = cmd.substr(7);
    const size_t sp = rest.find(' ');
    const std::string addr = rest.substr(0, sp);
    const std::string name = sp == std::string::npos ? std::string() : rest.substr(sp + 1);
    bool ok = !addr.empty() && addr.size() < sizeof(gOverrideConnect) && !name.empty() &&
              name.size() < sizeof(gOverrideName) && addr.find(':') != std::string::npos;
    for (char c : addr) ok = ok && ((c >= '0' && c <= '9') || c == '.' || c == ':');
    for (char c : name) ok = ok && ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '.' || c == '-');
    if (!ok) {
      log("SEARCH bench result=error code=bad_format");
      return true;
    }
    std::lock_guard<std::mutex> g(gOverrideLock);
    std::snprintf(gOverrideConnect, sizeof(gOverrideConnect), "%s", addr.c_str());
    std::snprintf(gOverrideName, sizeof(gOverrideName), "%s", name.c_str());
    log("SEARCH bench mirror=override");
    return true;
  }
  if (cmd == "clock sync") {
    gClockStarted = false;
    startClock();
    return true;
  }
  if (cmd.rfind("clock ", 0) == 0) {
    const long long epoch = std::atoll(cmd.c_str() + 6);
    if (epoch <= 0) {
      log("SEARCH bench result=error code=bad_format");
      return true;
    }
    timeval tv{static_cast<time_t>(epoch), 0};
    settimeofday(&tv, nullptr);
    std::snprintf(out, sizeof(out), "SEARCH bench clock=%lld", epoch);
    log(out);
    return true;
  }
  log("SEARCH bench result=error code=bad_format");
  return true;
}
#endif

}  // namespace voxone::search::esp
