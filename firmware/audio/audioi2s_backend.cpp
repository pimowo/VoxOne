#include "audio/audioi2s_backend.h"

#include <Audio.h>
#include <freertos/FreeRTOS.h>

#include <atomic>
#include <cstdlib>
#include <cstring>

#include "audio/audio_engine.h"
#include "audio/audio_tls_esp.h"
#include "audio/i2s_underrun.h"
#include "audio/library_log.h"

namespace voxone::audio {

// Decoded PCM frames (progress signal); incremented by the raw-sample hook in pcm_hook.cpp.
std::atomic<uint32_t> gPcmFrames{0};
// I2S underrun accounting (i2s_underrun.h; hooks in pcm_hook.cpp, P11). connect() and stop()
// disarm it; the first PCM of the next source re-arms it.
I2sUnderrun gI2sUnderrun;

namespace {

constexpr uint8_t kVolumeSteps = 100;  // volume in percent, 1:1 to the library scale
constexpr size_t kErrorMax = 96;

Audio* gAudio = nullptr;
portMUX_TYPE gMux = portMUX_INITIALIZER_UNLOCKED;

// Written by the library callback, read by status(); guarded by gMux (copies only).
struct Shared {
  uint8_t vuLeft = 0;
  uint8_t vuRight = 0;
  char title[kTextMax] = {};
  char station[kTextMax] = {};
  int httpStatus = 0;
  bool unsupportedContent = false;
  bool unsupported = false;
  bool timeout = false;
  char error[kErrorMax] = {};
  uint32_t errorSeq = 0;
  uint32_t libraryReconnects = 0;
  uint32_t i2sWriteWaits = 0;  // GEN2-27: I2S backpressure notices (library_log.h), not errors
} gShared;

void copyText(char* dst, size_t size, const char* src) {
  size_t n = 0;
  for (; src[n] != '\0' && n + 1 < size; ++n) dst[n] = src[n];
  dst[n] = '\0';
}

void onInfo(Audio::msg_t m) {
  const char* text = m.msg ? m.msg : "";
  switch (m.e) {
    case Audio::evt_vu:
      if (m.vec1.size() >= 2) {
        portENTER_CRITICAL(&gMux);
        gShared.vuLeft = static_cast<uint8_t>(m.vec1[0]);
        gShared.vuRight = static_cast<uint8_t>(m.vec1[1]);
        portEXIT_CRITICAL(&gMux);
      }
      return;
    case Audio::evt_streamtitle: {
      // HTTP errors arrive as a stream title "HTTP/1.1 404 Not Found" (parseHeaderLine).
      if (std::strncmp(text, "HTTP/", 5) == 0 && std::strlen(text) > 9) {
        const int code = std::atoi(text + 9);
        portENTER_CRITICAL(&gMux);
        gShared.httpStatus = code;
        portEXIT_CRITICAL(&gMux);
        return;
      }
      char t[kTextMax];
      copyText(t, sizeof(t), text);
      portENTER_CRITICAL(&gMux);
      std::memcpy(gShared.title, t, sizeof(t));
      portEXIT_CRITICAL(&gMux);
      return;
    }
    case Audio::evt_name: {
      char t[kTextMax];
      copyText(t, sizeof(t), text);
      portENTER_CRITICAL(&gMux);
      std::memcpy(gShared.station, t, sizeof(t));
      portEXIT_CRITICAL(&gMux);
      return;
    }
    case Audio::evt_log: {
      if (m.s == nullptr || std::strcmp(m.s, "LOGE") != 0) return;
      // P10 turns the library's HTML/unknown Content-Type notices into a LOGE text too.
      const LibraryLogHint hint = classifyLibraryLog(text);
      if (hint.i2sWriteWait) {  // backpressure below ~25.6 kHz: counted, not an error (library_log.h)
        portENTER_CRITICAL(&gMux);
        ++gShared.i2sWriteWaits;
        portEXIT_CRITICAL(&gMux);
        return;
      }
      char safe[kErrorMax];
      redactText(text, safe, sizeof(safe));
      portENTER_CRITICAL(&gMux);
      gShared.unsupportedContent = gShared.unsupportedContent || hint.unsupportedContent;
      gShared.unsupported = gShared.unsupported || hint.unsupported;
      gShared.timeout = gShared.timeout || hint.timeout;
      std::memcpy(gShared.error, safe, sizeof(safe));
      ++gShared.errorSeq;
      portEXIT_CRITICAL(&gMux);
      return;
    }
    case Audio::evt_info:
      // Only counted: the library reconnects on its own after ~10 s of a starving buffer
      // (streamDetection). Other info texts are dropped (they may contain the URL).
      if (std::strncmp(text, "Stream lost", 11) == 0) {
        portENTER_CRITICAL(&gMux);
        ++gShared.libraryReconnects;
        portEXIT_CRITICAL(&gMux);
      }
      return;
    default:
      return;  // id3/lyrics/...: not needed (and may contain the URL)
  }
}

}  // namespace

bool AudioI2sBackend::begin(const I2sOut& pins, uint8_t taskCore) {
  if (gAudio != nullptr) return false;
  gAudio = new Audio();
  Audio::audio_info_callback = onInfo;
  gAudio->settings.VU_LEVEL = true;  // 4.0.x: VU events are off by default
  gAudio->setVolumeSteps(kVolumeSteps);
  gAudio->setVolume(0);
  const bool ok = gAudio->setPinout(static_cast<uint8_t>(pins.bclk), static_cast<uint8_t>(pins.lrck),
                                    static_cast<uint8_t>(pins.dout));  // also starts AudioTask on core 0
  if (taskCore != 0) gAudio->setAudioTaskCore(taskCore);
  return ok;
}

void AudioI2sBackend::loop() {
  if (gAudio != nullptr) gAudio->loop();
}

uint32_t AudioI2sBackend::audioTaskStackFree() const { return gAudio ? gAudio->getHighWatermark() : 0; }

uint32_t AudioI2sBackend::lastLibraryError(char* out, size_t outSize) const {
  portENTER_CRITICAL(&gMux);
  const uint32_t seq = gShared.errorSeq;
  char copy[kErrorMax];
  std::memcpy(copy, gShared.error, sizeof(copy));
  portEXIT_CRITICAL(&gMux);
  copyText(out, outSize, copy);
  return seq;
}

bool AudioI2sBackend::connect(const char* url) {
  if (gAudio == nullptr) return false;
  // Close the previous source and deliver its queued events now, so that none of them is
  // attributed to the new source after the hints are cleared below. Disarmed before stopSong
  // as well: the silence after the old source's last PCM is a switch, not an underrun.
  gI2sUnderrun.disarm();
  gAudio->stopSong();
  gAudio->loop();
  gI2sUnderrun.disarm();
  portENTER_CRITICAL(&gMux);
  gShared.httpStatus = 0;
  gShared.unsupportedContent = false;
  gShared.unsupported = false;
  gShared.timeout = false;
  gShared.vuLeft = gShared.vuRight = 0;
  gShared.title[0] = gShared.station[0] = '\0';
  portEXIT_CRITICAL(&gMux);
  tls::clearHint();  // GEN2-27: TLS verdicts of the previous source do not belong to this one
  return gAudio->connecttohost(url);
}

void AudioI2sBackend::stop() {
  gI2sUnderrun.disarm();
  if (gAudio != nullptr) gAudio->stopSong();
  gI2sUnderrun.disarm();
}

void AudioI2sBackend::setVolume(uint8_t percent) {
  if (gAudio != nullptr) gAudio->setVolume(percent > kVolumeSteps ? kVolumeSteps : percent);
}

void AudioI2sBackend::status(BackendStatus& out) {
  if (gAudio == nullptr) {
    out = BackendStatus{};
    return;
  }
  out.running = gAudio->isRunning();
  // The library queues info events and delivers them at the start of the next loop(); a source
  // stopped by the header parser ("HTTP/1.1 404 ...") is already not running while its event
  // still waits. Drain the queue now (same task as loop(); with no source loop() only delivers
  // events) so the failure hints below are complete when the engine sees running == false.
  if (!out.running) gAudio->loop();
  out.pcmFrames = gPcmFrames.load(std::memory_order_relaxed);
  out.i2sUnderrunBuffers = gI2sUnderrun.underrunBuffers();
  out.i2sUnderrunGaps = gI2sUnderrun.gaps();
  out.i2sStartupBuffers = gI2sUnderrun.startupBuffers();
  out.i2sStartupGaps = gI2sUnderrun.startupGaps();
  out.i2sSwitchBuffers = gI2sUnderrun.switchBuffers();
  out.i2sSwitchGaps = gI2sUnderrun.switchGaps();
  out.i2sOverflows = gI2sUnderrun.overflows();
  out.i2sBufferFrames = gAudio->settings.DMA_FRAME_NUM;
  out.bitrate = gAudio->getBitRate();
  // Same task as loop(), which fills the input buffer (diagnostics: drop/stall measurements).
  out.bufferFilled = gAudio->inBufferFilled();
  out.bufferSize = gAudio->getInBufferSize();
  out.sampleRate = gAudio->getSampleRate();
  out.channels = gAudio->getChannels();
  out.bitsPerSample = gAudio->getBitsPerSample();
  copyText(out.codec, sizeof(out.codec), gAudio->getCodec() != 0 ? gAudio->getCodecname() : "");
  portENTER_CRITICAL(&gMux);
  out.vuLeft = gShared.vuLeft;
  out.vuRight = gShared.vuRight;
  std::memcpy(out.title, gShared.title, sizeof(out.title));
  std::memcpy(out.station, gShared.station, sizeof(out.station));
  out.httpStatus = gShared.httpStatus;
  out.unsupportedContent = gShared.unsupportedContent;
  out.libraryReconnects = gShared.libraryReconnects;
  out.i2sWriteWaits = gShared.i2sWriteWaits;
  out.unsupported = gShared.unsupported;
  out.timeout = gShared.timeout;
  out.tls = tls::hint();
  portEXIT_CRITICAL(&gMux);
}

}  // namespace voxone::audio
