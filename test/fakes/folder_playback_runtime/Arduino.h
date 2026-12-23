#ifndef VOXONE_FOLDER_RUNTIME_FAKE_ARDUINO_H
#define VOXONE_FOLDER_RUNTIME_FAKE_ARDUINO_H
#include <cstddef>
#include <cstdarg>
#include <cstdio>
#include <cstring>

inline size_t strlcpy(char* destination, const char* source, size_t capacity) {
  const size_t length = std::strlen(source);
  if (capacity) {
    const size_t copied = length < capacity - 1 ? length : capacity - 1;
    std::memcpy(destination, source, copied);
    destination[copied] = '\0';
  }
  return length;
}
struct FakeSerialPort {
  template <typename... Args> void printf(const char* format, Args... args) {
    std::fprintf(stderr, format, args...);
  }
};
extern FakeSerialPort Serial;
extern unsigned long fakeMillis;
inline unsigned long millis() { return fakeMillis; }
#define pdMS_TO_TICKS(value) (value)
#endif
