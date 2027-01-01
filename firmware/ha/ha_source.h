// Home Assistant source (VOX-GEN2-26, M4g): a plain source that plays media handed over by Home
// Assistant. No automation in the firmware: HA (the VoxOneHA integration) selects the source,
// hands over a media URL with separate metadata, watches the state and restores whatever it wants
// afterwards. The firmware never switches the source because of a media URL, never detects TTS and
// never returns to another source by itself (UX_CONTRACT, GEN2_API "Home Assistant").
//
// Rules (tests: test/test_ha):
//   play(media)   only while HA is the active source (the caller checks: 409 source_not_active
//                 otherwise, the current audio continues). The URL: http:// or https:// (GEN2-27:
//                 https is verified by the audio library's TLS policy, P14 + audio/audio_tls_esp:
//                 CA bundle, host name, dates, clock), no user info, printable ASCII,
//                 <= audio::kMediaUrlMax. Metadata (title, artist, album <= kTextMax bytes,
//                 contentType <= kContentTypeMax) valid UTF-8 without control characters, never
//                 appended to the URL. New media replaces the previous one (new mediaId).
//   stop()        the media stops, the URL and metadata are dropped (Unchanged when nothing plays).
//   resume()      PLAY without new media: live media -> Unchanged; otherwise NoMedia (the URL of a
//                 finished or stopped media is not kept: signed HA URLs are one-shot).
//   leave()       the source is left: stop + clear everything (mediaId stays monotonic).
//   view(snap)    idle | connecting | playing | finished | error (+ error id, TLS reason), the metadata, the
//                 host of the URL (admin views only) and the mediaId; never the URL.
// Finite media end: audio_engine PlayKind::Media (natural EOF -> finished, no retry).
// Thread-safe (one mutex); the audio snapshot is read through the AudioPort.
#pragma once

#include <cstdint>
#include <mutex>
#include <string>

#include "audio/audio_engine.h"
#include "radio/radio_player.h"

namespace voxone::ha {

constexpr size_t kTextMax = 128;         // title / artist / album, bytes of UTF-8
constexpr size_t kContentTypeMax = 64;
constexpr size_t kHostMax = 64;          // shown host (admin), truncated

enum class State : uint8_t { Idle, Connecting, Playing, Finished, Error };
const char* stateId(State s);  // "idle", "connecting", "playing", "finished", "error"

enum class MediaCheck : uint8_t {
  Ok,
  InvalidUrl,     // not http(s)://host..., too long, spaces/control characters
  UserInfo,       // user:password@ in the URL
  InvalidText,    // a metadata field: too long, invalid UTF-8 or control characters
};
const char* mediaCheckId(MediaCheck c);

struct Media {
  std::string url;
  std::string title;
  std::string artist;
  std::string album;
  std::string contentType;  // informational (the decoder sniffs the format)
  int64_t length = -1;      // bytes, informational (-1 = unknown)
};

// Validation only (nothing changes); field receives the failing field name.
MediaCheck checkMedia(const Media& m, const char** field = nullptr);

enum class Status : uint8_t { Accepted, Unchanged, NoMedia, Busy, Unavailable, Invalid };
const char* statusId(Status s);

struct Outcome {
  Status status = Status::Unavailable;
  MediaCheck check = MediaCheck::Ok;  // Invalid: why
  const char* field = nullptr;        // Invalid: which field
  uint32_t ticket = 0;                // Accepted: audio Controller ticket
  uint32_t mediaId = 0;               // Accepted / Unchanged: the media (1, 2, ... since boot)
};

struct View {
  State state = State::Idle;
  audio::Error error = audio::Error::None;  // state error: the engine's failure
  int httpStatus = 0;
  net::TlsFailure tls = net::TlsFailure::None;  // state error: TLS reason of the failure (GEN2-27)
  uint32_t mediaId = 0;   // the current / last media (0 = none since boot)
  std::string title;      // HA metadata; title falls back to the stream's own (ICY/ID3) title
  std::string artist;
  std::string album;
  std::string host;       // host[:port] of the media URL (admin only), "" = none
  uint32_t finished = 0;  // natural ends since boot
  uint32_t errors = 0;    // media that ended in an error since boot
};

class HaSource {
 public:
  explicit HaSource(radio::AudioPort* audio) : audio_(audio) {}

  bool available() const { return audio_ != nullptr; }
  Outcome play(const Media& m);
  Outcome stop();
  Outcome resume();
  void leave();
  View view();
  bool live();  // media requested and not ended (pending, connecting, playing)

 private:
  View viewLocked(const audio::Snapshot& snap);
  void clearLocked();

  radio::AudioPort* audio_;
  std::mutex lock_;
  uint32_t mediaId_ = 0;
  uint32_t ticket_ = 0;         // ticket of the current media play (0 = none)
  uint32_t stopTicket_ = 0;     // ticket of the last stop
  uint32_t session_ = 0;        // engine session of the current media once applied (0 = unknown)
  bool active_ = false;         // a media was handed over and not stopped/left
  bool lost_ = false;           // another request replaced the media (reported as idle)
  State last_ = State::Idle;    // last reported end state (counters)
  uint32_t finished_ = 0;
  uint32_t errors_ = 0;
  std::string title_, artist_, album_, host_;
};

}  // namespace voxone::ha
