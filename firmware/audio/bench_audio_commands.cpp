#include "audio/bench_audio_commands.h"

#if defined(VOXONE_BENCH_AUDIO_CONTROL) && VOXONE_BENCH_AUDIO_CONTROL

#include <cstdio>
#include <cstring>

namespace voxone::audio::bench {

namespace {

bool equals(const char* p, size_t n, const char* word) { return std::strlen(word) == n && std::memcmp(p, word, n) == 0; }

// Metadata for the console: printable ASCII and UTF-8 bytes pass, quotes/control chars -> '_'.
void clean(const char* in, char* out, size_t outSize) {
  size_t n = 0;
  for (; *in != '\0' && n + 1 < outSize; ++in) {
    const unsigned char c = static_cast<unsigned char>(*in);
    out[n++] = (c < 0x20 || c == 0x7F || c == '"' || c == '\\') ? '_' : static_cast<char>(c);
  }
  out[n] = '\0';
}

}  // namespace

const char* parseErrorId(ParseError e) {
  switch (e) {
    case ParseError::None:
      return "ok";
    case ParseError::NotAudio:
      return "unknown_command";
    case ParseError::BadFormat:
      return "bad_format";
    case ParseError::BadUrl:
      return "bad_url";
    case ParseError::BadVolume:
      return "bad_volume";
  }
  return "unknown";
}

ParseError parseAudioLine(const char* line, size_t len, Command& out) {
  out = Command{};
  if (len > 0 && line[len - 1] == '\r') --len;
  constexpr size_t kCmd = sizeof(kAudioCommand) - 1;
  if (len < kCmd || std::memcmp(line, kAudioCommand, kCmd) != 0 || (len > kCmd && line[kCmd] != ' ')) {
    return ParseError::NotAudio;
  }
  if (len <= kCmd + 1) return ParseError::BadFormat;
  const char* verb = line + kCmd + 1;
  const char* end = line + len;
  const char* sp = static_cast<const char*>(std::memchr(verb, ' ', static_cast<size_t>(end - verb)));
  const size_t verbLen = static_cast<size_t>((sp ? sp : end) - verb);
  const char* arg = sp ? sp + 1 : nullptr;
  const size_t argLen = arg ? static_cast<size_t>(end - arg) : 0;

  if (equals(verb, verbLen, "stop") || equals(verb, verbLen, "status")) {
    if (arg) return ParseError::BadFormat;
    out.kind = equals(verb, verbLen, "stop") ? Kind::Stop : Kind::Status;
    return ParseError::None;
  }
  if (equals(verb, verbLen, "volume")) {
    if (!arg || argLen == 0 || argLen > 3) return ParseError::BadFormat;
    int v = 0;
    for (size_t i = 0; i < argLen; ++i) {
      if (arg[i] < '0' || arg[i] > '9') return ParseError::BadVolume;
      v = v * 10 + (arg[i] - '0');
    }
    if (v > 100) return ParseError::BadVolume;
    out.kind = Kind::Volume;
    out.volume = v;
    return ParseError::None;
  }
  if (equals(verb, verbLen, "play")) {
    if (!arg || argLen == 0) return ParseError::BadFormat;
    if (argLen > kUrlMax) return ParseError::BadUrl;
    std::memcpy(out.url, arg, argLen);
    out.url[argLen] = '\0';
    if (!validUrl(out.url)) {
      out = Command{};
      return ParseError::BadUrl;
    }
    out.kind = Kind::Play;
    return ParseError::None;
  }
  return ParseError::BadFormat;
}

void formatStatus(const Snapshot& s, char* out, size_t outSize) {
  const BackendStatus& m = s.media;
  char title[kTextMax];
  char station[kTextMax];
  clean(m.title, title, sizeof(title));
  clean(m.station, station, sizeof(station));
  std::snprintf(out, outSize,
                "AUDIO state=%s error=%s cause=%s class=%s http=%d retries=%u/%u retry_in_ms=%lu session=%lu "
                "attempts=%lu recoveries=%lu net_stalls=%lu hls=%d volume=%u codec=%s bitrate=%lu sr=%lu ch=%u bits=%u "
                "vu=%u,%u frames=%lu buf=%lu/%lu lib_reconnects=%lu tls=%s station=\"%s\" title=\"%s\"",
                stateId(s.state), errorId(s.error), errorId(s.cause), errorClassId(s.errorClass), m.httpStatus,
                static_cast<unsigned>(s.retries), static_cast<unsigned>(s.maxRetries),
                static_cast<unsigned long>(s.retryInMs), static_cast<unsigned long>(s.session),
                static_cast<unsigned long>(s.attempts), static_cast<unsigned long>(s.recoveries),
                static_cast<unsigned long>(s.netStalls), s.hls ? 1 : 0,
                static_cast<unsigned>(s.volume), m.codec[0] ? m.codec : "-", static_cast<unsigned long>(m.bitrate),
                static_cast<unsigned long>(m.sampleRate), static_cast<unsigned>(m.channels),
                static_cast<unsigned>(m.bitsPerSample), static_cast<unsigned>(m.vuLeft),
                static_cast<unsigned>(m.vuRight), static_cast<unsigned long>(m.pcmFrames),
                static_cast<unsigned long>(m.bufferFilled), static_cast<unsigned long>(m.bufferSize),
                static_cast<unsigned long>(m.libraryReconnects), net::tlsFailureId(m.tls), station, title);
}

}  // namespace voxone::audio::bench

#endif  // VOXONE_BENCH_AUDIO_CONTROL
