#include "audio_visual_core.h"

#include <math.h>
#include <string.h>

namespace voxone { namespace audio_visual {
namespace {
PcmTap localTap;
PcmTap bluetoothTap;
VuBallistics vu;
constexpr float kPi = 3.14159265358979323846f;
#if defined(VOXONE_PROFILE_L0) && VOXONE_PROFILE_L0
// Twelve contiguous bands, measured from all FFT bins in each band.
// One DisplayTask consumer; static storage avoids a large stack frame.
float fftReal[kSpectrumSamples], fftImag[kSpectrumSamples];
#endif
uint16_t magnitude(int16_t value) {
  return value == INT16_MIN ? 32768 : static_cast<uint16_t>(value < 0 ? -value : value);
}
}

PcmTap& tap(Stream source) {
  return source == Stream::Bluetooth ? bluetoothTap : localTap;
}
VuBallistics& displayVu() { return vu; }

void PcmTap::push(int16_t left, int16_t right, uint32_t nowMs,
                  uint16_t windowFrames) {
  const uint16_t l = magnitude(left), r = magnitude(right);
  if (l > pendingLeft_) pendingLeft_ = l;
  if (r > pendingRight_) pendingRight_ = r;
  if (++windowFrames_ >= windowFrames) {
    peakLeft_.store(pendingLeft_, std::memory_order_relaxed);
    peakRight_.store(pendingRight_, std::memory_order_relaxed);
    lastMs_.store(nowMs, std::memory_order_release);
    hasPeak_.store(true, std::memory_order_release);
    pendingLeft_ = pendingRight_ = windowFrames_ = 0;
  }
#if defined(VOXONE_PROFILE_L0) && VOXONE_PROFILE_L0
  if (++decimate_ == 2) {
    decimate_ = 0;
    const uint32_t index = written_.load(std::memory_order_relaxed);
    samplesLeft_[index % kSpectrumSamples].store(left,
                                                 std::memory_order_relaxed);
    samplesRight_[index % kSpectrumSamples].store(right,
                                                  std::memory_order_relaxed);
    written_.store(index + 1, std::memory_order_release);
  }
#endif
}

void PcmTap::pushInterleaved(const int16_t* stereo, unsigned frames,
                             uint32_t nowMs, uint32_t inputRate) {
  const uint16_t window = windowFramesForRate(inputRate);
  for (unsigned i = 0; i < frames; ++i)
    push(stereo[2 * i], stereo[2 * i + 1], nowMs, window);
}

bool PcmTap::peak(uint32_t nowMs, uint16_t& left, uint16_t& right) const {
  if (!hasPeak_.load(std::memory_order_acquire) ||
      static_cast<uint32_t>(nowMs - lastMs_.load(std::memory_order_acquire)) > kFreshMs)
    return false;
  left = peakLeft_.load(std::memory_order_relaxed);
  right = peakRight_.load(std::memory_order_relaxed);
  return true;
}

uint8_t normalizePeak(uint16_t peak, uint16_t fullScale) {
  if (!peak || !fullScale) return 0;
  const float db = 20.0f * log10f(static_cast<float>(peak) / fullScale);
  if (db <= -48.0f) return 0;
  const float fraction = (db + 48.0f) / 48.0f;
  const int scaled = static_cast<int>(fraction * 100.0f + 0.5f);
  return scaled > 100 ? 100 : static_cast<uint8_t>(scaled);
}

void VuBallistics::reset() {
  left_ = right_ = 0;
  initialized_ = false;
}

void VuBallistics::update(bool active, bool fresh, Stream source,
                           uint16_t left, uint16_t right, uint32_t nowMs,
                           uint8_t& outLeft, uint8_t& outRight) {
  if (!active || !fresh) {
    reset(); outLeft = outRight = 0; return;
  }
  if (!initialized_ || source_ != source) {
    left_ = right_ = 0;
    // Give the first visible frame one attack interval instead of holding it
    // at zero for a whole display period.
    lastMs_ = nowMs - 15U;
    source_ = source;
    initialized_ = true;
  }
  const uint32_t elapsed = static_cast<uint32_t>(nowMs - lastMs_);
  lastMs_ = nowMs;
  const float dt = elapsed > 1000 ? 1000.0f : static_cast<float>(elapsed);
  auto step = [dt](float current, float target) {
    const float tau = target > current ? 15.0f : 350.0f;
    const float alpha = 1.0f - expf(-dt / tau);
    return current + (target - current) * alpha;
  };
  left_ = step(left_, normalizePeak(left, pcmFullScale(source)));
  right_ = step(right_, normalizePeak(right, pcmFullScale(source)));
  outLeft = static_cast<uint8_t>(left_ + 0.5f);
  outRight = static_cast<uint8_t>(right_ + 0.5f);
}

bool PcmTap::spectrum(uint32_t nowMs, uint32_t inputRate,
                       uint8_t out[kSpectrumBands], uint16_t fullScale) const {
  memset(out, 0, kSpectrumBands);
#if !defined(VOXONE_PROFILE_L0) || !VOXONE_PROFILE_L0
  (void)nowMs; (void)inputRate; (void)fullScale;
  return false;
#else
  const uint32_t count = written_.load(std::memory_order_acquire);
  if (count < kSpectrumSamples || inputRate < 16000 || !fullScale ||
      static_cast<uint32_t>(nowMs - lastMs_.load(std::memory_order_acquire)) > kFreshMs)
    return false;
  // Sum of the symmetric Hann weights used below is exactly (N-1)/2.
  // The coherent sinusoid gain is compensated without another FFT pass.
  constexpr float kWindowSum = (kSpectrumSamples - 1) * 0.5f;
  for (unsigned channel = 0; channel < 2; ++channel) {
  const auto& samples = channel == 0 ? samplesLeft_ : samplesRight_;
  for (unsigned i = 0; i < kSpectrumSamples; ++i) {
    fftReal[i] = samples[(count - kSpectrumSamples + i) % kSpectrumSamples]
                     .load(std::memory_order_relaxed) *
                 (0.5f - 0.5f * cosf(2.0f * kPi * i / (kSpectrumSamples - 1)));
    fftImag[i] = 0;
  }
  // In-place radix-2 FFT: 1024 samples at half the PCM sample rate.
  for (unsigned i = 1, j = 0; i < kSpectrumSamples; ++i) {
    unsigned bit = kSpectrumSamples >> 1;
    for (; j & bit; bit >>= 1) j ^= bit;
    j ^= bit;
    if (i < j) {
      const float re = fftReal[i], im = fftImag[i];
      fftReal[i] = fftReal[j]; fftImag[i] = fftImag[j];
      fftReal[j] = re; fftImag[j] = im;
    }
  }
  for (unsigned span = 2; span <= kSpectrumSamples; span <<= 1) {
    const float angle = -2.0f * kPi / span;
    const float wr = cosf(angle), wi = sinf(angle);
    for (unsigned start = 0; start < kSpectrumSamples; start += span) {
      float real = 1, imag = 0;
      for (unsigned offset = 0; offset < span / 2; ++offset) {
        const unsigned a = start + offset, b = a + span / 2;
        const float tr = real * fftReal[b] - imag * fftImag[b];
        const float ti = real * fftImag[b] + imag * fftReal[b];
        fftReal[b] = fftReal[a] - tr; fftImag[b] = fftImag[a] - ti;
        fftReal[a] += tr; fftImag[a] += ti;
        const float nextReal = real * wr - imag * wi;
        imag = real * wi + imag * wr;
        real = nextReal;
      }
    }
  }
  const float sampleRate = inputRate * 0.5f;
  for (unsigned bin = 1; bin < kSpectrumSamples / 2; ++bin) {
    const float frequency = sampleRate * bin / kSpectrumSamples;
    unsigned band = 0;
    while (band < kSpectrumBands && frequency >= kSpectrumEdges[band + 1]) ++band;
    if (band >= kSpectrumBands || frequency < kSpectrumEdges[band]) continue;
    const float amplitude = sqrtf(fftReal[bin] * fftReal[bin] +
                                  fftImag[bin] * fftImag[bin]) *
                            (2.0f / (kWindowSum * fullScale));
    const float db = amplitude > 0 ? 20.0f * log10f(amplitude) : -100.0f;
    const float scaled = (db + 55.0f) * (89.0f / 55.0f);
    const uint8_t level = scaled <= 0 ? 0 : scaled >= 89 ? 89 :
                          static_cast<uint8_t>(scaled + 0.5f);
    if (level > out[band]) out[band] = level;
  }
  }
  return true;
#endif
}

}} // namespace voxone::audio_visual
