#include "net/tls_policy.h"

namespace voxone::net {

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

const char* tlsFailureId(TlsFailure f) {
  switch (f) {
    case TlsFailure::None:
      return "none";
    case TlsFailure::TimeUnavailable:
      return "time_unavailable";
    case TlsFailure::Untrusted:
      return "cert_untrusted";
    case TlsFailure::NameMismatch:
      return "cert_name_mismatch";
    case TlsFailure::Expired:
      return "cert_expired";
    case TlsFailure::NotYetValid:
      return "cert_not_yet_valid";
    case TlsFailure::BadDate:
      return "cert_bad_date";
    case TlsFailure::Handshake:
      return "handshake";
    case TlsFailure::NoMemory:
      return "no_memory";
  }
  return "unknown";
}

bool tlsCertificateFailure(TlsFailure f) {
  switch (f) {
    case TlsFailure::Untrusted:
    case TlsFailure::NameMismatch:
    case TlsFailure::Expired:
    case TlsFailure::NotYetValid:
    case TlsFailure::BadDate:
      return true;
    default:
      return false;
  }
}

TlsFailure classifyTls(uint32_t flags, CertValidity worstDate, int lastError) {
  switch (worstDate) {
    case CertValidity::Expired:
      return TlsFailure::Expired;
    case CertValidity::NotYetValid:
      return TlsFailure::NotYetValid;
    case CertValidity::BadDate:
      return TlsFailure::BadDate;
    case CertValidity::NoClock:
      return TlsFailure::TimeUnavailable;
    case CertValidity::Valid:
      break;
  }
  if ((flags & kBadCertCnMismatch) != 0) return TlsFailure::NameMismatch;
  if ((flags & kBadCertExpired) != 0) return TlsFailure::Expired;
  if ((flags & kBadCertFuture) != 0) return TlsFailure::NotYetValid;
  if (flags != 0 || lastError == kErrX509CertVerifyFailed) return TlsFailure::Untrusted;
  if (lastError == kErrSslAllocFailed || lastError == kErrX509AllocFailed) return TlsFailure::NoMemory;
  if (lastError == 0 || lastError == -1) return TlsFailure::None;  // DNS / TCP (or a socket timeout)
  return TlsFailure::Handshake;
}

}  // namespace voxone::net
