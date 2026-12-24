// Lab-only audio control over the native USB console (voxone-bench, VOX-GEN2-07 M3a).
//
// Exists only with VOXONE_BENCH_AUDIO_CONTROL=1 (platformio.ini [env:voxone-bench]); without
// it this header declares nothing and the .cpp compiles to an empty object. Never reachable
// over HTTP. One line, '\n' terminated (optional '\r'), single spaces:
//   VXAUDIO1 play <http(s) URL>   VXAUDIO1 stop   VXAUDIO1 volume <0-100>   VXAUDIO1 status
// Replies never repeat the URL; at most its origin (scheme://host[:port]).
#pragma once

#if defined(VOXONE_BENCH_AUDIO_CONTROL) && VOXONE_BENCH_AUDIO_CONTROL

#include <cstddef>

#include "audio/audio_engine.h"

namespace voxone::audio::bench {

constexpr const char kAudioCommand[] = "VXAUDIO1";

enum class Kind : unsigned char { None, Play, Stop, Volume, Status };

enum class ParseError : unsigned char { None, NotAudio, BadFormat, BadUrl, BadVolume };

struct Command {
  Kind kind = Kind::None;
  int volume = 0;
  char url[kUrlMax + 1] = {};
};

const char* parseErrorId(ParseError e);

// NotAudio when the line is not a VXAUDIO1 command (the caller may try other handlers).
ParseError parseAudioLine(const char* line, size_t len, Command& out);

// One-line status for the console: "AUDIO state=... error=... ..." (no URL).
void formatStatus(const Snapshot& s, char* out, size_t outSize);

}  // namespace voxone::audio::bench

#endif  // VOXONE_BENCH_AUDIO_CONTROL
