// No Audio.h here: the library declares the P14 hooks weak, a definition after that declaration
// would be weak too (see bt_rx_esp.cpp). The signatures below match Audio.h of P14.
#include "audio/audio_tls_esp.h"

#include <Arduino.h>
#include <esp_crt_bundle.h>
#include <esp_heap_caps.h>
#include <freertos/FreeRTOS.h>
#include <mbedtls/ssl.h>
#include <mbedtls/x509.h>
#include <mbedtls/x509_crt.h>

#include <atomic>
#include <cstdio>
#include <ctime>

namespace voxone::audio::tls {
namespace {

static_assert(net::kBadCertExpired == MBEDTLS_X509_BADCERT_EXPIRED);
static_assert(net::kBadCertCnMismatch == MBEDTLS_X509_BADCERT_CN_MISMATCH);
static_assert(net::kBadCertNotTrusted == MBEDTLS_X509_BADCERT_NOT_TRUSTED);
static_assert(net::kBadCertFuture == MBEDTLS_X509_BADCERT_FUTURE);
static_assert(net::kErrSslAllocFailed == MBEDTLS_ERR_SSL_ALLOC_FAILED);
static_assert(net::kErrX509AllocFailed == MBEDTLS_ERR_X509_ALLOC_FAILED);
static_assert(net::kErrX509CertVerifyFailed == MBEDTLS_ERR_X509_CERT_VERIFY_FAILED);
static_assert(sizeof(Figures::byFailure) / sizeof(uint32_t) == static_cast<size_t>(net::TlsFailure::NoMemory) + 1);

using VerifyFn = int (*)(void*, mbedtls_x509_crt*, int, uint32_t*);

// One handshake at a time: the library has one secure client and connects from the audio control
// task only. These fields belong to the handshake in progress (written by that task).
struct Handshake {
  VerifyFn bundleVerify = nullptr;  // the ESP-IDF bundle callback installed by esp_crt_bundle_attach
  void* bundleCtx = nullptr;
  int64_t now = 0;
  uint32_t flags = 0;
  net::CertValidity worst = net::CertValidity::Valid;
  uint32_t certs = 0;
  uint32_t startMs = 0;
  uint32_t heapBefore = 0;
  bool attachFailed = false;  // fail-closed refusal of audio_tls_attach
} gHs;

portMUX_TYPE gMux = portMUX_INITIALIZER_UNLOCKED;
Figures gFig;  // guarded by gMux
std::atomic<uint8_t> gHint{0};
void (*gLog)(const char*) = nullptr;

net::CertTime certTime(const mbedtls_x509_time& t) { return {t.year, t.mon, t.day, t.hour, t.min, t.sec}; }

// mbedTLS calls this for every certificate of the chain it built (top first, leaf last). The
// bundle's callback decides the trust of the top certificate; the dates are checked here after it
// (it only accepts a chain whose sole problem is "not trusted", so it must see the flags first).
int verify(void* /*ctx*/, mbedtls_x509_crt* crt, int depth, uint32_t* flags) {
  const int r = gHs.bundleVerify(gHs.bundleCtx, crt, depth, flags);
  const net::CertValidity v = net::certValidity(certTime(crt->valid_from), certTime(crt->valid_to), gHs.now);
  if (v != net::CertValidity::Valid) {
    if (gHs.worst == net::CertValidity::Valid) gHs.worst = v;
    *flags |= v == net::CertValidity::NotYetValid ? MBEDTLS_X509_BADCERT_FUTURE : MBEDTLS_X509_BADCERT_EXPIRED;
  }
  gHs.flags |= *flags;
  ++gHs.certs;
  return r;
}

uint32_t internalFree() { return heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT); }

}  // namespace

void setLog(void (*log)(const char* line)) { gLog = log; }
void clearHint() { gHint.store(0); }
net::TlsFailure hint() { return static_cast<net::TlsFailure>(gHint.load()); }

Figures figures() {
  portENTER_CRITICAL(&gMux);
  const Figures f = gFig;
  portEXIT_CRITICAL(&gMux);
  return f;
}

}  // namespace voxone::audio::tls

using voxone::audio::tls::gHs;

// P14 hook: before every TLS connect of the library (audio control task).
bool audio_tls_connect_allowed(const char* /*host*/) {
  gHs = {};
  gHs.startMs = millis();
  gHs.heapBefore = voxone::audio::tls::internalFree();
  gHs.now = static_cast<int64_t>(std::time(nullptr));
  return voxone::net::clockPlausible(gHs.now);
}

// P14 hook: CA store of one handshake (called by start_ssl_client after the config defaults).
int audio_tls_attach(void* conf) {
  auto* c = static_cast<mbedtls_ssl_config*>(conf);
  const esp_err_t r = esp_crt_bundle_attach(conf);
  if (r != ESP_OK) {
    gHs.attachFailed = true;
    return r;
  }
  gHs.bundleVerify = c->MBEDTLS_PRIVATE(f_vrfy);
  gHs.bundleCtx = c->MBEDTLS_PRIVATE(p_vrfy);
  // Fail closed: no bundle callback, or a config that would not require the verification.
  if (gHs.bundleVerify == nullptr || c->MBEDTLS_PRIVATE(authmode) != MBEDTLS_SSL_VERIFY_REQUIRED) {
    gHs.attachFailed = true;
    return ESP_FAIL;
  }
  mbedtls_ssl_conf_verify(c, voxone::audio::tls::verify, nullptr);
  return ESP_OK;
}

// P14 hook: after every TLS connect (ok, or lastError = mbedTLS / socket code).
void audio_tls_connect_done(const char* /*host*/, bool ok, int lastError) {
  namespace net = voxone::net;
  using voxone::audio::tls::gFig;
  using voxone::audio::tls::gMux;
  const uint32_t ms = millis() - gHs.startMs;
  const uint32_t after = voxone::audio::tls::internalFree();
  net::TlsFailure why = net::TlsFailure::None;
  const char* result = "ok";
  if (!ok) {
    why = !net::clockPlausible(gHs.now) ? net::TlsFailure::TimeUnavailable
          : gHs.attachFailed             ? net::TlsFailure::Handshake
                                         : net::classifyTls(gHs.flags, gHs.worst, lastError);
    const bool policy = why == net::TlsFailure::TimeUnavailable || net::tlsCertificateFailure(why);
    result = policy ? "refused" : "failed";
    if (why != net::TlsFailure::None) voxone::audio::tls::gHint.store(static_cast<uint8_t>(why));
  }
  portENTER_CRITICAL(&gMux);
  ++gFig.attempts;
  if (ok) {
    ++gFig.ok;
    gFig.handshakeMsLast = ms;
    if (ms > gFig.handshakeMsMax) gFig.handshakeMsMax = ms;
    const uint32_t held = gHs.heapBefore > after ? gHs.heapBefore - after : 0;
    if (held > gFig.sessionHeapMax) gFig.sessionHeapMax = held;
    if (gFig.heapFreeMin == 0 || after < gFig.heapFreeMin) gFig.heapFreeMin = after;
  } else if (result[0] == 'r') {
    ++gFig.refused;
  } else {
    ++gFig.failed;
  }
  ++gFig.byFailure[static_cast<size_t>(why)];
  gFig.certsChecked += gHs.certs;
  if (!ok) gFig.last = why;
  portEXIT_CRITICAL(&gMux);
  if (voxone::audio::tls::gLog != nullptr) {
    char line[160];
    std::snprintf(line, sizeof(line), "AUDIOTLS connect result=%s reason=%s code=%d certs=%lu ms=%lu heap_free=%lu",
                  result, net::tlsFailureId(why), ok ? 0 : lastError, static_cast<unsigned long>(gHs.certs),
                  static_cast<unsigned long>(ms), static_cast<unsigned long>(after));
    voxone::audio::tls::gLog(line);
  }
}
