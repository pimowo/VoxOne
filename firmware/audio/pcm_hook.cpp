// Strong definition of audioI2S's weak raw-sample hook (called from AudioTask with decoded PCM,
// before volume). Kept in its own translation unit without Audio.h: the header declares the
// hook weak, which would make a definition after it weak too. Counts frames only (progress
// signal for the stream watchdog); no other work in the audio path.
#include <atomic>
#include <cstdint>

namespace voxone::audio {
extern std::atomic<uint32_t> gPcmFrames;
}

void audio_process_raw_samples(int32_t* /*buff*/, int16_t frames) {
  if (frames > 0) voxone::audio::gPcmFrames.fetch_add(static_cast<uint32_t>(frames), std::memory_order_relaxed);
}
