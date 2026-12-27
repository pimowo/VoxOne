// Strong definitions of audioI2S's weak hooks. Kept in their own translation unit without
// Audio.h: the header declares the hooks weak, which would make a definition after it weak too.
//  - audio_process_raw_samples (AudioTask, decoded PCM before volume): counts frames (progress
//    signal for the stream watchdog) and commits pending I2S underruns (below).
//  - audio_i2s_send_q_ovf (P11, I2S ISR): one call per DMA buffer sent without new data.
// The channel stays enabled between sources, so overflows also arrive while idle and after the
// end of a source. They count as an underrun only when the same source writes PCM again after
// them (a gap inside playback); overflows before the first PCM of a source (connect/start-up)
// and after its last PCM are dropped. No other work in the audio path.
#include <esp_attr.h>

#include <atomic>
#include <cstdint>

namespace voxone::audio {
extern std::atomic<uint32_t> gPcmFrames;
extern std::atomic<uint32_t> gI2sOverflows;
extern std::atomic<uint32_t> gI2sOverflowsPending;
extern std::atomic<bool> gI2sArmed;
extern std::atomic<uint32_t> gI2sUnderrunBuffers;
extern std::atomic<uint32_t> gI2sUnderrunGaps;
}  // namespace voxone::audio

void IRAM_ATTR audio_i2s_send_q_ovf() {
  voxone::audio::gI2sOverflows.fetch_add(1, std::memory_order_relaxed);
  voxone::audio::gI2sOverflowsPending.fetch_add(1, std::memory_order_relaxed);
}

void audio_process_raw_samples(int32_t* /*buff*/, int16_t frames) {
  using namespace voxone::audio;
  if (frames <= 0) return;
  gPcmFrames.fetch_add(static_cast<uint32_t>(frames), std::memory_order_relaxed);
  if (!gI2sArmed.load(std::memory_order_acquire)) {
    gI2sOverflowsPending.store(0, std::memory_order_relaxed);  // first PCM of this source
    gI2sArmed.store(true, std::memory_order_release);
    return;
  }
  const uint32_t pending = gI2sOverflowsPending.exchange(0, std::memory_order_relaxed);
  if (pending != 0) {
    gI2sUnderrunBuffers.fetch_add(pending, std::memory_order_relaxed);
    gI2sUnderrunGaps.fetch_add(1, std::memory_order_relaxed);
  }
}
