// Device-only adapter over ESP32-audioI2S 4.0.1 + P0-P10 (third_party/, materialised at build
// time by scripts/audio_patchset.py). Thin and explicit: the library object never leaves the .cpp.
//
// Threading: every method is called from the AudioService task only. The library's own
// AudioTask (decode + I2S, stack AUDIO_TASK_STACK_SIZE from P1) runs on `taskCore`. Library
// events arrive mostly through loop() (same task); error logs may come from AudioTask, so the
// callback only copies small values under a spinlock and never blocks or prints.
#pragma once

#include <cstddef>
#include <cstdint>

#include "audio/audio_backend.h"
#include "board/board.h"

namespace voxone::audio {

class AudioI2sBackend final : public AudioBackend {
 public:
  // Creates the library object, configures I2S (PCM5102A: BCLK/LRCK/DOUT) and starts AudioTask.
  bool begin(const I2sOut& pins, uint8_t taskCore);
  // Network read and event delivery; call every few milliseconds.
  void loop();
  // Lifetime minimum of free AudioTask stack in bytes (ESP-IDF stacks are byte-addressed).
  uint32_t audioTaskStackFree() const;
  // Latest library error log, redacted (no URLs/paths); returns its sequence number (0 = none).
  uint32_t lastLibraryError(char* out, size_t outSize) const;

  bool connect(const char* url) override;
  void stop() override;
  void setVolume(uint8_t percent) override;
  void status(BackendStatus& out) override;
};

}  // namespace voxone::audio
