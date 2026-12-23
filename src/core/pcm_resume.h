#ifndef VOXONE_PCM_RESUME_H
#define VOXONE_PCM_RESUME_H

#include <stdint.h>

namespace voxone { namespace pcm_resume {

enum class Result : uint8_t { Ready, Skipping, Unsupported };

// Operates on decoded PCM sample frames, after codec decode and before I2S.
// No transport byte position is used as an audible playhead.
inline Result consume(uint32_t& remaining, uint32_t expectedRate,
                      uint32_t actualRate, uint8_t bitsPerSample,
                      int16_t& firstSample, int16_t& sampleCount) {
  firstSample = 0;
  if (!remaining || sampleCount <= 0) return Result::Ready;
  if (!actualRate || actualRate != expectedRate || bitsPerSample != 16)
    return Result::Unsupported;
  const uint32_t dropped = remaining < static_cast<uint32_t>(sampleCount)
                               ? remaining : static_cast<uint32_t>(sampleCount);
  remaining -= dropped;
  firstSample = static_cast<int16_t>(dropped);
  sampleCount -= static_cast<int16_t>(dropped);
  return sampleCount ? Result::Ready : Result::Skipping;
}

}}  // namespace voxone::pcm_resume

#endif
