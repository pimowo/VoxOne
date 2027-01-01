// Host tests of the shared TLS policy (net/tls_policy, VOX-GEN2-27): refusal classes of a verified
// handshake (self-signed / unknown CA, wrong CN/SAN, expired, not yet valid, bad dates, no clock,
// handshake and memory failures, failures below TLS), their ids and the clock rule. The verify
// flags are the mbedTLS MBEDTLS_X509_BADCERT_* values (static_asserted in audio/audio_tls_esp.cpp).
#include <unity.h>

#include <cstring>

#include "net/tls_policy.h"

using namespace voxone::net;

void setUp() {}
void tearDown() {}

namespace {

constexpr int64_t kNow = 1798761600;  // 2027-01-01T00:00:00Z
const CertTime kFrom{2026, 10, 1, 0, 0, 0};
const CertTime kTo{2027, 3, 1, 0, 0, 0};

const char* id(uint32_t flags, CertValidity worst, int err) { return tlsFailureId(classifyTls(flags, worst, err)); }

}  // namespace

void test_ids_are_stable_and_distinct() {
  const TlsFailure all[] = {TlsFailure::None,       TlsFailure::TimeUnavailable, TlsFailure::Untrusted,
                            TlsFailure::NameMismatch, TlsFailure::Expired,       TlsFailure::NotYetValid,
                            TlsFailure::BadDate,    TlsFailure::Handshake,       TlsFailure::NoMemory};
  const char* want[] = {"none",          "time_unavailable",   "cert_untrusted", "cert_name_mismatch", "cert_expired",
                        "cert_not_yet_valid", "cert_bad_date", "handshake",      "no_memory"};
  for (size_t i = 0; i < sizeof(all) / sizeof(all[0]); ++i) {
    TEST_ASSERT_EQUAL_STRING(want[i], tlsFailureId(all[i]));
    for (size_t j = 0; j < i; ++j) TEST_ASSERT_FALSE(std::strcmp(tlsFailureId(all[i]), tlsFailureId(all[j])) == 0);
  }
}

void test_certificate_failures_are_the_five_verdicts() {
  TEST_ASSERT_TRUE(tlsCertificateFailure(TlsFailure::Untrusted));
  TEST_ASSERT_TRUE(tlsCertificateFailure(TlsFailure::NameMismatch));
  TEST_ASSERT_TRUE(tlsCertificateFailure(TlsFailure::Expired));
  TEST_ASSERT_TRUE(tlsCertificateFailure(TlsFailure::NotYetValid));
  TEST_ASSERT_TRUE(tlsCertificateFailure(TlsFailure::BadDate));
  TEST_ASSERT_FALSE(tlsCertificateFailure(TlsFailure::None));
  TEST_ASSERT_FALSE(tlsCertificateFailure(TlsFailure::TimeUnavailable));
  TEST_ASSERT_FALSE(tlsCertificateFailure(TlsFailure::Handshake));
  TEST_ASSERT_FALSE(tlsCertificateFailure(TlsFailure::NoMemory));
}

void test_valid_chain_is_no_failure() {
  TEST_ASSERT_EQUAL(CertValidity::Valid, certValidity(kFrom, kTo, kNow));
  TEST_ASSERT_EQUAL_STRING("none", id(0, CertValidity::Valid, 0));
}

void test_self_signed_and_unknown_ca_are_untrusted() {
  // Self-signed / unknown root: the bundle callback leaves NOT_TRUSTED; mbedTLS fails the handshake.
  TEST_ASSERT_EQUAL_STRING("cert_untrusted", id(kBadCertNotTrusted, CertValidity::Valid, kErrX509CertVerifyFailed));
  // Other verify flags (bad signature, key usage, ...) are untrusted as well.
  TEST_ASSERT_EQUAL_STRING("cert_untrusted", id(0x10000, CertValidity::Valid, kErrX509CertVerifyFailed));
  // Verify failure without a recorded flag still is a refusal, never a plain connect failure.
  TEST_ASSERT_EQUAL_STRING("cert_untrusted", id(0, CertValidity::Valid, kErrX509CertVerifyFailed));
}

void test_wrong_host_is_name_mismatch_before_trust() {
  TEST_ASSERT_EQUAL_STRING("cert_name_mismatch", id(kBadCertCnMismatch, CertValidity::Valid, kErrX509CertVerifyFailed));
  // Self-signed for another name: the name is the more telling cause.
  TEST_ASSERT_EQUAL_STRING("cert_name_mismatch",
                           id(kBadCertCnMismatch | kBadCertNotTrusted, CertValidity::Valid, kErrX509CertVerifyFailed));
}

void test_dates_come_first() {
  const CertTime old{2025, 1, 1, 0, 0, 0};
  const CertTime oldEnd{2026, 1, 1, 0, 0, 0};
  TEST_ASSERT_EQUAL(CertValidity::Expired, certValidity(old, oldEnd, kNow));
  TEST_ASSERT_EQUAL_STRING("cert_expired",
                           id(kBadCertExpired | kBadCertCnMismatch, CertValidity::Expired, kErrX509CertVerifyFailed));
  const CertTime future{2027, 6, 1, 0, 0, 0};
  const CertTime futureEnd{2028, 6, 1, 0, 0, 0};
  TEST_ASSERT_EQUAL(CertValidity::NotYetValid, certValidity(future, futureEnd, kNow));
  TEST_ASSERT_EQUAL_STRING("cert_not_yet_valid", id(kBadCertFuture, CertValidity::NotYetValid, kErrX509CertVerifyFailed));
  TEST_ASSERT_EQUAL(CertValidity::BadDate, certValidity(kTo, kFrom, kNow));
  TEST_ASSERT_EQUAL_STRING("cert_bad_date", id(kBadCertExpired, CertValidity::BadDate, kErrX509CertVerifyFailed));
  // Only the flag (e.g. set by mbedTLS itself): still the date class.
  TEST_ASSERT_EQUAL_STRING("cert_expired", id(kBadCertExpired, CertValidity::Valid, kErrX509CertVerifyFailed));
  TEST_ASSERT_EQUAL_STRING("cert_not_yet_valid", id(kBadCertFuture, CertValidity::Valid, kErrX509CertVerifyFailed));
}

void test_no_clock_is_time_unavailable() {
  TEST_ASSERT_FALSE(clockPlausible(0));
  TEST_ASSERT_FALSE(clockPlausible(kMinPlausibleEpoch - 1));
  TEST_ASSERT_TRUE(clockPlausible(kMinPlausibleEpoch));
  TEST_ASSERT_TRUE(clockPlausible(kNow));
  TEST_ASSERT_EQUAL(CertValidity::NoClock, certValidity(kFrom, kTo, 86400));
  TEST_ASSERT_EQUAL_STRING("time_unavailable", id(kBadCertExpired, CertValidity::NoClock, kErrX509CertVerifyFailed));
}

void test_memory_handshake_and_below_tls() {
  TEST_ASSERT_EQUAL_STRING("no_memory", id(0, CertValidity::Valid, kErrSslAllocFailed));
  TEST_ASSERT_EQUAL_STRING("no_memory", id(0, CertValidity::Valid, kErrX509AllocFailed));
  TEST_ASSERT_EQUAL_STRING("handshake", id(0, CertValidity::Valid, -0x7780));  // fatal alert received
  TEST_ASSERT_EQUAL_STRING("handshake", id(0, CertValidity::Valid, -0x7200));  // invalid record
  // DNS failure (no code) and socket / TCP errors (-1) are below TLS: a plain connect failure.
  TEST_ASSERT_EQUAL_STRING("none", id(0, CertValidity::Valid, 0));
  TEST_ASSERT_EQUAL_STRING("none", id(0, CertValidity::Valid, -1));
  // A certificate verdict wins over the transport code.
  TEST_ASSERT_EQUAL_STRING("cert_untrusted", id(kBadCertNotTrusted, CertValidity::Valid, -1));
}

int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(test_ids_are_stable_and_distinct);
  RUN_TEST(test_certificate_failures_are_the_five_verdicts);
  RUN_TEST(test_valid_chain_is_no_failure);
  RUN_TEST(test_self_signed_and_unknown_ca_are_untrusted);
  RUN_TEST(test_wrong_host_is_name_mismatch_before_trust);
  RUN_TEST(test_dates_come_first);
  RUN_TEST(test_no_clock_is_time_unavailable);
  RUN_TEST(test_memory_handshake_and_below_tls);
  return UNITY_END();
}
