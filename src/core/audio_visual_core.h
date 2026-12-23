#ifndef VOXONE_AUDIO_VISUAL_CORE_H
#define VOXONE_AUDIO_VISUAL_CORE_H

#include <atomic>
#include <stdint.h>

namespace voxone { namespace audio_visual {

enum class Stream : uint8_t { Local, Bluetooth };
constexpr unsigned kSpectrumSamples = 1024;
constexpr unsigned kSpectrumBands = 12;
// L0 FFT passbands. Keep display labels tied to the bins used by spectrum().
constexpr uint16_t kSpectrumEdges[kSpectrumBands + 1] = {
    63, 100, 160, 250, 400, 630, 1000, 1600, 2500,
    4000, 5600, 7000, 9500};
inline uint16_t spectrumBandCenterHz(uint32_t inputRate, unsigned band) {
  if (inputRate < 16000 || band >= kSpectrumBands) return 0;
  unsigned first = 0, last = 0;
  for (unsigned bin = 1; bin < kSpectrumSamples / 2; ++bin) {
    const uint64_t scaled = static_cast<uint64_t>(inputRate) * bin;
    if (scaled < 2u * kSpectrumEdges[band] * kSpectrumSamples ||
        scaled >= 2u * kSpectrumEdges[band + 1] * kSpectrumSamples) continue;
    if (!first) first = bin;
    last = bin;
  }
  if (!first) return 0;
  return static_cast<uint16_t>((static_cast<uint64_t>(inputRate) *
                                (first + last) + 2u * kSpectrumSamples) /
                               (4u * kSpectrumSamples));
}
constexpr uint32_t kFreshMs = 150;
// Audio::playSample reserves 6 dB before EQ; the tap sees that PCM, not the
// decoder's full-scale samples. BT RX has no such half-scale stage here.
constexpr uint16_t kLocalPcmFullScale = 16384;
constexpr uint16_t kBluetoothPcmFullScale = 32768;
constexpr uint16_t pcmFullScale(Stream source) {
  return source == Stream::Local ? kLocalPcmFullScale
                                 : kBluetoothPcmFullScale;
}
inline uint16_t windowFramesForRate(uint32_t rate) {
  if (!rate) return 1024;
  const uint32_t frames = rate / 33; // approximately 30 ms
  return static_cast<uint16_t>(frames < 160 ? 160 :
                               frames > 6000 ? 6000 : frames);
}
#if defined(VOXONE_PROFILE_L0) && VOXONE_PROFILE_L0
constexpr unsigned kTapStorageSamples = kSpectrumSamples;
#else
constexpr unsigned kTapStorageSamples = 1;
#endif

// One producer per stream (AudioTask or BT RX), one DisplayTask consumer.
// Sampling performs no allocation, locks or trigonometry on the audio path.
class PcmTap {
 public:
  void push(int16_t left, int16_t right, uint32_t nowMs,
            uint16_t windowFrames = 1024);
  void pushInterleaved(const int16_t* stereo, unsigned frames, uint32_t nowMs,
                       uint32_t inputRate);
  bool peak(uint32_t nowMs, uint16_t& left, uint16_t& right) const;
  bool spectrum(uint32_t nowMs, uint32_t inputRate,
                uint8_t out[kSpectrumBands],
                uint16_t fullScale = kBluetoothPcmFullScale) const;

 private:
  std::atomic<int16_t> samplesLeft_[kTapStorageSamples]{};
  std::atomic<int16_t> samplesRight_[kTapStorageSamples]{};
  std::atomic<uint32_t> written_{0};
  std::atomic<uint32_t> lastMs_{0};
  std::atomic<bool> hasPeak_{false};
  std::atomic<uint16_t> peakLeft_{0}, peakRight_{0};
  uint16_t pendingLeft_ = 0, pendingRight_ = 0;
  uint16_t windowFrames_ = 0;
  uint8_t decimate_ = 0;
};

PcmTap& tap(Stream source);

// DisplayTask only. Same timing and scale for every renderer, independent of FPS.
class VuBallistics {
 public:
  void reset();
  void update(bool active, bool fresh, Stream source, uint16_t left,
              uint16_t right, uint32_t nowMs, uint8_t& outLeft,
              uint8_t& outRight);
 private:
  Stream source_ = Stream::Local;
  uint32_t lastMs_ = 0;
  float left_ = 0, right_ = 0;
  bool initialized_ = false;
};

VuBallistics& displayVu();
uint8_t normalizePeak(uint16_t peak,
                      uint16_t fullScale = kBluetoothPcmFullScale);

}} // namespace voxone::audio_visual
#endif
