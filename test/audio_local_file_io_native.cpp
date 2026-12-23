#include "../src/audioI2S/local_file_read_policy.h"
#include "../src/audioI2S/audio_ring_math.h"

#include <cassert>
#include <algorithm>
#include <vector>

int main() {
  using voxone::audio::kLocalFileMaximumReadBytes;
  using voxone::audio::kLocalFileMinimumReadBytes;
  using voxone::audio::localFileReadRequest;
  using voxone::audio::localFileAtEnd;

  static_assert(kLocalFileMinimumReadBytes % 512 == 0,
                "local reads must be sector aligned");
  static_assert(kLocalFileMaximumReadBytes % 512 == 0,
                "local bursts must be sector aligned");
  static_assert(kLocalFileMaximumReadBytes >= kLocalFileMinimumReadBytes,
                "invalid local read window");

  assert(localFileReadRequest(100000, 100000, 100000, 100000) == 4096);
  assert(localFileReadRequest(100000, 1024, 1024, 100000) == 1024);
  assert(localFileReadRequest(100000, 511, 511, 100000) == 0);
  assert(localFileReadRequest(700, 700, 700, 700) == 700);
  assert(localFileReadRequest(0, 4096, 4096, 100000) == 0);
  assert(localFileReadRequest(4096, 0, 4096, 100000) == 0);
  assert(localFileReadRequest(4096, 4096, 4096, 0) == 0);
  assert(localFileReadRequest(4096, 4096, 4000, 4096) == 0);

  // The R6 L0 failure: FAT was far from EOF, but the writer had only 387 B
  // before wrapping while 24,241 B were free in total.
  for (uint32_t tail : {1u, 2u, 387u, 1023u, 1024u}) {
    const uint32_t expected = tail;
    assert(localFileReadRequest(2149108, tail, 24241, 2149108) == expected);
    assert(localFileReadRequest(2149108, tail, tail, 2149108) ==
           (tail < 1024 ? 0u : tail));
  }
  assert(localFileReadRequest(2149108, 387, 387, 2149108) == 0);
  assert(localFileReadRequest(2149108, 387, 386, 2149108) == 0);

  // Exercise an actual bounded ring with a partial FAT read. Commit exactly
  // what FAT returns; unread bytes must survive wrap and buffer drain.
  constexpr size_t capacity = 8192;
  std::vector<uint8_t> ring(capacity, 0);
  size_t read = 512, write = capacity - 387;
  const auto before = voxone::audio_ring::space(capacity, read, write, false);
  assert(before.contiguousWriteBytes == 387);
  const uint32_t requested = localFileReadRequest(4096, before.contiguousWriteBytes,
                                                  before.freeBytes, 4096);
  assert(requested == 387);
  const size_t actualRead = 200;  // short FAT read
  std::fill_n(ring.begin() + write, actualRead, 0xA5);
  write = voxone::audio_ring::advance(capacity, write, actualRead);
  assert(write == capacity - 187);
  assert(voxone::audio_ring::space(capacity, read, write, false).contiguousWriteBytes == 187);
  std::fill_n(ring.begin() + write, 187, 0x5A);
  write = voxone::audio_ring::advance(capacity, write, 187);
  assert(write == 0);
  assert(ring[capacity - 388] == 0 && ring[capacity - 387] == 0xA5);
  assert(ring[capacity - 188] == 0xA5 && ring[capacity - 187] == 0x5A);
  assert(ring[capacity - 1] == 0x5A && ring[0] == 0);
  const auto after = voxone::audio_ring::space(capacity, read, write, false);
  assert(after.contiguousWriteBytes == read - 1);
  assert(localFileReadRequest(4096, after.contiguousWriteBytes,
                              after.freeBytes, 4096) == 0);
  read = voxone::audio_ring::advance(capacity, read, 1024);
  const auto drained = voxone::audio_ring::space(capacity, read, write, false);
  assert(localFileReadRequest(4096, drained.contiguousWriteBytes,
                              drained.freeBytes, 4096) == 1535);

  // Zero available bytes is a natural EOF only when the physical FAT cursor
  // reached the same size that was validated when the file was opened.
  assert(localFileAtEnd(1048356, 1048356, 1048356, 0));
  assert(!localFileAtEnd(1048356, 1048356, 1048000, 0));
  assert(!localFileAtEnd(1048356, 1048000, 1048000, 0));
  assert(!localFileAtEnd(1048356, 1048356, 1048356, 1));
  assert(!localFileAtEnd(0, 0, 0, 0));
}
