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

bool retryable(Error e) {
  return e == Error::ConnectFailed || e == Error::Timeout || e == Error::StreamEnded || e == Error::Stalled ||
         e == Error::NoNetwork;  // NoNetwork here = Wi-Fi lost during automatic retries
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
  }
  return "unknown";
}

bool validUrl(const char* url) {
  if (url == nullptr) return false;
  const size_t len = std::strlen(url);
  const size_t scheme = schemeLength(url);
  if (scheme == 0 || len > kUrlMax || len == scheme) return false;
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
  if (!validUrl(url)) return;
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
    : backend_(backend), cfg_(cfg), networkUp_(std::move(networkUp)), event_(std::move(event)) {}

void Engine::emit(const char* fmt, ...) {
  if (!event_) return;
  char line[200];
  va_list ap;
  va_start(ap, fmt);
  std::vsnprintf(line, sizeof(line), fmt, ap);
  va_end(ap);
  event_(line);
}

uint32_t Engine::backoff(uint8_t retry) const {
  uint32_t ms = cfg_.backoffBaseMs;
  for (uint8_t i = 1; i < retry && ms < cfg_.backoffMaxMs; ++i) ms *= 2;
  return ms < cfg_.backoffMaxMs ? ms : cfg_.backoffMaxMs;
}

Error Engine::play(const char* url, uint32_t nowMs) {
  if (!validUrl(url)) {
    emit("event=play_rejected error=%s", errorId(Error::BadUrl));
    return Error::BadUrl;
  }
  if (!networkUp_ || !networkUp_()) {
    emit("event=play_rejected error=%s", errorId(Error::NoNetwork));
    return Error::NoNetwork;
  }
  if (snap_.hasSource) backend_.stop();
  std::snprintf(url_, sizeof(url_), "%s", url);
  urlOrigin(url_, origin_, sizeof(origin_));
  snap_.hasSource = true;
  snap_.retries = 0;
  snap_.error = Error::None;
  snap_.cause = Error::None;
  emit("event=play source=%s", origin_);
  attempt(nowMs);
  return Error::None;
}

void Engine::stop() {
  backend_.stop();
  const bool had = snap_.hasSource;
  std::memset(url_, 0, sizeof(url_));
  origin_[0] = '\0';
  snap_.hasSource = false;
  snap_.state = State::Idle;
  snap_.error = Error::None;
  snap_.cause = Error::None;
  snap_.retries = 0;
  snap_.playingSinceMs = 0;
  if (had) emit("event=stopped");
}

Error Engine::setVolume(int percent) {
  if (percent < 0 || percent > 100) return Error::BadVolume;
  snap_.volume = static_cast<uint8_t>(percent);
  backend_.setVolume(snap_.volume);
  return Error::None;
}

void Engine::attempt(uint32_t nowMs) {
  backend_.stop();
  backend_.status(snap_.media);
  lastFrames_ = snap_.media.pcmFrames;
  attemptStartMs_ = nowMs;
  lastProgressMs_ = nowMs;
  snap_.playingSinceMs = 0;
  snap_.state = State::Connecting;
  emit("event=connecting source=%s attempt=%u", origin_, static_cast<unsigned>(snap_.retries + 1));
  if (!networkUp_ || !networkUp_()) {
    fail(Error::NoNetwork, nowMs);
  } else if (!backend_.connect(url_)) {
    fail(Error::ConnectFailed, nowMs);
  }
}

Error Engine::classify(Error fallback) const {
  const BackendStatus& m = snap_.media;
  if (m.httpStatus >= 400) return Error::HttpStatus;
  if (m.unsupported) return Error::Unsupported;
  if (m.timeout && fallback == Error::StreamEnded) return Error::Timeout;
  return fallback;
}

void Engine::fail(Error e, uint32_t nowMs) {
  backend_.stop();
  snap_.playingSinceMs = 0;
  if (e == Error::HttpStatus) {
    emit("event=failed error=%s status=%d", errorId(e), snap_.media.httpStatus);
  } else {
    emit("event=failed error=%s", errorId(e));
  }
  if (retryable(e) && snap_.retries < cfg_.maxRetries) {
    ++snap_.retries;
    snap_.error = e;
    snap_.state = State::Retrying;
    const uint32_t wait = backoff(snap_.retries);
    retryAtMs_ = nowMs + wait;
    emit("event=retry_scheduled retry=%u/%u in_ms=%lu", static_cast<unsigned>(snap_.retries),
         static_cast<unsigned>(cfg_.maxRetries), static_cast<unsigned long>(wait));
    return;
  }
  snap_.state = State::Error;
  if (retryable(e)) {
    snap_.error = Error::RetriesExhausted;
    snap_.cause = e;
  } else {
    snap_.error = e;
    snap_.cause = Error::None;
  }
  emit("event=error error=%s cause=%s", errorId(snap_.error), errorId(snap_.cause));
}

void Engine::tick(uint32_t nowMs) {
  backend_.status(snap_.media);
  const BackendStatus& m = snap_.media;
  const bool progressed = m.pcmFrames != lastFrames_;
  if (progressed) {
    lastFrames_ = m.pcmFrames;
    lastProgressMs_ = nowMs;
  }
  switch (snap_.state) {
    case State::Connecting:
      if (m.httpStatus >= 400 || m.unsupported) {
        fail(classify(Error::StreamEnded), nowMs);
      } else if (progressed && m.running) {
        snap_.state = State::Playing;
        snap_.playingSinceMs = nowMs;
        snap_.error = Error::None;
        emit("event=playing codec=%s bitrate=%lu sr=%lu ch=%u after_ms=%lu", m.codec[0] ? m.codec : "-",
             static_cast<unsigned long>(m.bitrate), static_cast<unsigned long>(m.sampleRate),
             static_cast<unsigned>(m.channels), static_cast<unsigned long>(since(nowMs, attemptStartMs_)));
      } else if (!m.running) {
        fail(classify(Error::StreamEnded), nowMs);
      } else if (since(nowMs, attemptStartMs_) >= cfg_.connectTimeoutMs) {
        fail(Error::Timeout, nowMs);
      }
      break;
    case State::Playing:
      if (!m.running) {
        fail(classify(Error::StreamEnded), nowMs);
      } else if (since(nowMs, lastProgressMs_) >= cfg_.stallMs) {
        fail(Error::Stalled, nowMs);
      } else if (snap_.retries != 0 && since(nowMs, snap_.playingSinceMs) >= cfg_.stableMs) {
        snap_.retries = 0;
        emit("event=stable retries_reset=1");
      }
      break;
    case State::Retrying:
      if (static_cast<int32_t>(nowMs - retryAtMs_) >= 0) attempt(nowMs);
      break;
    case State::Idle:
    case State::Error:
      break;
  }
}

}  // namespace voxone::audio
