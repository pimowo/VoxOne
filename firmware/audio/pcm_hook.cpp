// Strong definitions of audioI2S's weak hooks. Kept in their own translation unit without
// Audio.h: the header declares the hooks weak, which would make a definition after it weak too.
//  - audio_process_raw_samples (AudioTask, decoded PCM before volume): counts frames (progress
//    signal for the stream watchdog) and commits pending I2S underruns (i2s_underrun.h).
//  - audio_i2s_send_q_ovf (P11, I2S ISR, IRAM-safe): one call per DMA buffer sent without new
//    data. No other work in the audio path.
#include <esp_attr.h>
#include <esp_timer.h>

#include <atomic>
#include <cstdint>

#include "audio/i2s_underrun.h"

namespace voxone::audio {
extern std::atomic<uint32_t> gPcmFrames;
extern I2sUnderrun gI2sUnderrun;
}  // namespace voxone::audio

void IRAM_ATTR audio_i2s_send_q_ovf() { voxone::audio::gI2sUnderrun.onOverflow(); }

void audio_process_raw_samples(int32_t* /*buff*/, int16_t frames) {
  if (frames <= 0) return;
  voxone::audio::gPcmFrames.fetch_add(static_cast<uint32_t>(frames), std::memory_order_relaxed);
  voxone::audio::gI2sUnderrun.onPcm(static_cast<uint32_t>(esp_timer_get_time() / 1000));
}
