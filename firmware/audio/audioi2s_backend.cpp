#include "audio/audioi2s_backend.h"

#include <Audio.h>
#include <freertos/FreeRTOS.h>

#include <atomic>
#include <cstdlib>
#include <cstring>

#include "audio/audio_engine.h"

namespace voxone::audio {

// Decoded PCM frames (progress signal); incremented by the raw-sample hook in pcm_hook.cpp.
std::atomic<uint32_t> gPcmFrames{0};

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
  bool unsupported = false;
  bool timeout = false;
  char error[kErrorMax] = {};
  uint32_t errorSeq = 0;
} gShared;

void copyText(char* dst, size_t size, const char* src) {
  size_t n = 0;
  for (; src[n] != '\0' && n + 1 < size; ++n) dst[n] = src[n];
  dst[n] = '\0';
}

bool contains(const char* text, const char* needle) { return std::strstr(text, needle) != nullptr; }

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
      char safe[kErrorMax];
      redactText(text, safe, sizeof(safe));
      const bool unsupported = contains(text, "not supported") || contains(text, "unsupported");
      const bool timeout = contains(text, "timeout");
      portENTER_CRITICAL(&gMux);
      gShared.unsupported = gShared.unsupported || unsupported;
      gShared.timeout = gShared.timeout || timeout;
      std::memcpy(gShared.error, safe, sizeof(safe));
      ++gShared.errorSeq;
      portEXIT_CRITICAL(&gMux);
      return;
    }
    default:
      return;  // info/id3/lyrics/...: not needed in M3a (and may contain the URL)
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
  portENTER_CRITICAL(&gMux);
  gShared.httpStatus = 0;
  gShared.unsupported = false;
  gShared.timeout = false;
  gShared.vuLeft = gShared.vuRight = 0;
  gShared.title[0] = gShared.station[0] = '\0';
  portEXIT_CRITICAL(&gMux);
  return gAudio->connecttohost(url);
}

void AudioI2sBackend::stop() {
  if (gAudio != nullptr) gAudio->stopSong();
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
  out.bitrate = gAudio->getBitRate();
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
  out.unsupported = gShared.unsupported;
  out.timeout = gShared.timeout;
  portEXIT_CRITICAL(&gMux);
}

}  // namespace voxone::audio
