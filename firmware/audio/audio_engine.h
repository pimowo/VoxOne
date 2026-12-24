// Audio engine (M3a): play/stop/volume state machine with an application stream watchdog.
// Pure logic over an AudioBackend; driven by tick(now) from one task. Host-tested with a fake.
//
// States: idle -> connecting -> playing; failures go to retrying (bounded backoff) or error.
// Progress = decoded PCM frames advancing; a source that is "running" without new frames is
// a stall. The URL is never reported: events carry the host only.
#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>

#include "audio/audio_backend.h"

namespace voxone::audio {

constexpr size_t kUrlMax = 256;

enum class State : uint8_t { Idle, Connecting, Playing, Retrying, Error };

enum class Error : uint8_t {
  None,
  BadUrl,            // not http(s)://host..., too long, spaces or control characters
  NoNetwork,         // Wi-Fi not connected (at play: immediate; during retries: retryable)
  ConnectFailed,     // request could not be sent (DNS/TCP/TLS)
  HttpStatus,        // server answered >= 400
  Unsupported,       // codec/container not supported by the library
  Timeout,           // no audio within connectTimeoutMs (or library timeout)
  StreamEnded,       // source closed by the library/server
  Stalled,           // playing, but no new PCM frames for stallMs
  RetriesExhausted,  // retryable failure repeated maxRetries times (cause() tells which)
  BadVolume,         // volume outside 0..100 (state unchanged)
  Busy,              // request queue full (service facade), nothing changed
};

const char* stateId(State s);
const char* errorId(Error e);

struct WatchdogConfig {
  uint32_t connectTimeoutMs = 15000;  // connect() ok -> first PCM frames
  uint32_t stallMs = 8000;            // playing without new frames
  uint32_t stableMs = 30000;          // playing this long resets the retry counter
  uint8_t maxRetries = 3;             // automatic retries per play request
  uint32_t backoffBaseMs = 2000;      // retry n waits base * 2^(n-1), capped
  uint32_t backoffMaxMs = 16000;
};

// Validates an http:// or https:// URL (printable ASCII, no spaces, <= kUrlMax, host present).
bool validUrl(const char* url);
// Writes "<scheme>://<host[:port]>" (no user info, path or query) into out; "" if invalid.
void urlOrigin(const char* url, char* out, size_t outSize);
// Library log text made safe for the console: quoted parts and every word containing one of
// "/?=@&%" (URLs, paths, queries, credentials) become "<redacted>"; control chars -> '_'.
void redactText(const char* in, char* out, size_t outSize);

struct Snapshot {
  State state = State::Idle;
  Error error = Error::None;   // last failure (None after a successful start or stop)
  Error cause = Error::None;   // underlying failure when error == RetriesExhausted
  uint8_t retries = 0;         // automatic retries used for the current request
  uint8_t volume = 0;          // 0..100
  bool hasSource = false;      // a play request is active (the URL itself is never exposed)
  uint32_t playingSinceMs = 0;
  BackendStatus media;         // codec, bitrate, VU, metadata, counters
};

class Engine {
 public:
  using NetworkUp = std::function<bool()>;
  using Event = std::function<void(const char* line)>;  // "event=... " text without secrets

  Engine(AudioBackend& backend, WatchdogConfig cfg, NetworkUp networkUp, Event event);

  Error play(const char* url, uint32_t nowMs);  // BadUrl/NoNetwork immediately, else None
  void stop();
  Error setVolume(int percent);                 // BadVolume or None
  void tick(uint32_t nowMs);                    // poll backend, advance states, watchdog

  const Snapshot& snapshot() const { return snap_; }
  const WatchdogConfig& config() const { return cfg_; }

 private:
  void attempt(uint32_t nowMs);
  void fail(Error e, uint32_t nowMs);
  Error classify(Error fallback) const;
  void emit(const char* fmt, ...) __attribute__((format(printf, 2, 3)));
  uint32_t backoff(uint8_t retry) const;

  AudioBackend& backend_;
  WatchdogConfig cfg_;
  NetworkUp networkUp_;
  Event event_;
  Snapshot snap_;
  char url_[kUrlMax + 1] = {};
  char origin_[kUrlMax + 1] = {};
  uint32_t attemptStartMs_ = 0;
  uint32_t lastProgressMs_ = 0;
  uint32_t lastFrames_ = 0;
  uint32_t retryAtMs_ = 0;
};

}  // namespace voxone::audio
