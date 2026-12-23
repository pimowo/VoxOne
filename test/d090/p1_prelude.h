// VOX-D090-01 / P1 — prelude of the generated translation unit.
//
// This file contains ONLY environment fakes (FreeRTOS mutex, Arduino logging,
// PSRAM allocation, hardware capability lookup). It deliberately contains no
// ring-buffer, scheduling or ID3 logic: those come verbatim from production
// (AudioEx.h / Audio.cpp, extracted automatically by p1_adapter.py) or from
// p1_harness_body.h (scheduler, observation and guards).

#include <algorithm>
#include <cerrno>
#include <cstdarg>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

// Production headers used unchanged by the extracted production code.
#include "src/core/audio_runtime_config.h"
#include "src/audioI2S/audio_ring_math.h"
#include "src/audioI2S/web_file_bounds.h"
#include "src/audioI2S/local_file_read_policy.h"

using std::min;

namespace p1fake {
// Profile capability seen by AudioBuffer::init() through
// voxone::audio_runtime::currentInputBufferPlan() and audioPsramInit().
bool g_supportsPsram = false;
bool g_psramInitResult = true;
// Observation counters (never consulted by production code).
long g_lockDepth = 0;
long g_maxLockDepth = 0;
long g_lockCalls = 0;
long g_logErrors = 0;
long g_logInfos = 0;
long g_vTaskDelayCalls = 0;
long g_audioInfoCalls = 0;
bool g_quietLogs = false;

inline void logE(const char* fmt, ...) {
    ++g_logErrors;
    if(g_quietLogs) return;
    char buffer[512];
    va_list args;
    va_start(args, fmt);
    std::vsnprintf(buffer, sizeof(buffer), fmt, args);
    va_end(args);
    std::fprintf(stderr, "LOG_E %s\n", buffer);
}
inline void logI(const char*, ...) { ++g_logInfos; }
}  // namespace p1fake

// --- Fake profile capability (the real definition lives in hardware_descriptor.cpp).
namespace voxone {
namespace hardware {
const HardwareCapabilities& hardwareCapabilities() {
    static HardwareCapabilities capabilities{};
    capabilities.supportsPsram = p1fake::g_supportsPsram;
    return capabilities;
}
}  // namespace hardware
}  // namespace voxone

// --- Fake ESP32 Arduino PSRAM API.
static bool psramInit() { return p1fake::g_psramInitResult; }
static void* ps_calloc(size_t count, size_t size) { return std::calloc(count, size); }

// --- Fake ESP32 logging macros.
#define log_e(...) p1fake::logE(__VA_ARGS__)
#define log_i(...) p1fake::logI(__VA_ARGS__)

// --- Fake FreeRTOS recursive mutex: the harness is single-threaded; we only
// observe lock balance.
typedef void* SemaphoreHandle_t;
#define portMAX_DELAY 0xffffffffu
static int g_p1MutexToken = 0;
static SemaphoreHandle_t xSemaphoreCreateRecursiveMutex() { return &g_p1MutexToken; }
static int xSemaphoreTakeRecursive(SemaphoreHandle_t, unsigned) {
    ++p1fake::g_lockCalls;
    ++p1fake::g_lockDepth;
    if(p1fake::g_lockDepth > p1fake::g_maxLockDepth) p1fake::g_maxLockDepth = p1fake::g_lockDepth;
    return 1;
}
static int xSemaphoreGiveRecursive(SemaphoreHandle_t) { --p1fake::g_lockDepth; return 1; }
static void vSemaphoreDelete(SemaphoreHandle_t) {}
static void vTaskDelay(int) { ++p1fake::g_vTaskDelayCalls; }
