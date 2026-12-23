#include "../src/audioI2S/flac_decoder/flac_bitrate_math.h"
#include <cassert>
#include <climits>

int main() {
  assert(flacAverageBitrate(0, 44100, 44100) == 0);
  assert(flacAverageBitrate(16000, 0, 44100) == 0);
  assert(flacAverageBitrate(16000, 44100, 0) == 0);
  // 2.9 bits per sample: truncating before multiplying loses 39.7 kb/s.
  assert(flacAverageBitrate(15986, 44100, 44100) == 127888);
  assert(flacAverageBitrate(17400, 48000, 48000) == 139200);
  // A variable-rate stream reports the weighted average of compressed bytes.
  assert(flacAverageBitrate(30000, 96000, 48000) == 120000);
  assert(flacAverageBitrate(UINT32_MAX, 1, 192000) == UINT32_MAX);
  assert(flacAverageBitrate(1, UINT64_MAX, 44100) == 0);
}
