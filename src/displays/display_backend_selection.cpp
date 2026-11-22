#include "../../profiles/profile.h"
#include "display_backend_selection.h"
#include <atomic>

namespace voxone {
namespace display_backend {
namespace {

Selection buildDefault(const hardware::HardwareDescriptor& hardware) {
  const hardware::RuntimeHardwareConfig config =
      hardware::defaultRuntimeHardwareConfig(hardware);
  return Selection{config.display,
                   hardware::runtimeDisplayController(config.display),
                   hardware::runtimeDisplayProfile(config.display), true};
}

}  // namespace

CompiledBackends compiledBackends(
    const hardware::HardwareDescriptor& hardware) {
  (void)hardware;
  ControllerMask controllers = controllerSupport(display_profile::activeController());
#if VOXONE_MULTI_DISPLAY_RUNTIME
  // All four drivers and both SSD1306 geometries exist in the runtime facade.
  // Do not confuse this build inventory with the allowed board matrix.
  controllers |= controllerSupport(display_profile::ControllerId::Ssd1306) |
      controllerSupport(display_profile::ControllerId::Ssd1309) |
      controllerSupport(display_profile::ControllerId::Sh1106) |
      controllerSupport(display_profile::ControllerId::Ch1116g);
#if VOXONE_MULTI_DISPLAY_HAS_SSD1322
  controllers |= controllerSupport(display_profile::ControllerId::Ssd1322);
#endif
  return CompiledBackends{controllers, true};
#else
  return CompiledBackends{controllers, false};
#endif
}

bool implemented(hardware::RuntimeDisplay display,
                 const hardware::HardwareDescriptor& hardware,
                 CompiledBackends compiled) {
  if (display == hardware::RuntimeDisplay::None) return true;
  const auto controller = hardware::runtimeDisplayController(display);
  return compiled.contains(controller) &&
      (compiled.runtimeSelection ||
       (controller == display_profile::controllerFor(hardware.displayKind) &&
        hardware::runtimeDisplayProfile(display) ==
            display_profile::profileFor(hardware.displayKind)));
}

Selection select(const hardware::RuntimeHardwareConfig& requested,
                 const hardware::HardwareDescriptor& hardware,
                 CompiledBackends compiled) {
  Selection fallback = buildDefault(hardware);
  if (!implemented(fallback.display, hardware, compiled))
    fallback = Selection{hardware::RuntimeDisplay::None,
        display_profile::ControllerId::None, display_profile::ProfileId::None, true};
  if (hardware::validateStoredRuntimeHardwareConfig(requested, hardware) !=
      hardware::RuntimeHardwareValidation::Valid)
    return fallback;

  const display_profile::ControllerId controller =
      hardware::runtimeDisplayController(requested.display);
  if (controller == display_profile::ControllerId::None)
    return Selection{hardware::RuntimeDisplay::None, controller,
                     display_profile::ProfileId::None, false};
  if (!implemented(requested.display, hardware, compiled)) return fallback;

  return Selection{requested.display, controller,
                   hardware::runtimeDisplayProfile(requested.display), false};
}

namespace {
// A single atomic snapshot prevents HTTP seeing half of an activation update.
std::atomic<uint32_t> activation{0};
}
void beginActivation(const hardware::RuntimeHardwareConfig& requested,
                     const Selection& selected) {
  const auto status = selected.controller == display_profile::ControllerId::None
      ? ActivationStatus::Disabled : ActivationStatus::Starting;
  activation.store(uint32_t(requested.display) | (uint32_t(selected.display) << 8) |
                   (uint32_t(status) << 16));
}
void completeActivation(bool ready) {
  uint32_t old = activation.load();
  if (ActivationStatus((old >> 16) & 255) == ActivationStatus::Disabled) return;
  activation.store((old & 0xffff) |
      (uint32_t(ready ? ActivationStatus::Ready : ActivationStatus::Failed) << 16));
}
RuntimeStatus runtimeStatus() {
  const uint32_t value = activation.load();
  return {hardware::RuntimeDisplay(value & 255),
          hardware::RuntimeDisplay((value >> 8) & 255),
          ActivationStatus((value >> 16) & 255)};
}
const char* activationStatusName(ActivationStatus status) {
  switch (status) {
    case ActivationStatus::NotStarted: return "not_started";
    case ActivationStatus::Starting: return "starting";
    case ActivationStatus::Disabled: return "disabled";
    case ActivationStatus::Ready: return "ready";
    case ActivationStatus::Failed: return "failed";
  }
  return "unknown";
}

const char* runtimeDisplayName(hardware::RuntimeDisplay display) {
  switch (display) {
    case hardware::RuntimeDisplay::None: return "NONE";
    case hardware::RuntimeDisplay::Ssd1306_128x64: return "SSD1306_128X64";
    case hardware::RuntimeDisplay::Ssd1309_128x64: return "SSD1309_128X64";
    case hardware::RuntimeDisplay::St7789_284x76: return "ST7789_284X76";
    case hardware::RuntimeDisplay::St7796s_480x320: return "ST7796S_480X320";
    case hardware::RuntimeDisplay::Ssd1306_128x32: return "SSD1306_128X32";
    case hardware::RuntimeDisplay::Sh1106_128x64: return "SH1106_128X64";
    case hardware::RuntimeDisplay::Ch1116g_128x64: return "CH1116G_128X64";
    case hardware::RuntimeDisplay::Ssd1322_256x64: return "SSD1322_256X64";
    case hardware::RuntimeDisplay::Gc9a01_240x240: return "GC9A01_240X240";
    case hardware::RuntimeDisplay::St7920_128x64: return "ST7920_128X64";
  }
  return "UNKNOWN";
}

const char* controllerName(display_profile::ControllerId controller) {
  switch (controller) {
    case display_profile::ControllerId::None: return "NONE";
    case display_profile::ControllerId::Ssd1306: return "SSD1306";
    case display_profile::ControllerId::Ssd1309: return "SSD1309";
    case display_profile::ControllerId::St7789: return "ST7789";
    case display_profile::ControllerId::St7796: return "ST7796";
    case display_profile::ControllerId::Sh1106: return "SH1106";
    case display_profile::ControllerId::Ch1116g: return "CH1116G";
    case display_profile::ControllerId::Ssd1322: return "SSD1322";
    case display_profile::ControllerId::Gc9a01: return "GC9A01";
    case display_profile::ControllerId::St7920: return "ST7920";
  }
  return "UNKNOWN";
}

const char* profileName(display_profile::ProfileId profile) {
  switch (profile) {
    case display_profile::ProfileId::None: return "NONE";
    case display_profile::ProfileId::Oled128x64: return "OLED_128X64";
    case display_profile::ProfileId::St7789_284x76: return "ST7789_284X76";
    case display_profile::ProfileId::St7796_480x320: return "ST7796_480X320";
    case display_profile::ProfileId::Oled128x32: return "OLED_128X32";
    case display_profile::ProfileId::Oled256x64: return "OLED_256X64";
    case display_profile::ProfileId::Gc9a01_240x240: return "GC9A01_240X240";
    case display_profile::ProfileId::St7920_128x64: return "ST7920_128X64";
  }
  return "UNKNOWN";
}

}  // namespace display_backend
}  // namespace voxone
