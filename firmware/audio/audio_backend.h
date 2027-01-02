// Seam between the audio engine (pure, host-tested) and the decoder library adapter
// (audio/audioi2s_backend, device only). All calls come from one task (AudioService).
#pragma once

#include <cstddef>
#include <cstdint>

#include "net/tls_policy.h"

namespace voxone::audio {

constexpr size_t kTextMax = 64;  // metadata kept for status/API (truncated, NUL-terminated)

// What the backend observed since the last connect(); read by the engine on every tick.
struct BackendStatus {
  bool running = false;     // library still has a source open
  uint32_t pcmFrames = 0;   // monotonic count of decoded PCM frames (progress signal)
  // Monotonic I2S output counters (hard signal from the I2S ISR, library patch P11):
  uint32_t i2sUnderrunBuffers = 0;  // DMA buffers sent without new data inside playback of a source
  uint32_t i2sUnderrunGaps = 0;     // contiguous runs of such buffers (audible gaps)
  uint32_t i2sStartupBuffers = 0;   // ... of them within the first 3 s of a source (start-up)
  uint32_t i2sStartupGaps = 0;
  uint32_t i2sSwitchBuffers = 0;    // GEN2-26: intentional silence at a switch/stop/pause (not above)
  uint32_t i2sSwitchGaps = 0;
  uint32_t i2sOverflows = 0;        // every DMA buffer sent without new data (also idle / after EOF)
  uint32_t i2sBufferFrames = 0;     // frames per DMA buffer (underrun frames = buffers * this)
  uint32_t i2sWriteWaits = 0;      // monotonic: I2S backpressure notices of the library (GEN2-27, not errors)
  uint32_t libraryReconnects = 0;  // monotonic: the library's own "Stream lost -> reconnect"
  uint32_t bitrate = 0;     // bit/s as reported by the decoder, 0 = unknown
  uint32_t sampleRate = 0;
  uint8_t channels = 0;
  uint8_t bitsPerSample = 0;
  uint32_t bufferFilled = 0;  // bytes waiting in the library input buffer (network -> decoder)
  uint32_t bufferSize = 0;    // size of that buffer
  uint8_t vuLeft = 0;       // 0..255, library VU meter
  uint8_t vuRight = 0;
  char codec[8] = {};       // "MP3", "AAC", ... ("" = none yet)
  char title[kTextMax] = {};    // ICY stream title
  char station[kTextMax] = {};  // ICY station name
  // Failure hints collected from library events since the last connect().
  int httpStatus = 0;       // error status from the server (library: status > 310)
  bool unsupportedContent = false;  // non-audio Content-Type (P10 log "unsupported content type")
  bool unsupported = false; // codec / container not supported
  bool timeout = false;     // header or data timeout reported by the library
  // GEN2-27: refusal / failure of the last TLS connect of this source (library P14, audio_tls_esp):
  // a certificate verdict, time_unavailable (no clock), handshake or no_memory; None = no TLS issue.
  net::TlsFailure tls = net::TlsFailure::None;
};

class AudioBackend {
 public:
  virtual ~AudioBackend() = default;
  // Opens an HTTP(S) source; false when the request could not be sent (DNS, TCP, TLS). Events
  // of a previous source must not leak into the new one (the adapter drains them first).
  virtual bool connect(const char* url) = 0;
  virtual void stop() = 0;
  virtual void setVolume(uint8_t percent) = 0;  // 0..100
  virtual void status(BackendStatus& out) = 0;
};

}  // namespace voxone::audio
