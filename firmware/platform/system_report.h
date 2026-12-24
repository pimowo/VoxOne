// Boot-time platform facts and health check, printed on the native USB console.
#pragma once

#include <cstdint>

namespace voxone {

struct SystemHealth {
  bool psramOk;  // chip reports the PSRAM size the board requires
  bool flashOk;  // 16 MB flash as the partition table expects
  bool ok() const { return psramOk && flashOk; }
};

// Logs chip, image, memory and reset facts; returns the health verdict.
SystemHealth reportSystem(uint32_t expectedPsramBytes);

// One line per FreeRTOS task (name, state, priority, core, stack high-water mark in bytes).
void reportTasks();

// Periodic one-line status: uptime, heap, PSRAM, the caller's frame counter and, from the
// second call on, CPU load per core (IDLE run time) and the frame rate since the last call.
void reportStatus(uint32_t frames);

}  // namespace voxone
