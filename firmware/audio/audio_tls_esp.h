// TLS policy of the audio library on the device (VOX-GEN2-27, ESP32-audioI2S patch P14). Not built
// for the host; the rules it applies are net/tls_policy (host-tested).
//
// Every https:// connection of the library (station stream, playlist, HLS playlist/segment, range
// request, Home Assistant media) goes through the library's Audio::clientConnect() (P14), which
// calls the hooks defined in audio_tls_esp.cpp:
//   - audio_tls_connect_allowed: no plausible clock (SNTP not synced, RTC not carried) = refused
//     with time_unavailable before any network traffic; never a connection without date check;
//   - audio_tls_attach: ESP-IDF CA bundle (esp_crt_bundle_attach, the full Mozilla-derived bundle
//     embedded in the image, CONFIG_MBEDTLS_CERTIFICATE_BUNDLE_DEFAULT_FULL) + authmode required,
//     host name from the URL (SNI + CN/SAN by mbedTLS); its verify callback is wrapped: after the
//     bundle's own verdict every certificate the peer sent is checked against the clock
//     (net::certValidity; this SDK's mbedTLS has no MBEDTLS_HAVE_TIME_DATE) and the flags are
//     recorded for the refusal class;
//   - audio_tls_connect_done: classification (net::classifyTls), figures, one console line
//     "AUDIOTLS connect result=ok|refused|failed reason=<id> ms=... heap_free=..." (no host, URL or
//     certificate content).
// There is no option to weaken the checks (test/py/test_audio_tls_policy.py).
// Dates: the trust anchor itself comes from the bundle and is not date-checked (the bundle
// callback does not expose it); the leaf and every intermediate are.
#pragma once

#include <cstdint>

#include "net/tls_policy.h"

namespace voxone::audio::tls {

struct Figures {
  uint32_t attempts = 0;        // TLS connects requested by the library
  uint32_t ok = 0;              // verified sessions
  uint32_t refused = 0;         // policy refusals (clock, certificate)
  uint32_t failed = 0;          // below TLS (DNS/TCP) or handshake / memory failures
  uint32_t byFailure[9] = {};   // count per net::TlsFailure
  uint32_t handshakeMsLast = 0; // connect incl. DNS + TCP + handshake + verification
  uint32_t handshakeMsMax = 0;
  uint32_t sessionHeapMax = 0;  // internal heap held by one live session (before - after)
  uint32_t heapFreeMin = 0;     // internal free heap right after a handshake, lowest seen
  uint32_t certsChecked = 0;    // certificates date-checked (all handshakes)
  net::TlsFailure last = net::TlsFailure::None;
};

// Console sink for the per-connect line (set once at boot; nullptr = silent).
void setLog(void (*log)(const char* line));
// Failure of the most recent TLS connect since clearHint() (None = none / success).
void clearHint();
net::TlsFailure hint();
Figures figures();

}  // namespace voxone::audio::tls
