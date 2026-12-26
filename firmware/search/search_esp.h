// Station search on the device (M4d, VOX-GEN2-16): the verified HTTPS transport, the SNTP clock
// and the worker task. Not built for the host (platformio [host] filter); the logic it drives is
// search/search_client + search/search_service.
//
// TLS (esp-tls over mbedTLS of Arduino-ESP32 3.3.7 / IDF 5.5.2):
//   - trust anchors: search/ca_roots.h only (ISRG Root X1 + X2), authmode required (esp-tls with
//     cacert_buf), the certificate name and SNI = the mirror name (never skip_common_name);
//   - after the handshake the peer chain is verified again with mbedtls_x509_crt_verify against
//     the same anchors and the mirror name, with a callback that checks every certificate of the
//     verified chain against the SNTP clock (certValidity): this SDK's mbedTLS has no
//     MBEDTLS_HAVE_TIME_DATE and would accept expired certificates otherwise;
//   - no clock (not plausible within kClockWaitMs: before SNTP, or not kept by the RTC) =
//     time_unavailable, no connection at all;
//   - not enough internal heap for a TLS session (kTlsHeapMin / kTlsBlockMin) = no_memory.
// There is no plain-HTTP path and no option to weaken the checks (test/py/test_search_tls_policy).
//
// Worker: a FreeRTOS task created on demand by SearchService (kStackBytes, core 1, priority 1 -
// below the audio tasks), deleted when no search is pending. Each search prints "SEARCH done ..."
// (search::summaryLine), "SEARCH parse ..." (parseLine) and "SEARCH cost ..." (TLS / stack / heap
// figures, last TLS refusal reason); never the query, names or URLs.
#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>

#include "search/search_service.h"

namespace voxone::search::esp {

constexpr uint32_t kStackBytes = 10240;
constexpr uint32_t kClockWaitMs = 3000;
constexpr uint32_t kTlsHeapMin = 48 * 1024;   // internal free heap before a connection
constexpr uint32_t kTlsBlockMin = 20 * 1024;  // largest internal block (16 KiB record buffers)

struct Figures {
  uint32_t searches = 0;
  uint32_t stackFreeMin = 0;     // task stack high-water mark (bytes), lowest seen
  uint32_t handshakeMsMax = 0;
  uint32_t verifyMsMax = 0;      // our chain + date re-verification
  uint32_t tlsHeapMax = 0;       // internal heap taken by one TLS session (before - after handshake)
  uint32_t heapFreeMin = 0;      // internal free heap right after a handshake, lowest seen
  const char* lastTls = "-";     // last TLS refusal reason (untrusted, name, expired, ...)
};

// Wires the service's worker. log receives one line at a time (console).
void begin(SearchService& service, std::string userAgent, std::function<void(const char*)> log);
// SearchService wake callback: starts the worker task (false = could not create it).
bool wakeWorker();
// SNTP (pool.ntp.org, time.cloudflare.com, time.google.com); call once the network is up.
void startClock();
// The clock is plausible (>= kMinPlausibleEpoch): set by SNTP, or kept by the RTC across a reset
// (the RTC keeps counting through software resets; the value then comes from an earlier sync).
bool clockValid();
uint32_t sntpSyncs();  // SNTP updates since boot (0 = the clock, if valid, is the RTC carry-over)
Figures figures();

#if VOXONE_BENCH_PROVISIONING
// Lab-only console (bench image; absent from the control build): VXSEARCH1 status |
// mirror <a.b.c.d>:<port> <name> | mirror default | clock <epoch> | clock sync. The mirror
// override replaces the fixed list by one entry (connect to the address, Host / SNI /
// certificate name = <name>) for the negative TLS tests; verification stays the same.
bool benchCommand(const char* line, size_t len);
#endif

}  // namespace voxone::search::esp
