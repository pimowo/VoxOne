// Strong definitions of audioI2S's weak hooks. Kept in their own translation unit without
// Audio.h: the header declares the hooks weak, which would make a definition after it weak too.
//  - audio_process_raw_samples (AudioTask, decoded PCM before volume): counts frames (progress
//    signal for the stream watchdog) and commits pending I2S underruns (i2s_underrun.h).
//  - audio_i2s_send_q_ovf (P11, I2S ISR, IRAM-safe): one call per DMA buffer sent without new
//    data. No other work in the audio path.
//  - bench image only (VOXONE_BENCH_AUDIO_CONTROL, M4f level measurement `VXBT1 level`): the peak
//    of the samples before (audio_process_raw_samples) and after the volume stage
//    (audio_process_i2s), in 16-bit units, per channel, since the last read.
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

#if defined(VOXONE_BENCH_AUDIO_CONTROL) && VOXONE_BENCH_AUDIO_CONTROL
namespace voxone::audio {
std::atomic<uint32_t> gBenchPeak[4];  // in L, in R, out L, out R (AudioTask writes, console exchanges)
}  // namespace voxone::audio

namespace {

void notePeaks(const int32_t* buff, int words, std::atomic<uint32_t>* acc) {
  uint32_t l = 0, r = 0;
  for (int i = 0; i + 1 < words; i += 2) {
    const int32_t a = buff[i] >> 16, b = buff[i + 1] >> 16;
    const uint32_t ma = static_cast<uint32_t>(a < 0 ? -a : a), mb = static_cast<uint32_t>(b < 0 ? -b : b);
    if (ma > l) l = ma;
    if (mb > r) r = mb;
  }
  for (int c = 0; c < 2; ++c) {
    const uint32_t v = c == 0 ? l : r;
    uint32_t old = acc[c].load(std::memory_order_relaxed);
    while (v > old && !acc[c].compare_exchange_weak(old, v, std::memory_order_relaxed)) {
    }
  }
}

}  // namespace

void audio_process_i2s(int32_t* buff, int16_t words, bool* /*continueI2S*/) {
  if (words > 0) notePeaks(buff, words, &voxone::audio::gBenchPeak[2]);
}
#endif

void audio_process_raw_samples(int32_t* buff, int16_t frames) {
  if (frames <= 0) return;
#if defined(VOXONE_BENCH_AUDIO_CONTROL) && VOXONE_BENCH_AUDIO_CONTROL
  notePeaks(buff, frames, &voxone::audio::gBenchPeak[0]);  // the library passes words (L, R interleaved)
#else
  (void)buff;
#endif
  voxone::audio::gPcmFrames.fetch_add(static_cast<uint32_t>(frames), std::memory_order_relaxed);
  voxone::audio::gI2sUnderrun.onPcm(static_cast<uint32_t>(esp_timer_get_time() / 1000));
}
