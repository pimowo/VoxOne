#ifndef VOXONE_LOCAL_FILE_READ_POLICY_H
#define VOXONE_LOCAL_FILE_READ_POLICY_H

#include <stddef.h>
#include <stdint.h>

namespace voxone {
namespace audio {

// FAT sectors are 512 bytes. Coalescing at least two sectors prevents the
// steady-state decoder cadence from degrading into hundreds of tiny SPI/FAT
// transactions, while a 4 KiB ceiling keeps the main loop responsive.
constexpr uint32_t kLocalFileMinimumReadBytes = 1024;
constexpr uint32_t kLocalFileMaximumReadBytes = 4096;

inline uint32_t localFileReadRequest(uint32_t availableBytes,
                                     uint32_t writeSpace,
                                     uint32_t freeSpace,
                                     uint32_t permittedBytes) {
  if (writeSpace > freeSpace) return 0;
  uint32_t request = availableBytes < writeSpace ? availableBytes : writeSpace;
  if (request > permittedBytes) request = permittedBytes;
  if (request == 0) return 0;

  const bool finalFragment = permittedBytes <= request;
  // A short tail must be filled to advance the ring writer to index zero.
  // The decoder can have plenty of free space beyond that boundary, but
  // waiting for a 1 KiB contiguous window would stall it indefinitely.
  const bool ringTail = freeSpace > writeSpace && request == writeSpace;
  if (!finalFragment && !ringTail && request < kLocalFileMinimumReadBytes)
    return 0;
  return request < kLocalFileMaximumReadBytes
             ? request : kLocalFileMaximumReadBytes;
}

// The FAT cursor is authoritative for a local file. A decoder may have
// consumed or skipped bytes outside processWebFile's body counter, but zero
// available bytes alone is not EOF: an early read error must still fail.
inline bool localFileAtEnd(uint32_t expectedSize, uint64_t reportedSize,
                           uint64_t position, uint32_t availableBytes) {
  return expectedSize != 0 && reportedSize == expectedSize &&
         position == reportedSize && availableBytes == 0;
}

}  // namespace audio
}  // namespace voxone

#endif
