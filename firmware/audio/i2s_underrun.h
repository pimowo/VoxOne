// I2S underrun accounting (VOX-GEN2-18). Pure, host-tested; the device wires it to the library
// hooks in pcm_hook.cpp (P11: audio_i2s_send_q_ovf from the I2S ISR, audio_process_raw_samples
// from AudioTask before every write of decoded PCM) and to connect()/stop() of the backend.
//
// The I2S channel stays enabled between sources, so "a DMA buffer went out without new data"
// (queue overflow) also happens while idle, while a source connects and after its last PCM. Only
// overflows between two PCM writes of the same source are an underrun (an audible gap inside the
// playback): they are kept pending and committed when the next PCM of that source arrives.
// Overflows before the first PCM of a source (disarmed) and after its last one (never committed)
// are dropped; the raw count keeps all of them.
//
// Threads: onOverflow() runs in the I2S ISR (IRAM-safe: inlined, atomics only), onPcm() in
// AudioTask, disarm() in the audio control task, the getters anywhere.
#pragma once

#include <atomic>
#include <cstdint>

namespace voxone::audio {

class I2sUnderrun {
 public:
  __attribute__((always_inline)) inline void onOverflow() {
    overflows_.fetch_add(1, std::memory_order_relaxed);
    pending_.fetch_add(1, std::memory_order_relaxed);
  }

  void onPcm() {
    if (!armed_.load(std::memory_order_acquire)) {
      pending_.store(0, std::memory_order_relaxed);  // first PCM of this source
      armed_.store(true, std::memory_order_release);
      return;
    }
    const uint32_t n = pending_.exchange(0, std::memory_order_relaxed);
    if (n != 0) {
      buffers_.fetch_add(n, std::memory_order_relaxed);
      gaps_.fetch_add(1, std::memory_order_relaxed);
    }
  }

  // A new source is being opened or the current one stopped.
  void disarm() { armed_.store(false, std::memory_order_release); }

  uint32_t overflows() const { return overflows_.load(std::memory_order_relaxed); }  // raw, also idle
  uint32_t underrunBuffers() const { return buffers_.load(std::memory_order_relaxed); }
  uint32_t gaps() const { return gaps_.load(std::memory_order_relaxed); }

 private:
  std::atomic<uint32_t> overflows_{0};
  std::atomic<uint32_t> pending_{0};
  std::atomic<bool> armed_{false};
  std::atomic<uint32_t> buffers_{0};
  std::atomic<uint32_t> gaps_{0};
};

}  // namespace voxone::audio
