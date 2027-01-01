// I2S underrun accounting (VOX-GEN2-18). Pure, host-tested; the device wires it to the library
// hooks in pcm_hook.cpp (P11: audio_i2s_send_q_ovf from the I2S ISR, audio_process_raw_samples
// from AudioTask before every write of decoded PCM) and to connect()/stop() of the backend.
//
// The I2S channel stays enabled between sources, so "a DMA buffer went out without new data"
// (queue overflow) also happens while idle, while a source connects and after its last PCM. Only
// overflows between two PCM writes of the same source are an underrun (an audible gap inside the
// playback): they are kept pending and committed when the next PCM of that source arrives.
// Overflows before the first PCM of a source (disarmed) and after its last one (never committed)
// are dropped; the raw count keeps all of them. Gaps committed within kStartupMs of the first PCM
// of a source are also counted as start-up gaps (decoder/DMA lead still building up), so a
// steady-state underrun under load can be told from the start of a stream.
//
// GEN2-26: intentional silence is not an underrun. Every disarm() (source switch, stop, route
// change, BT pause/restart) opens a transition; the first gap committed in it (until kStartupMs
// after the next PCM) is the silence between the old and the new PCM and is counted only as a
// switch gap. This also covers the last PCM of the old source arriving after the disarm (it
// re-arms the counter and the silence up to the new source would otherwise be committed as a
// gap). gaps()/underrunBuffers() count real DMA gaps only.
//
// Threads: onOverflow() runs in the I2S ISR (IRAM-safe: inlined, atomics only), onPcm() in
// AudioTask (with a millisecond clock), disarm() in the audio control task, the getters anywhere.
#pragma once

#include <atomic>
#include <cstdint>

namespace voxone::audio {

class I2sUnderrun {
 public:
  static constexpr uint32_t kStartupMs = 3000;

  __attribute__((always_inline)) inline void onOverflow() {
    overflows_.fetch_add(1, std::memory_order_relaxed);
    pending_.fetch_add(1, std::memory_order_relaxed);
  }

  void onPcm(uint32_t nowMs) {
    uint8_t t = kOpen;
    if (transition_.compare_exchange_strong(t, kSeen, std::memory_order_acq_rel)) transitionMs_ = nowMs;
    if (!armed_.load(std::memory_order_acquire)) {
      pending_.store(0, std::memory_order_relaxed);  // first PCM of this source
      armMs_ = nowMs;
      armed_.store(true, std::memory_order_release);
      return;
    }
    const uint32_t n = pending_.exchange(0, std::memory_order_relaxed);
    if (transition_.load(std::memory_order_acquire) == kSeen) {
      if (n != 0) {
        switchBuffers_.fetch_add(n, std::memory_order_relaxed);
        switchGaps_.fetch_add(1, std::memory_order_relaxed);
        t = kSeen;
        transition_.compare_exchange_strong(t, kNone, std::memory_order_acq_rel);
        return;
      }
      if (nowMs - transitionMs_ >= kStartupMs) {
        t = kSeen;
        transition_.compare_exchange_strong(t, kNone, std::memory_order_acq_rel);
      }
    }
    if (n != 0) {
      buffers_.fetch_add(n, std::memory_order_relaxed);
      gaps_.fetch_add(1, std::memory_order_relaxed);
      if (nowMs - armMs_ < kStartupMs) {
        startupBuffers_.fetch_add(n, std::memory_order_relaxed);
        startupGaps_.fetch_add(1, std::memory_order_relaxed);
      }
    }
  }

  // A new source is being opened or the current one stopped.
  void disarm() {
    transition_.store(kOpen, std::memory_order_release);
    armed_.store(false, std::memory_order_release);
  }

  uint32_t overflows() const { return overflows_.load(std::memory_order_relaxed); }  // raw, also idle
  uint32_t underrunBuffers() const { return buffers_.load(std::memory_order_relaxed); }
  uint32_t gaps() const { return gaps_.load(std::memory_order_relaxed); }
  // Part of the above committed within kStartupMs of the first PCM of a source.
  uint32_t startupBuffers() const { return startupBuffers_.load(std::memory_order_relaxed); }
  uint32_t startupGaps() const { return startupGaps_.load(std::memory_order_relaxed); }
  // Intentional silence at a source switch / stop / pause (not in gaps()).
  uint32_t switchBuffers() const { return switchBuffers_.load(std::memory_order_relaxed); }
  uint32_t switchGaps() const { return switchGaps_.load(std::memory_order_relaxed); }

 private:
  std::atomic<uint32_t> overflows_{0};
  std::atomic<uint32_t> pending_{0};
  std::atomic<bool> armed_{false};
  std::atomic<uint32_t> buffers_{0};
  std::atomic<uint32_t> gaps_{0};
  std::atomic<uint32_t> startupBuffers_{0};
  std::atomic<uint32_t> startupGaps_{0};
  std::atomic<uint32_t> switchBuffers_{0};
  std::atomic<uint32_t> switchGaps_{0};
  static constexpr uint8_t kNone = 0, kOpen = 1, kSeen = 2;  // transition: none / disarmed / PCM after it
  std::atomic<uint8_t> transition_{kNone};
  uint32_t armMs_ = 0;         // AudioTask only
  uint32_t transitionMs_ = 0;  // AudioTask only: first PCM after the last disarm
};

}  // namespace voxone::audio
