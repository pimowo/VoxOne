// TLS policy shared by every verified HTTPS client of the firmware (VOX-GEN2-27). Pure C++,
// host-tested (test/test_tls); the device glue is search/search_esp (directory, own ISRG anchors)
// and audio/audio_tls_esp (audio library, ESP32-audioI2S P14: ESP-IDF CA bundle).
//
// - Certificate dates: mbedTLS of this SDK is built without MBEDTLS_HAVE_TIME_DATE and checks no
//   dates; every client checks each certificate it verifies with certValidity() against the clock.
// - No plausible clock (before SNTP and not carried by the RTC) = no TLS connection at all
//   (time_unavailable), never a connection without the date check.
// - Refusal classes (tlsFailureId): one id per cause, no host, URL or certificate content.
#pragma once

#include <cstddef>
#include <cstdint>

namespace voxone::net {

// Certificate validity against the clock (UTC). Dates as in X.509 (mbedtls_x509_time fields).
struct CertTime {
  int year = 0, mon = 0, day = 0, hour = 0, min = 0, sec = 0;
};
enum class CertValidity : uint8_t { Valid, NotYetValid, Expired, BadDate, NoClock };
const char* certValidityId(CertValidity v);
constexpr int64_t kMinPlausibleEpoch = 1796083200;  // 2026-12-01T00:00:00Z: earlier = clock not set
int64_t certEpoch(const CertTime& t);               // -1 for an invalid date
CertValidity certValidity(const CertTime& from, const CertTime& to, int64_t nowEpoch);
inline bool clockPlausible(int64_t nowEpoch) { return nowEpoch >= kMinPlausibleEpoch; }

// mbedTLS X.509 verify flags used by the classification (same values as MBEDTLS_X509_BADCERT_*;
// the device glue static_asserts them).
constexpr uint32_t kBadCertExpired = 0x01;
constexpr uint32_t kBadCertCnMismatch = 0x04;
constexpr uint32_t kBadCertNotTrusted = 0x08;
constexpr uint32_t kBadCertFuture = 0x0200;

// Why a TLS connection was refused or failed.
enum class TlsFailure : uint8_t {
  None,
  TimeUnavailable,  // no plausible clock: not attempted
  Untrusted,        // chain does not lead to a trusted CA (self-signed, unknown root, bad signature)
  NameMismatch,     // certificate CN/SAN does not match the host
  Expired,          // a certificate of the chain is past its notAfter
  NotYetValid,      // ... or before its notBefore
  BadDate,          // unreadable validity dates
  Handshake,        // TLS protocol failure (no certificate verdict: alerts, ciphers, timeout)
  NoMemory,         // not enough heap for the TLS session
};
const char* tlsFailureId(TlsFailure f);
// Certificate refusals (not transient: the same server answers the same way).
bool tlsCertificateFailure(TlsFailure f);

// Classification of one finished handshake attempt.
//   verifyFlags: OR of the flags the verify callback saw for this handshake (0 = none seen);
//   worstDate:   first non-valid date verdict of the chain (Valid = all dates fine or not checked);
//   lastError:   mbedTLS error / socket code of the failed connect (0 = none, e.g. DNS failure).
// Returns None when the failure is below TLS (DNS / TCP: lastError 0 or -1 without a verdict).
// Priority as in the search transport: dates, then the name, then trust, then memory, handshake.
TlsFailure classifyTls(uint32_t verifyFlags, CertValidity worstDate, int lastError);

// mbedTLS codes used by classifyTls (MBEDTLS_ERR_*; static_asserted in the device glue).
constexpr int kErrSslAllocFailed = -0x7F00;
constexpr int kErrX509AllocFailed = -0x2880;
constexpr int kErrX509CertVerifyFailed = -0x2700;

}  // namespace voxone::net
