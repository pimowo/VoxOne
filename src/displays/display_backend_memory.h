#ifndef VOXONE_DISPLAY_BACKEND_MEMORY_H
#define VOXONE_DISPLAY_BACKEND_MEMORY_H

#include <stddef.h>
#include <stdlib.h>

namespace voxone {
namespace display_backend {

using AllocateBytes = void* (*)(size_t);

template <typename Byte>
inline bool ensureFrameBuffer(Byte*& buffer, size_t size,
                              AllocateBytes allocator = &malloc) {
  if (buffer) return true;
  if (size == 0 || !allocator) return false;
  buffer = static_cast<Byte*>(allocator(size));
  return buffer != nullptr;
}

}  // namespace display_backend
}  // namespace voxone

#endif
