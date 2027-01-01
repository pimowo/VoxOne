#include "audio/audio_engine.h"

#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <utility>

namespace voxone::audio {

namespace {

bool startsWith(const char* s, const char* prefix) { return std::strncmp(s, prefix, std::strlen(prefix)) == 0; }

size_t schemeLength(const char* url) {
  if (startsWith(url, "http://")) return 7;
  if (startsWith(url, "https://")) return 8;
  return 0;
}

// Elapsed time with wrap-around of the millisecond counter.
uint32_t since(uint32_t now, uint32_t then) { return now - then; }

}  // namespace

const char* stateId(State s) {
  switch (s) {
    case State::Idle:
      return "idle";
    case State::Connecting:
      return "connecting";
    case State::Playing:
      return "playing";
    case State::Retrying:
      return "retrying";
    case State::WaitingNetwork:
      return "waiting_network";
    case State::Error:
      return "error";
  }
  return "unknown";
}

const char* errorId(Error e) {
  switch (e) {
    case Error::None:
      return "none";
    case Error::BadUrl:
      return "bad_url";
    case Error::NoNetwork:
      return "no_network";
    case Error::ConnectFailed:
      return "connect_failed";
    case Error::HttpStatus:
      return "http_status";
    case Error::UnsupportedContent:
      return "unsupported_content";
    case Error::Unsupported:
      return "unsupported";
    case Error::Timeout:
      return "timeout";
    case Error::StreamEnded:
      return "stream_ended";
    case Error::Stalled:
      return "stalled";
    case Error::RetriesExhausted:
      return "retries_exhausted";
    case Error::BadVolume:
      return "bad_volume";
    case Error::Busy:
      return "busy";
    case Error::Tls:
      return "tls";
    case Error::TimeUnavailable:
      return "time_unavailable";
  }
  return "unknown";
}

const char* errorClassId(ErrorClass c) {
  switch (c) {
    case ErrorClass::None:
      return "none";
    case ErrorClass::Permanent:
      return "permanent";
    case ErrorClass::Transient:
      return "transient";
    case ErrorClass::Network:
      return "network";
  }
  return "unknown";
}

bool httpStatusTransient(int status) { return status == 408 || status == 429 || (status >= 500 && status <= 599); }

ErrorClass classOf(Error e, int httpStatus) {
  switch (e) {
    case Error::None:
      return ErrorClass::None;
    case Error::NoNetwork:
      return ErrorClass::Network;
    case Error::HttpStatus:
      return httpStatusTransient(httpStatus) ? ErrorClass::Transient : ErrorClass::Permanent;
    case Error::ConnectFailed:
    case Error::Timeout:
    case Error::StreamEnded:
    case Error::Stalled:
    case Error::RetriesExhausted:
    case Error::TimeUnavailable:
      return ErrorClass::Transient;
    case Error::BadUrl:
    case Error::UnsupportedContent:
    case Error::Unsupported:
    case Error::BadVolume:
    case Error::Busy:
    case Error::Tls:
      return ErrorClass::Permanent;
  }
  return ErrorClass::Permanent;
}

Error tlsError(net::TlsFailure f) {
  if (f == net::TlsFailure::None) return Error::None;
  if (f == net::TlsFailure::TimeUnavailable) return Error::TimeUnavailable;
  return net::tlsCertificateFailure(f) ? Error::Tls : Error::ConnectFailed;
}

bool isHlsUrl(const char* url) {
  if (url == nullptr) return false;
  const size_t end = std::strcspn(url, "?#");
  if (end < 5) return false;
  const char* ext = url + end - 5;
  const char want[] = ".m3u8";
  for (size_t i = 0; i < 5; ++i) {
    char c = ext[i];
    if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    if (c != want[i]) return false;
  }
  return true;
}

bool validUrl(const char* url, size_t maxLen) {
  if (url == nullptr) return false;
  const size_t len = strnlen(url, maxLen + 1);
  const size_t scheme = schemeLength(url);
  if (scheme == 0 || len > maxLen || len == scheme) return false;
  for (size_t i = 0; i < len; ++i) {
    const unsigned char c = static_cast<unsigned char>(url[i]);
    if (c <= 0x20 || c >= 0x7F) return false;
  }
  const char c = url[scheme];
  return c != '/' && c != '?' && c != '#' && c != ':' && c != '@';
}

void urlOrigin(const char* url, char* out, size_t outSize) {
  if (outSize == 0) return;
  out[0] = '\0';
  if (!validUrl(url, kMediaUrlMax)) return;
  const size_t scheme = schemeLength(url);
  const char* host = url + scheme;
  const char* end = host + std::strcspn(host, "/?#");
  const char* at = static_cast<const char*>(std::memchr(host, '@', static_cast<size_t>(end - host)));
  if (at != nullptr) host = at + 1;  // drop user info
  std::snprintf(out, outSize, "%.*s%.*s", static_cast<int>(scheme), url, static_cast<int>(end - host), host);
}

void redactText(const char* in, char* out, size_t outSize) {
  if (outSize == 0) return;
  size_t n = 0;
  auto put = [&](const char* s, size_t len) {
    for (size_t i = 0; i < len && n + 1 < outSize; ++i) out[n++] = s[i];
  };
  static constexpr char kRedacted[] = "<redacted>";
  while (*in != '\0' && n + 1 < outSize) {
    if (*in == '\x1b') {  // ANSI colour sequence ESC [ ... m
      ++in;
      if (*in == '[') {
        while (*in != '\0' && *in != 'm') ++in;
        if (*in == 'm') ++in;
      }
      continue;
    }
    if (*in == '"' || *in == '\'') {  // quoted part: drop up to the matching quote
      const char q = *in++;
      while (*in != '\0' && *in != q) ++in;
      if (*in == q) ++in;
      put(kRedacted, sizeof(kRedacted) - 1);
      continue;
    }
    if (*in == ' ') {
      put(in++, 1);
      continue;
    }
    const size_t word = std::strcspn(in, " \"'\x1b");
    bool sensitive = false;
    for (size_t i = 0; i < word; ++i) {
      if (std::strchr("/?=@&%", in[i]) != nullptr) sensitive = true;
    }
    if (sensitive) {
      put(kRedacted, sizeof(kRedacted) - 1);
    } else {
      for (size_t i = 0; i < word && n + 1 < outSize; ++i) {
        const unsigned char c = static_cast<unsigned char>(in[i]);
        out[n++] = (c < 0x20 || c == 0x7F) ? '_' : static_cast<char>(c);
      }
    }
    in += word;
  }
  out[n] = '\0';
}

Engine::Engine(AudioBackend& backend, WatchdogConfig cfg, NetworkUp networkUp, Event event)
    : backend_(backend), cfg_(cfg), networkUp_(std::move(networkUp)), event_(std::move(event)) {
  snap_.maxRetries = cfg_.maxRetries;
}

void Engine::emit(const char* fmt, ...) {
  if (!event_) return;
  char line[200];
  va_list ap;
  va_start(ap, fmt);
  std::vsnprintf(line, sizeof(line), fmt, ap);
  va_end(ap);
  event_(line);
}

uint32_t Engine::backoffFor(uint8_t retry) const {
  const size_t i = retry == 0 ? 0 : (retry > kBackoffSteps ? kBackoffSteps : retry) - 1;
  return cfg_.backoffMs[i];
}

Error Engine::play(const char* url, uint32_t nowMs, PlayKind kind) {
  if (!validUrl(url, kind == PlayKind::Media ? kMediaUrlMax : kUrlMax)) {
    emit("event=play_rejected error=%s", errorId(Error::BadUrl));
    return Error::BadUrl;
  }
  backend_.stop();  // the previous session ends here; late library events are drained on connect
  std::snprintf(url_, sizeof(url_), "%s", url);
  urlOrigin(url_, origin_, sizeof(origin_));
  ++snap_.session;
  snap_.hasSource = true;
  snap_.kind = kind;
  snap_.finished = false;
  mediaStarted_ = false;
  snap_.hls = isHlsUrl(url_);
  snap_.retries = 0;
  snap_.retryInMs = 0;
  snap_.attempts = 0;
  snap_.recoveries = 0;
  snap_.netStalls = 0;
  snap_.error = Error::None;
  snap_.cause = Error::None;
  snap_.errorClass = ErrorClass::None;
  failedSinceSuccess_ = false;
  emit("event=play session=%lu source=%s hls=%d kind=%s", static_cast<unsigned long>(snap_.session), origin_,
       snap_.hls ? 1 : 0, kind == PlayKind::Media ? "media" : "stream");
  if (!netUp()) {
    backend_.status(snap_.media);
    waitNetwork();
  } else {
    attempt(nowMs);
  }
  return Error::None;
}

void Engine::stop() {
  backend_.stop();
  const bool had = snap_.hasSource;
  std::memset(url_, 0, sizeof(url_));
  origin_[0] = '\0';
  snap_.hasSource = false;
  snap_.hls = false;
  snap_.finished = false;
  mediaStarted_ = false;
  snap_.state = State::Idle;
  snap_.error = Error::None;
  snap_.cause = Error::None;
  snap_.errorClass = ErrorClass::None;
  snap_.retries = 0;
  snap_.retryInMs = 0;
  snap_.playingSinceMs = 0;
  failedSinceSuccess_ = false;
  netLost_ = false;
  netBack_ = false;
  if (had) emit("event=stopped session=%lu", static_cast<unsigned long>(snap_.session));
}

Error Engine::setVolume(int percent) {
  if (percent < 0 || percent > 100) return Error::BadVolume;
  snap_.volume = static_cast<uint8_t>(percent);
  backend_.setVolume(snap_.volume);
  return Error::None;
}

void Engine::waitNetwork() {
  snap_.state = State::WaitingNetwork;
  snap_.error = Error::NoNetwork;
  snap_.errorClass = ErrorClass::Network;
  snap_.retryInMs = 0;
  snap_.playingSinceMs = 0;
  netSeenUp_ = false;
  emit("event=waiting_network session=%lu retries=%u", static_cast<unsigned long>(snap_.session),
       static_cast<unsigned>(snap_.retries));
}

// Media: the natural end of the file. The session is over: idle, no URL kept.
void Engine::finish() {
  backend_.stop();
  std::memset(url_, 0, sizeof(url_));
  snap_.hasSource = false;
  snap_.state = State::Idle;
  snap_.error = Error::None;
  snap_.cause = Error::None;
  snap_.errorClass = ErrorClass::None;
  snap_.retryInMs = 0;
  snap_.playingSinceMs = 0;
  snap_.finished = true;
  ++snap_.finishedCount;
  mediaStarted_ = false;
  emit("event=finished session=%lu", static_cast<unsigned long>(snap_.session));
}

void Engine::attempt(uint32_t nowMs) {
  backend_.stop();
  backend_.status(snap_.media);
  lastFrames_ = snap_.media.pcmFrames;
  attemptFrames_ = lastFrames_;
  attemptStartMs_ = nowMs;
  lastProgressMs_ = nowMs;
  netLost_ = false;  // a new connection: an earlier loss no longer says anything about it
  netBack_ = false;
  snap_.playingSinceMs = 0;
  snap_.retryInMs = 0;
  snap_.state = State::Connecting;
  ++snap_.attempts;
  emit("event=connecting session=%lu source=%s attempt=%lu retry=%u/%u", static_cast<unsigned long>(snap_.session),
       origin_, static_cast<unsigned long>(snap_.attempts), static_cast<unsigned>(snap_.retries),
       static_cast<unsigned>(cfg_.maxRetries));
  if (!netUp()) {
    fail(Error::NoNetwork, nowMs);
  } else if (!backend_.connect(url_)) {
    backend_.status(snap_.media);
    const Error tls = tlsError(snap_.media.tls);
    fail(tls != Error::None ? tls : Error::ConnectFailed, nowMs);
  }
}

// Why the library closed the source: its hints first, then the network, else a plain end.
Error Engine::classifyStop(bool up) const {
  const BackendStatus& m = snap_.media;
  const Error tls = tlsError(m.tls);  // a later TLS connect of the source (playlist, HLS, range)
  if (tls != Error::None) return tls;
  if (m.httpStatus >= 300) return Error::HttpStatus;
  if (m.unsupportedContent) return Error::UnsupportedContent;
  if (m.unsupported) return Error::Unsupported;
  if (m.timeout) return Error::Timeout;
  if (!up) return Error::NoNetwork;
  return Error::StreamEnded;
}

void Engine::fail(Error e, uint32_t nowMs) {
  backend_.stop();
  snap_.playingSinceMs = 0;
  failedSinceSuccess_ = true;
  const ErrorClass cls = classOf(e, snap_.media.httpStatus);
  if (e == Error::HttpStatus) {
    emit("event=failed error=%s status=%d class=%s", errorId(e), snap_.media.httpStatus, errorClassId(cls));
  } else if (snap_.media.tls != net::TlsFailure::None) {
    emit("event=failed error=%s tls=%s class=%s", errorId(e), net::tlsFailureId(snap_.media.tls), errorClassId(cls));
  } else {
    emit("event=failed error=%s class=%s", errorId(e), errorClassId(cls));
  }
  const bool media = snap_.kind == PlayKind::Media;
  if (cls == ErrorClass::Network && !(media && mediaStarted_)) {
    waitNetwork();
    return;
  }
  if (cls == ErrorClass::Transient && snap_.retries < cfg_.maxRetries && !media) {
    ++snap_.retries;
    snap_.error = e;
    snap_.errorClass = cls;
    snap_.state = State::Retrying;
    const uint32_t wait = backoffFor(snap_.retries);
    retryAtMs_ = nowMs + wait;
    snap_.retryInMs = wait;
    emit("event=retry_scheduled retry=%u/%u in_ms=%lu", static_cast<unsigned>(snap_.retries),
         static_cast<unsigned>(cfg_.maxRetries), static_cast<unsigned long>(wait));
    return;
  }
  snap_.state = State::Error;
  snap_.retryInMs = 0;
  if (cls == ErrorClass::Transient && !media) {
    snap_.error = Error::RetriesExhausted;
    snap_.cause = e;
  } else {
    snap_.error = e;
    snap_.cause = Error::None;
  }
  snap_.errorClass = cls;
  emit("event=error error=%s cause=%s class=%s", errorId(snap_.error), errorId(snap_.cause), errorClassId(cls));
}

void Engine::tick(uint32_t nowMs) {
  backend_.status(snap_.media);
  const BackendStatus& m = snap_.media;
  const bool progressed = m.pcmFrames != lastFrames_;
  if (progressed) {
    lastFrames_ = m.pcmFrames;
    lastProgressMs_ = nowMs;
  }
  const bool up = netUp();
  switch (snap_.state) {
    case State::Connecting:
      if (!m.running) {
        const Error why = classifyStop(up);
        if (snap_.kind == PlayKind::Media && why == Error::StreamEnded && m.pcmFrames != attemptFrames_) {
          finish();  // a short file decoded completely between two ticks
        } else {
          fail(why, nowMs);
        }
      } else if (progressed) {
        snap_.state = State::Playing;
        snap_.playingSinceMs = nowMs;
        if (snap_.kind == PlayKind::Media) mediaStarted_ = true;
        snap_.error = Error::None;
        snap_.errorClass = ErrorClass::None;
        if (failedSinceSuccess_) ++snap_.recoveries;
        emit("event=playing session=%lu codec=%s bitrate=%lu sr=%lu ch=%u after_ms=%lu", static_cast<unsigned long>(snap_.session),
             m.codec[0] ? m.codec : "-", static_cast<unsigned long>(m.bitrate), static_cast<unsigned long>(m.sampleRate),
             static_cast<unsigned>(m.channels), static_cast<unsigned long>(since(nowMs, attemptStartMs_)));
      } else if (since(nowMs, attemptStartMs_) >= cfg_.connectTimeoutMs) {
        fail(up ? Error::Timeout : Error::NoNetwork, nowMs);
      }
      break;
    case State::Playing: {
      // A short Wi-Fi drop may be bridged by the buffer and the open connection: the network
      // state alone never stops playback; only the library or the stall limit does.
      const uint32_t limit = snap_.hls ? cfg_.hlsStallMs : cfg_.stallMs;
      if (!up) {
        netLost_ = true;
        netBack_ = false;
      } else if (netLost_ && !netBack_) {
        netBack_ = true;
        netBackMs_ = nowMs;
      } else if (netLost_ && since(nowMs, netBackMs_) >= cfg_.netLossWindowMs) {
        netLost_ = false;  // no longer a fresh loss: back to the plain stall limit
        netBack_ = false;
      }
      if (!m.running) {
        const Error why = classifyStop(up);
        if (snap_.kind == PlayKind::Media && why == Error::StreamEnded) {
          finish();
        } else {
          fail(why, nowMs);
        }
      } else if (snap_.kind == PlayKind::Stream && !snap_.hls && netLost_ && netBack_ && since(nowMs, netBackMs_) >= cfg_.networkSettleMs &&
                 since(nowMs, lastProgressMs_) >= cfg_.netLossStallMs) {
        // The connection did not survive the Wi-Fi loss: reconnect now, like after a network
        // wait (no retry used); the normal stall limit stays as the fallback.
        ++snap_.netStalls;
        failedSinceSuccess_ = true;
        emit("event=network_stall session=%lu no_frames_ms=%lu net_back_ms=%lu", static_cast<unsigned long>(snap_.session),
             static_cast<unsigned long>(since(nowMs, lastProgressMs_)), static_cast<unsigned long>(since(nowMs, netBackMs_)));
        attempt(nowMs);
      } else if (since(nowMs, lastProgressMs_) >= limit) {
        fail(up ? Error::Stalled : Error::NoNetwork, nowMs);
      } else if (failedSinceSuccess_ && since(nowMs, snap_.playingSinceMs) >= cfg_.stableMs) {
        failedSinceSuccess_ = false;
        emit("event=stable retries_reset=%u", static_cast<unsigned>(snap_.retries));
        snap_.retries = 0;
      }
      break;
    }
    case State::Retrying:
      if (!up) {
        waitNetwork();  // keeps the retry count; resumes when the network is back
      } else if (static_cast<int32_t>(nowMs - retryAtMs_) >= 0) {
        attempt(nowMs);
      } else {
        snap_.retryInMs = retryAtMs_ - nowMs;
      }
      break;
    case State::WaitingNetwork:
      if (!up) {
        netSeenUp_ = false;
      } else if (!netSeenUp_) {
        netSeenUp_ = true;
        netUpSinceMs_ = nowMs;
      } else if (since(nowMs, netUpSinceMs_) >= cfg_.networkSettleMs) {
        emit("event=network_back session=%lu", static_cast<unsigned long>(snap_.session));
        attempt(nowMs);
      }
      break;
    case State::Idle:
    case State::Error:
      break;
  }
}

}  // namespace voxone::audio
