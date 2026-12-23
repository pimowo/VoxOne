#ifndef VOXONE_FOLDER_RUNTIME_FAKE_HEAP_H
#define VOXONE_FOLDER_RUNTIME_FAKE_HEAP_H
#include <cstdlib>
#define MALLOC_CAP_SPIRAM 1
#define MALLOC_CAP_8BIT 2
#define MALLOC_CAP_INTERNAL 4
#define MALLOC_CAP_DMA 8
inline void* heap_caps_malloc(size_t count, int) { return std::malloc(count); }
inline size_t heap_caps_get_free_size(int) { return 100000; }
inline size_t heap_caps_get_minimum_free_size(int) { return 100000; }
inline size_t heap_caps_get_largest_free_block(int) { return 100000; }
#endif
