#if !defined(VOXONE_PROFILE_L0) && !defined(VOXONE_PROFILE_M0) && \
    !defined(VOXONE_PROFILE_S0) && !defined(VOXONE_PROFILE_DIN0)
#define VOXONE_PROFILE_M0 1
#endif

#include "../profiles/profile.h"
#include "../src/displays/display_backend_memory.h"
#include "../src/displays/display_backend_selection.h"

#include <cassert>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <string>

namespace {

void* refuseAllocation(size_t) { return nullptr; }

std::string readFile(const char* path) {
  std::ifstream input(path, std::ios::binary);
  assert(input.good());
  return {std::istreambuf_iterator<char>(input),
          std::istreambuf_iterator<char>()};
}

}  // namespace

int main() {
  using namespace voxone::display_backend;

  uint8_t* frameBuffer = nullptr;
  assert(!ensureFrameBuffer(frameBuffer, 8192, refuseAllocation));
  assert(frameBuffer == nullptr);
  assert(ensureFrameBuffer(frameBuffer, 16));
  uint8_t* const allocated = frameBuffer;
  assert(ensureFrameBuffer(frameBuffer, 16, refuseAllocation));
  assert(frameBuffer == allocated);
  std::free(frameBuffer);

  auto working = voxone::hardware::defaultRuntimeHardwareConfig();
  if (working.display == voxone::hardware::RuntimeDisplay::None)
    working.display = voxone::hardware::RuntimeDisplay::Ssd1306_128x64;
  const auto selected = select(
      working, voxone::hardware::currentHardware(),
      compiledBackends(voxone::hardware::currentHardware()));
  beginActivation(working, selected);
  assert(runtimeStatus().status == ActivationStatus::Starting);
  completeActivation(false);
  assert(runtimeStatus().status == ActivationStatus::Failed);

  const std::string ssd1322 = readFile("src/SSD1322/SSD1322.cpp");
  const std::string oled =
      readFile("src/displays/displayOLED128x64Runtime.cpp");
  const std::string multi =
      readFile("src/displays/displayMultiRuntime.cpp");
  const std::string display = readFile("src/core/display.cpp");
  const std::string displayHeader = readFile("src/core/display.h");

  assert(ssd1322.find("ensureFrameBuffer(") != std::string::npos);
  assert(ssd1322.find("if (!voxone::display_backend::ensureFrameBuffer") !=
         std::string::npos);
  assert(oled.find("if (!initialized) {") != std::string::npos);
  assert(oled.find("if (!ready_) return;\n  Adafruit_GFX::setRotation") !=
         std::string::npos);
  assert(multi.find("if (!ready_) return;") != std::string::npos);
  assert(multi.find("if (ssd1322_)") != std::string::npos);
  assert(multi.find("ssd1322_->display()") != std::string::npos);
  assert(multi.find("completeActivation(false)") != std::string::npos);
  assert(display.find("ActivationStatus::Ready") != std::string::npos);
  assert(display.find("#if VOXONE_MULTI_DISPLAY_HAS_ST7796\n  if (!dsp.ready())") ==
         std::string::npos);
  assert(display.find("#if VOXONE_MULTI_DISPLAY_RUNTIME\n  if (!dsp.ready())") ==
         std::string::npos);
  const std::size_t init = display.find("void Display::init()");
  const std::size_t initBackend = display.find("dsp.initDisplay()", init);
  const std::size_t failedStatus =
      display.find("ActivationStatus::Ready", initBackend);
  const std::size_t disableRenderer =
      display.find("_runtimeEnabled = false", failedStatus);
  const std::size_t finishBoot = display.find("_bootStep = 2", disableRenderer);
  const std::size_t createTask = display.find("_createDspTask()", finishBoot);
  assert(init != std::string::npos && initBackend < failedStatus &&
         failedStatus < disableRenderer && disableRenderer < finishBoot &&
         finishBoot < createTask);
  assert(displayHeader.find(
             "bool ready() { return !_runtimeEnabled || _bootStep==2; }") !=
         std::string::npos);

  const std::size_t recovery =
      display.find("bool Display::initSecurityRecovery()");
  const std::size_t recoveryBackend =
      display.find("dsp.initDisplay()", recovery);
  const std::size_t recoveryStatus =
      display.find("ActivationStatus::Ready", recoveryBackend);
  const std::size_t recoveryDisable =
      display.find("_runtimeEnabled = false", recoveryStatus);
  const std::size_t recoveryReturn =
      display.find("return false", recoveryDisable);
  assert(recovery != std::string::npos && recoveryBackend < recoveryStatus &&
         recoveryStatus < recoveryDisable && recoveryDisable < recoveryReturn);
}
