#ifndef VOXONE_FLAC_BITRATE_MATH_H
#define VOXONE_FLAC_BITRATE_MATH_H

#include <stdint.h>
#include <limits.h>

inline uint32_t flacAverageBitrate(uint32_t audioBytes,
                                  uint64_t totalSamples,
                                  uint32_t sampleRate) {
  if (!audioBytes || !totalSamples || !sampleRate) return 0;
  const uint64_t factor = uint64_t(sampleRate) * 8U;
  if (uint64_t(audioBytes) > UINT64_MAX / factor) return UINT32_MAX;
  const uint64_t bitsPerSecondSamples = uint64_t(audioBytes) * factor;
  const uint64_t bitrate = bitsPerSecondSamples / totalSamples +
      (bitsPerSecondSamples % totalSamples >=
       totalSamples / 2 + totalSamples % 2 ? 1U : 0U);
  return bitrate > UINT32_MAX ? UINT32_MAX : uint32_t(bitrate);
}

#endif
