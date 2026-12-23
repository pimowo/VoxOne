#ifndef VOXONE_FOLDER_RUNTIME_FAKE_SEMPHR_H
#define VOXONE_FOLDER_RUNTIME_FAKE_SEMPHR_H
using SemaphoreHandle_t = void*;
inline SemaphoreHandle_t xSemaphoreCreateRecursiveMutex() { return reinterpret_cast<void*>(1); }
inline int xSemaphoreTakeRecursive(SemaphoreHandle_t, int) { return 1; }
inline int xSemaphoreGiveRecursive(SemaphoreHandle_t) { return 1; }
#define pdTRUE 1
#endif
