// VoxOne GEN2 boot image (M2a): platform facts, board check, ST7796S orientation test pattern.
// No network, storage, audio or UI services are started.
#include <Arduino.h>

#include "app/test_pattern.h"
#include "app/version.h"
#include "board/board.h"
#include "board/board_check.h"
#include "drivers/st7796s.h"
#include "platform/system_report.h"

namespace {

constexpr uint32_t kConsoleWaitMs = 3000;  // give the USB host time to open the CDC port
constexpr uint32_t kFramePeriodMs = 100;
constexpr uint32_t kStatusPeriodMs = 10000;

const voxone::BoardDescriptor& gBoard = voxone::board();
voxone::St7796s gPanel(gBoard.displayBus, gBoard.panel);
voxone::TestPattern gPattern(gPanel);
bool gPanelUp = false;
uint32_t gFrame = 0;
uint32_t gNextFrameMs = 0;
uint32_t gNextStatusMs = 0;

}  // namespace

void setup() {
  Serial.begin(115200);
  const uint32_t t0 = millis();
  while (!Serial && millis() - t0 < kConsoleWaitMs) delay(10);

  Serial.printf("\nBOOT VoxOne fw=%s build=%s board=%s\n", voxone::kFirmwareVersion,
                voxone::kBuildId, gBoard.name);
  const voxone::SystemHealth health = voxone::reportSystem(gBoard.psramBytes);

  const voxone::BoardCheck check = voxone::checkBoard(gBoard);
  Serial.printf("BOARD check=%s signal=%s pin=%d\n", voxone::boardErrorName(check.error),
                check.signal ? check.signal : "-", check.pin);
  if (check.error == voxone::BoardError::None) {
    gPanel.begin();
    gPattern.drawStatic(voxone::kBuildId);
    gPanelUp = true;
    const voxone::gfx::Size sz = gPanel.size();
    Serial.printf("PANEL st7796s %ux%u rotation=%u spi_hz=%lu\n", sz.width, sz.height,
                  static_cast<unsigned>(gPanel.rotation()),
                  static_cast<unsigned long>(gBoard.panel.spiHz));
  }

  // loopTask is watched by the task watchdog (5 s, panic) on top of the CPU0 idle task.
  enableLoopWDT();
  voxone::reportTasks();
  const bool ready = health.ok() && gPanelUp;
  Serial.printf("%s fw=%s build=%s board=%s\n", ready ? "READY" : "DEGRADED",
                voxone::kFirmwareVersion, voxone::kBuildId, gBoard.name);
  gNextFrameMs = millis();
  gNextStatusMs = millis() + kStatusPeriodMs;
}

void loop() {
  const uint32_t now = millis();
  if (gPanelUp && static_cast<int32_t>(now - gNextFrameMs) >= 0) {
    gPattern.drawFrame(gFrame++);
    gNextFrameMs += kFramePeriodMs;
  }
  if (static_cast<int32_t>(now - gNextStatusMs) >= 0) {
    voxone::reportStatus(gFrame);
    gNextStatusMs += kStatusPeriodMs;
  }
  delay(5);
}
