// Audio engine (M3a, policy M3b-1): play/stop/volume state machine with error classes, bounded
// reconnect backoff, network wait and a progress watchdog. Pure logic over an AudioBackend,
// driven by tick(now) from one task (time is injected: host tests run without waiting).
//
// States: idle -> connecting -> playing. Failures by class:
//   permanent (bad URL, HTTP 4xx except 408/429, non-audio content, unsupported format, TLS
//     certificate refused) -> error,
//     no retry;
//   transient (connect/DNS failure, timeout, HTTP 5xx/408/429, stream ended, stall, no clock for
//     https) -> retrying
//     with backoff, at most maxRetries per session, then error=retries_exhausted (manual play
//     retries);
//   network (Wi-Fi down) -> waiting_network without consuming retries; resumes by itself when
//     the network is back (after networkSettleMs).
// Regular (non-HLS) stream after a fresh Wi-Fi loss while playing: measured on L0, the open
//   connection never delivers data again once Wi-Fi is back (even after a 2 s drop), so the
//   buffer just drains. When the network has been back for networkSettleMs and no PCM frames
//   arrived for netLossStallMs, the engine reconnects at once (event=network_stall) instead of
//   waiting for the full stall limit. Armed only by a real network loss seen while playing, for
//   netLossWindowMs after the network returns; HLS keeps its own limit.
// Progress = decoded PCM frames advancing (silence decodes too, so VU is never used); HLS gets
// a longer stall limit because segment/playlist fetches can pause decoding. The URL is never
// reported: events and the snapshot carry the host only.
//
// GEN2-26 (Home Assistant source): a play request is either a stream (radio: retries, network
// wait, stall reconnect, a server-side end is a transient failure) or finite media (HA: a file /
// announcement handed over by Home Assistant). Media: a natural end after decoded audio is
// `finished` (-> idle, snapshot.finished, event=finished), any failure after the start is a final
// error (no automatic retry: a replayed announcement would be wrong), a network wait only before
// the first attempt. Media URLs may be up to kMediaUrlMax (signed HA URLs); stations stay kUrlMax.
#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>

#include "audio/audio_backend.h"

namespace voxone::audio {

constexpr size_t kUrlMax = 256;        // stations, console
constexpr size_t kMediaUrlMax = 768;   // GEN2-26: finite media (HA signed URLs)

enum class PlayKind : uint8_t { Stream, Media };

enum class State : uint8_t { Idle, Connecting, Playing, Retrying, WaitingNetwork, Error };

enum class Error : uint8_t {
  None,
  BadUrl,              // not http(s)://host..., too long, spaces or control characters
  NoNetwork,           // Wi-Fi not connected (waiting_network)
  ConnectFailed,       // request could not be sent (DNS/TCP/TLS, connection refused)
  HttpStatus,          // server answered an error status (snapshot.media.httpStatus)
  UnsupportedContent,  // 200 with a non-audio Content-Type (e.g. text/html), library P10
  Unsupported,         // codec/container not supported by the library
  Timeout,             // no audio within connectTimeoutMs, or the library's header timeout
  StreamEnded,         // source closed by the server/library
  Stalled,             // playing, but no new PCM frames for the stall limit
  RetriesExhausted,    // transient failure repeated maxRetries times (cause says which)
  BadVolume,           // volume outside 0..100 (state unchanged)
  Busy,                // request queue full (service facade), nothing changed
  Tls,                 // GEN2-27: TLS certificate refused (snapshot.media.tls says why), no retry
  TimeUnavailable,     // GEN2-27: https:// without a plausible clock (before SNTP): not attempted
};

enum class ErrorClass : uint8_t { None, Permanent, Transient, Network };

const char* stateId(State s);
const char* errorId(Error e);
const char* errorClassId(ErrorClass c);

// HTTP status policy: 408, 429 and 5xx are transient, every other error status is permanent.
bool httpStatusTransient(int status);
// Class of a failure; httpStatus is used for Error::HttpStatus.
ErrorClass classOf(Error e, int httpStatus);
// Engine error of a failed connect / closed source with a TLS hint (None = not a TLS failure):
// certificate refusals = Tls, no clock = TimeUnavailable, handshake / no_memory = ConnectFailed.
Error tlsError(net::TlsFailure f);

constexpr size_t kBackoffSteps = 6;

struct WatchdogConfig {
  uint32_t connectTimeoutMs = 15000;  // connect() ok -> first PCM frames
  uint32_t stallMs = 10000;           // playing, regular stream: no new frames (GEN1 value)
  uint32_t hlsStallMs = 20000;        // playing, HLS (.m3u8): segment/playlist fetch pauses
  uint32_t stableMs = 15000;          // playing this long = success: retries + backoff reset
  uint8_t maxRetries = 10;            // automatic retries per session
  // Retry n waits backoffMs[min(n, kBackoffSteps) - 1] (GEN1 radio policy 1/2/5/10/15/30 s).
  uint32_t backoffMs[kBackoffSteps] = {1000, 2000, 5000, 10000, 15000, 30000};
  uint32_t networkSettleMs = 1000;    // network back -> wait this long before reconnecting
  uint32_t netLossStallMs = 2000;     // regular stream after a network loss: no frames this long
  uint32_t netLossWindowMs = 120000;  // network back this long -> the loss is no longer fresh
};

// Validates an http:// or https:// URL (printable ASCII, no spaces, <= maxLen, host present).
bool validUrl(const char* url, size_t maxLen = kUrlMax);
// Writes "<scheme>://<host[:port]>" (no user info, path or query) into out; "" if invalid.
void urlOrigin(const char* url, char* out, size_t outSize);
// True when the URL path (before ? or #) ends with ".m3u8" (case-insensitive).
bool isHlsUrl(const char* url);
// Library log text made safe for the console: quoted parts and every word containing one of
// "/?=@&%" (URLs, paths, queries, credentials) become "<redacted>"; control chars -> '_'.
void redactText(const char* in, char* out, size_t outSize);

struct Snapshot {
  State state = State::Idle;
  Error error = Error::None;      // last failure (None after a successful start or stop)
  Error cause = Error::None;      // underlying failure when error == RetriesExhausted
  ErrorClass errorClass = ErrorClass::None;
  uint8_t retries = 0;            // automatic retries used in this session since the last success
  uint8_t maxRetries = 0;
  uint32_t retryInMs = 0;         // state retrying: time to the next attempt
  uint32_t session = 0;           // play requests accepted since boot (new session = new value)
  uint32_t attempts = 0;          // connection attempts in this session
  uint32_t recoveries = 0;        // returns to playing after a failure, this session
  uint32_t netStalls = 0;         // early reconnects after a network loss (network_stall), this session
  uint8_t volume = 0;             // 0..100
  bool hasSource = false;         // a play request is active (the URL itself is never exposed)
  bool hls = false;               // source treated as HLS (stall limit)
  uint32_t playingSinceMs = 0;
  PlayKind kind = PlayKind::Stream;  // of the current / last session
  bool finished = false;          // the last media session ended naturally (cleared by play/stop)
  uint32_t finishedCount = 0;     // natural media ends since boot
  BackendStatus media;            // codec, bitrate, VU, metadata, counters, failure hints
  // Set by the Controller in its published copy (the engine leaves them 0):
  uint32_t sourceTag = 0;         // opaque tag of the applied play request (radio station id), 0 = none
  uint32_t requestsAccepted = 0;  // tickets handed out so far (each accepted request gets the next)
  uint32_t requestsApplied = 0;   // tickets applied by the owner task (applied >= t: request t done)
  bool levelTransition = false;   // transient mute of an output mode change in progress
  uint8_t levelTarget = 0;        // output level being applied (= volume outside a transition)
};

class Engine {
 public:
  using NetworkUp = std::function<bool()>;
  using Event = std::function<void(const char* line)>;  // "event=... " text without secrets

  Engine(AudioBackend& backend, WatchdogConfig cfg, NetworkUp networkUp, Event event);

  // BadUrl (nothing changed) or None: a new session replaces the previous one; without network
  // it waits in waiting_network.
  Error play(const char* url, uint32_t nowMs, PlayKind kind = PlayKind::Stream);
  void stop();                                   // cancels a scheduled retry / network wait
  Error setVolume(int percent);                  // BadVolume or None
  void tick(uint32_t nowMs);                     // poll backend, advance states, watchdog

  const Snapshot& snapshot() const { return snap_; }
  const WatchdogConfig& config() const { return cfg_; }
  uint32_t backoffFor(uint8_t retry) const;      // wait before automatic retry number `retry`

 private:
  void attempt(uint32_t nowMs);
  void fail(Error e, uint32_t nowMs);
  void waitNetwork();
  void finish();
  Error classifyStop(bool netUp) const;
  void emit(const char* fmt, ...) __attribute__((format(printf, 2, 3)));
  bool netUp() const { return networkUp_ && networkUp_(); }

  AudioBackend& backend_;
  WatchdogConfig cfg_;
  NetworkUp networkUp_;
  Event event_;
  Snapshot snap_;
  char url_[kMediaUrlMax + 1] = {};
  char origin_[kUrlMax + 1] = {};
  uint32_t attemptStartMs_ = 0;
  uint32_t lastProgressMs_ = 0;
  uint32_t lastFrames_ = 0;
  uint32_t attemptFrames_ = 0;    // frames counter at the attempt (media: audio decoded since)
  bool mediaStarted_ = false;     // media session reached playing (no network wait / retry after)
  uint32_t retryAtMs_ = 0;
  uint32_t netUpSinceMs_ = 0;
  bool netSeenUp_ = false;
  bool failedSinceSuccess_ = false;
  bool netLost_ = false;          // network loss seen while playing this connection
  bool netBack_ = false;          // ... and the network is up again since netBackMs_
  uint32_t netBackMs_ = 0;
};

}  // namespace voxone::audio
