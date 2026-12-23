#include <cassert>
#include <cstdint>
#include <vector>

#include "../src/core/pcm_resume.h"

int main() {
  // Distinct samples make an accidental restart at zero observable in the
  // emitted PCM, instead of checking only a displayed cursor or seek return.
  for (int block : {333, 1152, 4096}) {  // WAV, MP3 and FLAC sized blocks
    constexpr int target = 8197;
    uint32_t remaining = target;
    std::vector<int> emitted;
    for (int start = 0; start < 12000; start += block) {
      int16_t first = 0;
      int16_t count = static_cast<int16_t>(
          start + block <= 12000 ? block : 12000 - start);
      const auto result = voxone::pcm_resume::consume(
          remaining, 44100, 44100, 16, first, count);
      assert(result != voxone::pcm_resume::Result::Unsupported);
      for (int i = first; i < first + count; ++i) emitted.push_back(start + i);
      if (start + block <= target) assert(emitted.empty());
    }
    assert(remaining == 0);
    assert(!emitted.empty() && emitted.front() == target);
    assert(emitted.back() == 11999);
    assert(emitted.size() == 12000 - target);
  }
  uint32_t remaining = 100;
  int16_t first = 0, count = 50;
  assert(voxone::pcm_resume::consume(remaining, 44100, 48000, 16,
                                    first, count) ==
         voxone::pcm_resume::Result::Unsupported);
  assert(remaining == 100 && count == 50);
  assert(voxone::pcm_resume::consume(remaining, 44100, 44100, 8,
                                    first, count) ==
         voxone::pcm_resume::Result::Unsupported);
  assert(remaining == 100);
  count = 50;
  assert(voxone::pcm_resume::consume(remaining, 44100, 44100, 16,
                                    first, count) ==
         voxone::pcm_resume::Result::Skipping);
  assert(remaining == 50);  // truncated file must fail at EOF, not emit 0:00
}
