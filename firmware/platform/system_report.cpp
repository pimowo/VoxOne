#include "platform/system_report.h"

#include <Arduino.h>
#include <esp_app_desc.h>
#include <esp_chip_info.h>
#include <esp_heap_caps.h>
#include <esp_ota_ops.h>
#include <esp_psram.h>
#include <esp_system.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

#include <cstring>

namespace voxone {

namespace {

constexpr uint32_t kFlashBytes = 16u * 1024u * 1024u;
constexpr UBaseType_t kMaxTasks = 24;

const char* resetReason(esp_reset_reason_t r) {
  switch (r) {
    case ESP_RST_POWERON:
      return "poweron";
    case ESP_RST_EXT:
      return "ext";
    case ESP_RST_SW:
      return "sw";
    case ESP_RST_PANIC:
      return "panic";
    case ESP_RST_INT_WDT:
      return "int_wdt";
    case ESP_RST_TASK_WDT:
      return "task_wdt";
    case ESP_RST_WDT:
      return "wdt";
    case ESP_RST_DEEPSLEEP:
      return "deepsleep";
    case ESP_RST_BROWNOUT:
      return "brownout";
    case ESP_RST_USB:
      return "usb";
    case ESP_RST_JTAG:
      return "jtag";
    default:
      return "other";
  }
}

char taskState(eTaskState s) {
  switch (s) {
    case eRunning:
      return 'X';
    case eReady:
      return 'R';
    case eBlocked:
      return 'B';
    case eSuspended:
      return 'S';
    case eDeleted:
      return 'D';
    default:
      return '?';
  }
}

}  // namespace

SystemHealth reportSystem(uint32_t expectedPsramBytes) {
  esp_chip_info_t chip;
  esp_chip_info(&chip);
  const esp_app_desc_t* app = esp_app_get_description();
  const esp_partition_t* running = esp_ota_get_running_partition();
  const esp_partition_t* boot = esp_ota_get_boot_partition();

  const uint32_t psram = static_cast<uint32_t>(esp_psram_get_size());
  const uint32_t flash = ESP.getFlashChipSize();
  const SystemHealth h{psram == expectedPsramBytes, flash == kFlashBytes};

  Serial.printf("CHIP model=esp32s3 rev=%u.%u cores=%u cpu=%luMHz reset=%s\n",
                chip.revision / 100, chip.revision % 100, chip.cores,
                static_cast<unsigned long>(getCpuFrequencyMhz()), resetReason(esp_reset_reason()));
  Serial.printf("IMAGE idf=%s arduino=%d.%d.%d running=%s boot=%s\n", app->idf_ver,
                ESP_ARDUINO_VERSION_MAJOR, ESP_ARDUINO_VERSION_MINOR, ESP_ARDUINO_VERSION_PATCH,
                running ? running->label : "?", boot ? boot->label : "?");
  Serial.printf("MEMORY flash=%lu psram=%lu (expect %lu) psram_free=%u heap_free=%u "
                "heap_min=%u heap_largest=%u\n",
                static_cast<unsigned long>(flash), static_cast<unsigned long>(psram),
                static_cast<unsigned long>(expectedPsramBytes),
                heap_caps_get_free_size(MALLOC_CAP_SPIRAM),
                heap_caps_get_free_size(MALLOC_CAP_INTERNAL),
                heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL),
                heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL));
  Serial.printf("HEALTH psram=%s flash=%s\n", h.psramOk ? "ok" : "FAIL", h.flashOk ? "ok" : "FAIL");
  return h;
}

void reportTasks() {
  TaskStatus_t tasks[kMaxTasks];
  const UBaseType_t n = uxTaskGetSystemState(tasks, kMaxTasks, nullptr);
  Serial.printf("TASKS count=%u\n", static_cast<unsigned>(uxTaskGetNumberOfTasks()));
  for (UBaseType_t i = 0; i < n; ++i) {
    const TaskStatus_t& t = tasks[i];
    const BaseType_t core = t.xCoreID;
    Serial.printf("TASK %-16s %c prio=%u core=%c stack_free=%u\n", t.pcTaskName,
                  taskState(t.eCurrentState), static_cast<unsigned>(t.uxCurrentPriority),
                  core == tskNO_AFFINITY ? '*' : static_cast<char>('0' + core),
                  static_cast<unsigned>(t.usStackHighWaterMark));
  }
}

void reportStatus(uint32_t frames) {
  // CPU load per core = 1 - (IDLE task run time / elapsed run time) since the previous call
  // (FreeRTOS run-time stats on esp_timer, microseconds). -1 until two samples exist.
  static configRUN_TIME_COUNTER_TYPE lastTotal = 0;
  static configRUN_TIME_COUNTER_TYPE lastIdle[2] = {0, 0};
  static uint32_t lastFrames = 0;
  static uint32_t lastMs = 0;
  static bool primed = false;
  TaskStatus_t tasks[kMaxTasks];
  configRUN_TIME_COUNTER_TYPE total = 0;
  const UBaseType_t n = uxTaskGetSystemState(tasks, kMaxTasks, &total);
  configRUN_TIME_COUNTER_TYPE idle[2] = {0, 0};
  for (UBaseType_t i = 0; i < n; ++i) {
    const char* name = tasks[i].pcTaskName;
    if (std::strcmp(name, "IDLE0") == 0) idle[0] = tasks[i].ulRunTimeCounter;
    if (std::strcmp(name, "IDLE1") == 0) idle[1] = tasks[i].ulRunTimeCounter;
  }
  int load[2] = {-1, -1};
  int fpsX10 = -1;
  const uint32_t nowMs = millis();
  if (primed) {
    const configRUN_TIME_COUNTER_TYPE elapsed = total - lastTotal;
    for (int c = 0; c < 2; ++c) {
      if (elapsed == 0) continue;
      const uint64_t idlePct = static_cast<uint64_t>(idle[c] - lastIdle[c]) * 100u / elapsed;
      load[c] = idlePct >= 100 ? 0 : static_cast<int>(100 - idlePct);
    }
    const uint32_t dt = nowMs - lastMs;
    if (dt > 0) fpsX10 = static_cast<int>((static_cast<uint64_t>(frames - lastFrames) * 10000u) / dt);
  }
  lastTotal = total;
  lastIdle[0] = idle[0];
  lastIdle[1] = idle[1];
  lastFrames = frames;
  lastMs = nowMs;
  primed = true;
  Serial.printf("STATUS uptime_s=%lu frames=%lu heap_free=%u heap_min=%u psram_free=%u cpu0=%d cpu1=%d "
                "fps=%d.%d\n",
                static_cast<unsigned long>(millis() / 1000), static_cast<unsigned long>(frames),
                heap_caps_get_free_size(MALLOC_CAP_INTERNAL),
                heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL),
                heap_caps_get_free_size(MALLOC_CAP_SPIRAM), load[0], load[1], fpsX10 < 0 ? -1 : fpsX10 / 10,
                fpsX10 < 0 ? 0 : fpsX10 % 10);
}

}  // namespace voxone
