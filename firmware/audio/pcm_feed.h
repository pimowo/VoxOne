// External PCM feed (VOX-GEN2-25, M4f): VoxOneBT over I2S1 RX into the library's playChunk()
// path (ESP32-audioI2S patch P13, audio_external_pcm). Pure C++, host-tested (test/test_bt); the
// device glue (audio/bt_rx_esp.cpp) reads the I2S1 RX DMA and calls push()/pull() from AudioTask
// only, so nothing here needs a lock.
//
// VoxOneBT is the I2S master, MAIN's DAC runs from its own clock: the two rates differ by the
// crystals' tolerance (tens of ppm). A fixed buffer would slowly run dry or overflow, so the feed
// keeps the samples queued in the library (SamplesBuff, behind the full DMA ring) near a target:
//   - start and after every gap (no RX data for gapMs, e.g. PAUSE on the phone): nothing goes out
//     until primeFrames are held = the DMA ring (it fills first, P12) + the target. The caller
//     disarms the underrun counter at such a start (takeRestart), so a pause is not an underrun;
//   - steady state: level = held + queued frames; above target + band one frame is dropped,
//     below target - band one frame is repeated, at most once per correctEveryFrames output frames
//     (single-frame steps of ~21 us, far below audibility; capacity >> crystal drift);
//   - the holding ring is bounded: on overflow the oldest frames are dropped and counted.
// 16-bit stereo input (L, R interleaved) becomes the library's 32-bit words (sample << 16).
#pragma once

#include <cstddef>
#include <cstdint>

namespace voxone::audio {

struct PcmFeedConfig {
  uint32_t dmaFrames = 15 * 256;     // DMA ring ahead of SamplesBuff (library: DMA_DESC_NUM-1 buffers)
  uint32_t targetMs = 40;            // queued in SamplesBuff behind the DMA ring
  uint32_t bandMs = 10;              // no correction inside target +- band
  uint32_t gapMs = 60;               // RX silence that ends a stream burst
  uint32_t correctEveryFrames = 480; // at most one drop / repeat per this many output frames
};

struct PcmFeedStats {
  uint64_t inFrames = 0;      // frames received
  uint64_t outFrames = 0;     // frames handed to the library
  uint32_t overflowFrames = 0;  // dropped because the holding ring was full
  uint32_t drops = 0;         // level correction: frame skipped
  uint32_t repeats = 0;       // level correction: frame repeated
  uint32_t starts = 0;        // stream starts (first burst, after a gap or a reset)
  uint32_t gaps = 0;          // bursts ended by RX silence
  uint32_t starved = 0;       // pulls while streaming with nothing held and nothing queued
};

class PcmFeed {
 public:
  // storage: frameCapacity stereo frames (2 * int16 each), owned by the caller.
  PcmFeed(int16_t* storage, size_t frameCapacity, PcmFeedConfig cfg = {});

  void reset(uint32_t sampleRate);  // new stream: empty, priming; rate 0 = off
  void push(const int16_t* interleaved, size_t frames, uint32_t nowMs);
  // Up to maxWords 32-bit words (even) for the library; queuedWords = SamplesBuff level.
  size_t pull(int32_t* out, size_t maxWords, size_t queuedWords, uint32_t nowMs);
  bool takeRestart();  // a stream (re)started since the last call: disarm the underrun counter

  uint32_t sampleRate() const { return rate_; }
  size_t held() const { return count_; }
  bool priming() const { return priming_; }
  uint32_t primeFrames() const { return cfg_.dmaFrames + framesFor(cfg_.targetMs); }
  const PcmFeedStats& stats() const { return stats_; }

 private:
  uint32_t framesFor(uint32_t ms) const { return static_cast<uint32_t>(static_cast<uint64_t>(rate_) * ms / 1000u); }
  void dropOldest(size_t n);

  int16_t* buf_;
  size_t cap_;
  PcmFeedConfig cfg_;
  size_t head_ = 0;   // oldest frame
  size_t count_ = 0;  // frames held
  uint32_t rate_ = 0;
  bool priming_ = true;
  bool streaming_ = false;   // a burst is in progress (data seen within gapMs)
  bool restart_ = false;
  uint32_t lastPushMs_ = 0;
  uint32_t sinceCorrection_ = 0;
  PcmFeedStats stats_;
};

}  // namespace voxone::audio
